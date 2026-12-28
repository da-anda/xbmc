/*
 *  Copyright (C) 2023-2025 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "VideoPlayActionProcessor.h"

#include "FileItem.h"
#include "FileItemList.h"
#include "ServiceBroker.h"
#include "cores/playercorefactory/PlayerCoreFactory.h"
#include "dialogs/GUIDialogContextMenu.h"
#include "dialogs/GUIDialogSelect.h"
#include "filesystem/Directory.h"
#include "guilib/GUIComponent.h"
#include "guilib/GUIWindowManager.h"
#include "library/LibraryVariants.h"
#include "library/MediaPath.h"
#include "media/LibraryItemReference.h"
#include "playlists/PlayListTypes.h"
#include "resources/LocalizeStrings.h"
#include "resources/ResourcesComponent.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "utils/ItemProperties.h"
#include "utils/PlayerUtils.h"
#include "utils/StringUtils.h"
#include "utils/URIUtils.h"
#include "utils/Variant.h"
#include "utils/log.h"
#include "video/VideoInfoTag.h"
#include "video/VideoUtils.h"
#include "video/guilib/VideoGUIUtils.h"

#include <algorithm>
#include <vector>

namespace KODI::VIDEO::GUILIB
{
namespace
{
Action GetDefaultPlayAction()
{
  return static_cast<Action>(CServiceBroker::GetSettingsComponent()->GetSettings()->GetInt(
      CSettings::SETTING_MYVIDEOS_PLAYACTION));
}
} // unnamed namespace

Action CVideoPlayActionProcessor::GetDefaultAction()
{
  return GetDefaultPlayAction();
}

bool CVideoPlayActionProcessor::Process(Action action)
{
  if (!m_variantChosen && LIBRARIES::HasVariants(*GetItem()))
  {
    m_variantChosen = true;
    const std::optional<Action> chosen{ChooseVariant(action)};
    if (!chosen)
    {
      SetUserCancelled(true);
      return true; // User cancelled choosing a variant. We're done.
    }
    action = *chosen;
  }

  if (m_chooseStackPart && m_chosenStackPart == 0)
  {
    if (!URIUtils::IsStack(GetItem()->GetDynPath()))
    {
      CLog::LogF(LOGERROR, "Invalid item (not a stack)!");
      return true; // done
    }

    m_chosenStackPart = ChooseStackPart();
    if (m_chosenStackPart < 1)
    {
      SetUserCancelled(true);
      return true; // User cancelled the select menu. We're done.
    }
  }

  switch (action)
  {
    case ACTION_PLAY_OR_RESUME:
    {
      const Action selectedAction = ChoosePlayOrResume();
      if (selectedAction < 0)
      {
        SetUserCancelled(true);
        return true; // User cancelled the select menu. We're done.
      }

      return Process(selectedAction);
    }

    case ACTION_RESUME:
    {
      SetResumeData();
      return OnResumeSelected();
    }

    case ACTION_PLAY_FROM_BEGINNING:
    {
      SetStartData();
      return OnPlaySelected();
    }

    default:
      break;
  }
  return false; // We did not handle the action.
}

Action CVideoPlayActionProcessor::ChoosePlayOrResume() const
{
  if (m_chosenStackPart)
  {
    const int64_t offset{VIDEO::UTILS::GetStackPartResumeOffset(*GetItem(), m_chosenStackPart)};
    if (offset > 0)
      return ChoosePlayOrResume(VIDEO::UTILS::GetResumeString(offset, m_chosenStackPart));
  }
  else if (URIUtils::IsStack(GetItem()->GetDynPath()))
  {
    if (const auto resume{UTILS::GetStackResumeOffsetAndPartNumber(*GetItem())}; resume)
    {
      const auto& [offset, partNumber] = *resume;
      return ChoosePlayOrResume(VIDEO::UTILS::GetResumeString(offset, partNumber));
    }
  }
  else
  {
    const VIDEO::UTILS::ResumeInformation resumeInfo{
        VIDEO::UTILS::GetItemResumeInformation(*GetItem())};
    if (resumeInfo.isResumable)
      return ChoosePlayOrResume(
          VIDEO::UTILS::GetResumeString(resumeInfo.startOffset, resumeInfo.partNumber));
  }
  return ACTION_PLAY_FROM_BEGINNING;
}

Action CVideoPlayActionProcessor::ChoosePlayOrResume(const std::string& resumeString)
{
  Action action = ACTION_PLAY_FROM_BEGINNING;
  if (!resumeString.empty())
  {
    CContextButtons choices;

    choices.Add(ACTION_RESUME, resumeString);
    choices.Add(ACTION_PLAY_FROM_BEGINNING, 12021); // Play from beginning

    action = static_cast<Action>(CGUIDialogContextMenu::ShowAndGetChoice(choices));
  }
  return action;
}

Action CVideoPlayActionProcessor::ChoosePlayOrResume(const CFileItem& item)
{
  const Action action{GetDefaultPlayAction()};
  if (action == VIDEO::GUILIB::ACTION_PLAY_OR_RESUME)
    return ChoosePlayOrResume(VIDEO::UTILS::GetResumeString(item));
  else
    return action;
}

std::optional<Action> CVideoPlayActionProcessor::ChooseVariant(Action action)
{
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(*GetItem())};
  CFileItemList variants;
  if (!reference ||
      !XFILE::CDirectory::GetDirectory(LIBRARIES::CMediaPath::VariantsPath(*reference), variants,
                                       "", XFILE::DIR_FLAG_DEFAULTS) ||
      variants.IsEmpty())
    return action;

  // Those in progress, the one played last first
  std::vector<std::shared_ptr<CFileItem>> inProgress;
  for (const auto& variant : variants)
  {
    if (variant->HasVideoInfoTag() && variant->GetVideoInfoTag()->GetResumePoint().IsPartWay())
      inProgress.push_back(variant);
  }
  std::ranges::stable_sort(
      inProgress, [](const auto& a, const auto& b)
      { return a->GetVideoInfoTag()->m_lastPlayed > b->GetVideoInfoTag()->m_lastPlayed; });
  const auto& strings{CServiceBroker::GetResourcesComponent().GetLocalizeStrings()};
  const auto nameOf{[](const CFileItem& variant)
                    {
                      const std::string labels{LIBRARIES::ShownLabelsOf(variant)};
                      return labels.empty() ? variant.GetLabel() : labels;
                    }};

  if (action == ACTION_PLAY_OR_RESUME && !inProgress.empty())
  {
    // One entry to resume each variant in progress, named by its labels
    constexpr int FIRST_VARIANT{100};
    CContextButtons choices;
    for (size_t i = 0; i < inProgress.size(); ++i)
    {
      const CBookmark& resume{inProgress[i]->GetVideoInfoTag()->GetResumePoint()};
      choices.Add(FIRST_VARIANT + static_cast<int>(i),
                  StringUtils::Format(strings.Get(12024), nameOf(*inProgress[i]),
                                      StringUtils::SecondsToTimeString(
                                          static_cast<long>(resume.timeInSeconds),
                                          TIME_FORMAT_HH_MM_SS))); // Resume "…" from ##:##:##
    }
    choices.Add(ACTION_PLAY_FROM_BEGINNING, 12021); // Play from beginning
    const int choice{CGUIDialogContextMenu::ShowAndGetChoice(choices)};
    if (choice < 0)
      return std::nullopt;
    if (choice >= FIRST_VARIANT)
    {
      SetItem(inProgress[choice - FIRST_VARIANT]);
      return ACTION_RESUME;
    }
    action = ACTION_PLAY_FROM_BEGINNING;
  }
  else if (action == ACTION_RESUME && !inProgress.empty())
  {
    SetItem(inProgress.front());
    return ACTION_RESUME;
  }

  // From the beginning: the default variant, else the one the user chooses
  for (const auto& variant : variants)
  {
    if (LIBRARIES::IsDefaultVariant(*variant) ||
        (variant->HasVideoInfoTag() && variant->GetVideoInfoTag()->IsDefaultVideoVersion()))
    {
      SetItem(variant);
      return ACTION_PLAY_FROM_BEGINNING;
    }
  }
  CFileItemList choices;
  for (const auto& variant : variants)
  {
    auto choice{std::make_shared<CFileItem>(*variant)};
    choice->SetLabel(nameOf(*variant));
    choices.Add(choice);
  }
  CGUIDialogSelect* dialog{CServiceBroker::GetGUI()->GetWindowManager().GetWindow<CGUIDialogSelect>(
      WINDOW_DIALOG_SELECT)};
  dialog->Reset();
  dialog->SetHeading(CVariant{21338}); // Select version
  dialog->SetItems(choices);
  dialog->SetUseDetails(true);
  dialog->Open();
  if (!dialog->IsConfirmed() || dialog->GetSelectedItem() < 0)
    return std::nullopt;
  SetItem(variants[dialog->GetSelectedItem()]);
  return ACTION_PLAY_FROM_BEGINNING;
}

unsigned int CVideoPlayActionProcessor::ChooseStackPart() const
{
  CFileItemList parts;
  XFILE::CDirectory::GetDirectory(GetItem()->GetDynPath(), parts, "", XFILE::DIR_FLAG_DEFAULTS);

  if (parts.IsEmpty())
  {
    CLog::LogF(LOGERROR, "Invalid item (empty stack)!");
    return 0; // done
  }

  for (int i = 0; i < parts.Size(); ++i)
  {
    parts[i]->SetLabel(StringUtils::Format(
        CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(23051), i + 1)); // Part #
  }

  CGUIDialogSelect* dialog{CServiceBroker::GetGUI()->GetWindowManager().GetWindow<CGUIDialogSelect>(
      WINDOW_DIALOG_SELECT)};

  dialog->Reset();
  dialog->SetHeading(CVariant{20324}); // Play part...
  dialog->SetItems(parts);
  dialog->Open();

  if (!dialog->IsConfirmed())
    return 0; // User cancelled the dialog.

  return dialog->GetSelectedItem() + 1; // part numbers are 1-based
}

void CVideoPlayActionProcessor::SetResumeData()
{
  const auto item{GetItem()};
  if (m_chosenStackPart)
  {
    const int64_t offset{VIDEO::UTILS::GetStackPartResumeOffset(*item, m_chosenStackPart)};
    if (offset <= 0)
    {
      SetStartData(); // No resume point in the chosen part
      return;
    }
    item->SetStartPartNumber(m_chosenStackPart);
    // A player state (DVD/Blu-ray) is only restored through the resume path
    if (item->GetVideoInfoTag()->GetResumePoint().HasSavedPlayerState())
      item->SetStartOffset(STARTOFFSET_RESUME);
    else
      item->SetStartOffset(offset);
  }
  else
  {
    item->SetStartPartNumber(1);
    item->SetStartOffset(STARTOFFSET_RESUME);
  }
}

void CVideoPlayActionProcessor::SetStartData()
{
  const auto item{GetItem()};
  if (m_chosenStackPart)
  {
    item->SetStartPartNumber(m_chosenStackPart);
    // Offset is unknown (-1, same as STARTOFFSET_RESUME) for disc stack parts not yet played,
    // so the part number alone selects the part
    const int64_t offset{VIDEO::UTILS::GetStackPartStartOffset(*item, m_chosenStackPart)};
    item->SetStartOffset(offset > 0 ? offset : 0);
  }
  else
  {
    item->SetStartPartNumber(1);
    item->SetStartOffset(0);
  }
}

bool CVideoPlayActionProcessor::OnResumeSelected()
{
  Play("");
  return true;
}

bool CVideoPlayActionProcessor::OnPlaySelected()
{
  std::string player;
  if (m_choosePlayer)
  {
    const std::vector<std::string> players{CPlayerUtils::GetPlayersForItem(*GetItem())};
    const CPlayerCoreFactory& playerCoreFactory{CServiceBroker::GetPlayerCoreFactory()};
    player = playerCoreFactory.SelectPlayerDialog(players);
    if (player.empty())
    {
      SetUserCancelled(true);
      return true; // User cancelled player selection. We're done.
    }
  }

  Play(player);
  return true;
}

void CVideoPlayActionProcessor::Play(const std::string& player)
{
  auto item{GetItem()};
  if (item->IsFolder() && item->HasVideoVersions())
  {
    //! @todo get rid of "videos with versions as folder" hack!
    item = std::make_shared<CFileItem>(*item);
    item->SetFolder(false);
  }

  item->SetProperty("playlist_type_hint", static_cast<int>(KODI::PLAYLIST::Id::TYPE_VIDEO));
  const ContentUtils::PlayMode mode{
      item->GetProperty(ITEM::PROPERTY::CHECK_AUTOPLAY_NEXT_ITEM).asBoolean()
          ? ContentUtils::PlayMode::CHECK_AUTO_PLAY_NEXT_ITEM
          : ContentUtils::PlayMode::PLAY_ONLY_THIS};
  VIDEO::UTILS::PlayItem(item, player, mode);
}

} // namespace KODI::VIDEO::GUILIB

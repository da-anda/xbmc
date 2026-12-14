/*
 *  Copyright (C) 2016-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "VideoFileItemListModifier.h"

#include "FileItem.h"
#include "FileItemList.h"
#include "ServiceBroker.h"
#include "filesystem/VideoDatabaseDirectory/DirectoryNode.h"
#include "library/AllItems.h"
#include "resources/LocalizeStrings.h"
#include "resources/ResourcesComponent.h"
#include "settings/AdvancedSettings.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "utils/AllItemUtils.h"
#include "utils/ItemProperties.h"
#include "video/VideoDatabase.h"
#include "video/VideoDbUrl.h"
#include "video/VideoFileItemClassify.h"
#include "video/VideoLibrary.h"
#include "video/VideoUtils.h"

#include <memory>
#include <optional>

using namespace KODI::VIDEO;
using namespace XFILE::VIDEODATABASEDIRECTORY;

namespace
{
//! Gives an "All seasons" item the episode counts of a TV show's seasons and a season's details
void ShowSeasonsOf(CFileItem& allSeasons, const CFileItemList& items)
{
  // set the number of watched and unwatched items accordingly
  int watched = 0;
  int unwatched = 0;
  int inprogress = 0;
  for (int i = 0; i < items.Size(); i++)
  {
    CFileItemPtr item = items[i];
    watched +=
        static_cast<int>(item->GetProperty(KODI::ITEM::PROPERTY::WATCHED_EPISODES).asInteger());
    unwatched +=
        static_cast<int>(item->GetProperty(KODI::ITEM::PROPERTY::UNWATCHED_EPISODES).asInteger());
    inprogress +=
        static_cast<int>(item->GetProperty(KODI::ITEM::PROPERTY::IN_PROGRESS_EPISODES).asInteger());
  }
  KODI::VIDEO::UTILS::SetEpisodeCounts(allSeasons, watched + unwatched, watched);
  allSeasons.SetProperty(KODI::ITEM::PROPERTY::IN_PROGRESS_EPISODES, inprogress);

  // @note: The items list may contain additional items that do not belong to the show.
  // This is the case of the up directory (..) or movies linked to the tvshow.
  // Iterate through the list till the first season type is found and the infotag can safely be copied.

  if (items.Size() > 1)
  {
    for (int i = 1; i < items.Size(); i++)
    {
      if (items[i]->HasVideoInfoTag() &&
          items[i]->GetVideoInfoTag()->GetMediaType() == KODI::MEDIA::TYPE::SEASON &&
          items[i]->GetVideoInfoTag()->m_iSeason > 0)
      {
        *allSeasons.GetVideoInfoTag() = *items[i]->GetVideoInfoTag();
        allSeasons.GetVideoInfoTag()->m_iSeason = -1;
        allSeasons.GetVideoInfoTag()->m_strPlot = "";
        break;
      }
    }
  }

  allSeasons.GetVideoInfoTag()->m_strTitle = allSeasons.GetLabel();
  allSeasons.GetVideoInfoTag()->m_iEpisode = watched + unwatched;
  allSeasons.GetVideoInfoTag()->SetPlayCount((unwatched == 0) ? 1 : 0);
  allSeasons.GetVideoInfoTag()->SetMediaType(KODI::MEDIA::TYPE::SEASON);
}

bool OnBottom()
{
  return CServiceBroker::GetSettingsComponent()
      ->GetAdvancedSettings()
      ->m_bVideoLibraryAllItemsOnBottom;
}
} // namespace

bool CVideoFileItemListModifier::CanModify(const CFileItemList &items) const
{
  if (IsVideoDb(items))
    return true;

  const std::optional<KODI::LIBRARIES::AllItem> all{KODI::LIBRARIES::AllItemOf(items)};
  return all && all->section == KODI::MEDIA::MediaSection::VIDEO;
}

bool CVideoFileItemListModifier::Modify(CFileItemList &items) const
{
  AddQueuingFolder(items);
  return true;
}

//  Add an "* All ..." folder to the CFileItemList
//  depending on the child node
void CVideoFileItemListModifier::AddQueuingFolder(CFileItemList& items)
{
  // always show "all" items by default
  if (!CServiceBroker::GetSettingsComponent()->GetSettings()->GetBool(CSettings::SETTING_VIDEOLIBRARY_SHOWALLITEMS))
    return;

  // no need for "all" item when only one item
  if (items.GetObjectCount() <= 1)
    return;

  if (const std::optional<KODI::LIBRARIES::AllItem> all{KODI::LIBRARIES::AllItemOf(items)};
      all && all->section == KODI::MEDIA::MediaSection::VIDEO)
  {
    const std::shared_ptr<CFileItem> allSeasons{KODI::UTILS::CreateAllItem(
        CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(all->label), all->path)};
    ShowSeasonsOf(*allSeasons, items);
    // A backend has no season of its own for all seasons, so it shows the show's art
    allSeasons->SetArt(items.GetArt());
    KODI::UTILS::AddAllItem(items, allSeasons, OnBottom());
    return;
  }

  if (!IsVideoDb(items))
    return;

  auto directoryNode = CDirectoryNode::ParseURL(items.GetPath());

  CFileItemPtr pItem;

  CVideoDbUrl videoUrl;
  if (!videoUrl.FromString(directoryNode->BuildPath()))
    return;

  // hack - as the season node might return episodes
  std::unique_ptr<CDirectoryNode> pNode(directoryNode);

  switch (pNode->GetChildType())
  {
    case NodeType::SEASONS:
    {
      const std::string& strLabel =
          CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(20366);
      videoUrl.AppendPath("-1/");
      pItem = KODI::UTILS::CreateAllItem(strLabel, videoUrl.ToString()); // "All Seasons"
      ShowSeasonsOf(*pItem, items);
      if (const std::optional<int> idSeason{LIBRARY::WithDatabase(
              [&pItem](CVideoDatabase& db) -> std::optional<int>
              { return db.GetSeasonId(pItem->GetVideoInfoTag()->m_iIdShow, -1); })})
        pItem->GetVideoInfoTag()->m_iDbId = *idSeason;
  }
  break;
  case NodeType::MUSICVIDEOS_ALBUM:
    videoUrl.AppendPath("-1/");
    pItem = KODI::UTILS::CreateAllItem(
        "* " + CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(16100),
        videoUrl.ToString()); // "* All Videos"
    break;
  default:
    break;
  }

  if (pItem)
    KODI::UTILS::AddAllItem(items, pItem, OnBottom());
}

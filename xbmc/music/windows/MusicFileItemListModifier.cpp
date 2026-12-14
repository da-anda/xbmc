/*
 *  Copyright (C) 2016-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "MusicFileItemListModifier.h"

#include "FileItem.h"
#include "FileItemList.h"
#include "ServiceBroker.h"
#include "filesystem/MusicDatabaseDirectory/DirectoryNode.h"
#include "library/AllItems.h"
#include "music/MusicDbUrl.h"
#include "music/MusicFileItemClassify.h"
#include "resources/LocalizeStrings.h"
#include "resources/ResourcesComponent.h"
#include "settings/AdvancedSettings.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "utils/AllItemUtils.h"

#include <memory>
#include <optional>

using namespace KODI;
using namespace XFILE::MUSICDATABASEDIRECTORY;

namespace
{
bool OnBottom()
{
  return CServiceBroker::GetSettingsComponent()
      ->GetAdvancedSettings()
      ->m_bMusicLibraryAllItemsOnBottom;
}
} // namespace

bool CMusicFileItemListModifier::CanModify(const CFileItemList &items) const
{
  if (MUSIC::IsMusicDb(items))
    return true;

  const std::optional<LIBRARIES::AllItem> all{LIBRARIES::AllItemOf(items)};
  return all && all->section == MEDIA::MediaSection::MUSIC;
}

bool CMusicFileItemListModifier::Modify(CFileItemList &items) const
{
  AddQueuingFolder(items);
  return true;
}

//  Add an "* All ..." folder to the CFileItemList
//  depending on the child node
void CMusicFileItemListModifier::AddQueuingFolder(CFileItemList& items)
{
  // always show "all" items by default
  if (!CServiceBroker::GetSettingsComponent()->GetSettings()->GetBool(
          CSettings::SETTING_MUSICLIBRARY_SHOWALLITEMS))
    return;

  // no need for "all" item when only one item
  if (items.GetObjectCount() <= 1)
    return;

  if (const std::optional<LIBRARIES::AllItem> all{LIBRARIES::AllItemOf(items)};
      all && all->section == MEDIA::MediaSection::MUSIC)
  {
    UTILS::AddAllItem(
        items,
        UTILS::CreateAllItem(
            CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(all->label),
            all->path),
        OnBottom());
    return;
  }

  if (!MUSIC::IsMusicDb(items))
    return;

  auto directoryNode = CDirectoryNode::ParseURL(items.GetPath());

  CFileItemPtr pItem;

  CMusicDbUrl musicUrl;
  if (!musicUrl.FromString(directoryNode->BuildPath()))
    return;

  auto nodeChildType = directoryNode->GetChildType();

  // No need for "*all" when overview node and child node is "albums" or "artists"
  // without options (hence all albums or artists unfiltered).
  if (directoryNode->GetType() == NodeType::OVERVIEW &&
      (nodeChildType == NodeType::ARTIST || nodeChildType == NodeType::ALBUM) &&
      musicUrl.GetOptions().empty())
    return;
  // Smart playlist rules on parent node do not get applied to child nodes so no "*all"
  // ! @Todo: Remove this allowing "*all" once rules do get applied to child nodes.
  if (directoryNode->GetType() == NodeType::OVERVIEW &&
      (nodeChildType == NodeType::ARTIST || nodeChildType == NodeType::ALBUM) &&
      musicUrl.HasOption("xsp"))
    return;

  switch (nodeChildType)
  {
    case NodeType::ARTIST:
      musicUrl.AppendPath("-1/");
      pItem = UTILS::CreateAllItem(
          CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(15103),
          musicUrl.ToString()); // "All Artists"
      break;

    //  All album related nodes
    case NodeType::ALBUM:
    case NodeType::ALBUM_RECENTLY_PLAYED:
    case NodeType::ALBUM_RECENTLY_ADDED:
    case NodeType::ALBUM_TOP100:
      musicUrl.AppendPath("-1/");
      pItem = UTILS::CreateAllItem(
          CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(15102),
          musicUrl.ToString()); // "All Albums"
      break;

    //  Disc node
    case NodeType::DISC:
      musicUrl.AppendPath("-1/");
      pItem = UTILS::CreateAllItem(
          CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(38075),
          musicUrl.ToString()); // "All Discs"
      break;

    default:
      break;
  }

  if (pItem)
    UTILS::AddAllItem(items, pItem, OnBottom());
}

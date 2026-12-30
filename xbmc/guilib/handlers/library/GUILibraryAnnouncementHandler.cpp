/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "GUILibraryAnnouncementHandler.h"

#include "FileItem.h"
#include "FileItemList.h"
#include "GUIUserMessages.h"
#include "PlayListPlayer.h"
#include "ServiceBroker.h"
#include "application/Application.h"
#include "guilib/GUIComponent.h"
#include "guilib/GUIWindowManager.h"
#include "guilib/WindowIDs.h"
#include "interfaces/AnnouncementEvents.h"
#include "interfaces/AnnouncementManager.h"
#include "library/LibraryManager.h"
#include "media/ItemCapabilities.h"
#include "media/LibraryItemReference.h"
#include "media/MediaType.h"
#include "playlists/PlayList.h"

#include <algorithm>
#include <memory>
#include <string>
#include <tuple>
#include <variant>
#include <vector>

namespace
{
//! Asks the windows to refresh a listing of an affected type; none for any type
void RefreshListingsOf(const std::vector<KODI::MEDIA::MediaType>& affected)
{
  std::vector<std::string> names;
  for (const auto& type : affected)
    names.push_back(KODI::MEDIA::NameOf(type));
  CGUIMessage message(GUI_MSG_NOTIFY_ALL, 0, 0, GUI_MSG_LIBRARY_CHANGED);
  message.SetStringParams(names);
  CServiceBroker::GetGUI()->GetWindowManager().SendThreadMessage(message);
}

/*!
 * \brief Whether an item displays art of the changed item: it is that item, or it shows art from
 * items of that type, e.g. a song showing its album's thumb ("album.thumb").
 */
bool ShowsArtOf(const CFileItem& item, const KODI::MEDIA::ItemReference& changed)
{
  if (KODI::MEDIA::ReferenceOf(item) == changed)
    return true;
  const std::string prefix{KODI::MEDIA::NameOf(changed.type) + "."};
  return std::ranges::any_of(item.GetArt(),
                             [&prefix](const auto& art) { return art.first.starts_with(prefix); });
}

//! Updates the art of the playing item and of playlist items after a library item's art changed
void UpdateArtShownOf(const KODI::MEDIA::ItemReference& changed)
{
  if (ShowsArtOf(g_application.CurrentFileItem(), changed))
    g_application.UpdateCurrentPlayArt();

  using KODI::PLAYLIST::Id;
  for (const auto& [id, path, window] :
       {std::tuple{Id::TYPE_MUSIC, "playlistmusic://", WINDOW_MUSIC_PLAYLIST},
        std::tuple{Id::TYPE_VIDEO, "playlistvideo://", WINDOW_VIDEO_PLAYLIST}})
  {
    // The art loads again when the playlist is shown
    bool cleared{false};
    const KODI::PLAYLIST::CPlayList& playlist{CServiceBroker::GetPlaylistPlayer().GetPlaylist(id)};
    for (int i = 0; i < playlist.size(); ++i)
    {
      if (ShowsArtOf(*playlist[i], changed))
      {
        playlist[i]->ClearArt();
        cleared = true;
      }
    }
    if (cleared)
      CFileItemList(path).RemoveDiscCache(window);
  }
}
} // namespace

CGUILibraryAnnouncementHandler::CGUILibraryAnnouncementHandler()
{
  CServiceBroker::GetAnnouncementManager()->AddAnnouncer(this, ANNOUNCEMENT::LibraryBackend);
}

CGUILibraryAnnouncementHandler::~CGUILibraryAnnouncementHandler()
{
  CServiceBroker::GetAnnouncementManager()->RemoveAnnouncer(this);
}

void CGUILibraryAnnouncementHandler::OnLibraryBackendEvent(
    const ANNOUNCEMENT::LibraryBackendEvent& event)
{
  namespace LIBRARY = ANNOUNCEMENT::EVENT::LIBRARY;
  if (const auto* update = std::get_if<LIBRARY::Update>(&event); update && update->item)
  {
    auto item{std::make_shared<CFileItem>(*update->item)};
    if (update->replaces)
    {
      // Its path may differ from the one the replaced item is listed by, so it is named
      CGUIMessage message(GUI_MSG_NOTIFY_ALL, 0, 0, GUI_MSG_ITEM_REPLACED, 0, item);
      message.SetStringParams({update->replaces->backend,
                               KODI::MEDIA::NameOf(update->replaces->type), update->replaces->id});
      CServiceBroker::GetGUI()->GetWindowManager().SendThreadMessage(message);
    }
    else
    {
      // A listing may label the item its own way, such as a variant by its edition; only a change
      // of the title changes its labels
      const bool keepLabels{!update->changed.empty() &&
                            !update->changed.contains(KODI::MEDIA::Capability::EDIT_DETAILS)};
      // Windows find the item by its path, which is the same in every listing, and take from it
      // what changed
      CGUIMessage message(GUI_MSG_NOTIFY_ALL, 0, 0, GUI_MSG_UPDATE_ITEM,
                          keepLabels ? GUI_MSG_FLAG_KEEP_CURRENT_LABELS : 0, item);
      std::vector<std::string> changed;
      for (const KODI::MEDIA::Capability capability : update->changed)
        changed.emplace_back(KODI::MEDIA::NameOf(capability));
      message.SetStringParams(changed);
      CServiceBroker::GetGUI()->GetWindowManager().SendThreadMessage(message);
    }

    if (const auto reference{KODI::MEDIA::ReferenceOf(*update->item)})
      UpdateArtShownOf(*reference);
  }
  else if (const auto* refresh = std::get_if<LIBRARY::Refresh>(&event);
           refresh && !refresh->backend.empty())
    RefreshListingsOf(refresh->affected);
}

std::optional<KODI::MEDIA::ItemReference> CGUILibraryAnnouncementHandler::ReplacedItemOf(
    const CGUIMessage& message)
{
  if (message.GetParam1() != GUI_MSG_ITEM_REPLACED || message.GetNumStringParams() != 3)
    return std::nullopt;
  return KODI::MEDIA::ItemReference{message.GetStringParam(0),
                                    KODI::MEDIA::MediaType::Of(message.GetStringParam(1)),
                                    message.GetStringParam(2)};
}

std::shared_ptr<CFileItem> CGUILibraryAnnouncementHandler::LibraryChangeOf(
    const CGUIMessage& message, const CFileItem& shown)
{
  if (message.GetMessage() != GUI_MSG_NOTIFY_ALL || !message.GetItem())
    return nullptr;
  const std::optional<KODI::MEDIA::ItemReference> reference{KODI::MEDIA::ReferenceOf(shown)};
  if (!reference)
    return nullptr;
  auto item{std::static_pointer_cast<CFileItem>(message.GetItem())};
  if (message.GetParam1() == GUI_MSG_UPDATE_ITEM && KODI::MEDIA::ReferenceOf(*item) == reference)
    return item;
  if (ReplacedItemOf(message) == reference)
    return item;
  return nullptr;
}

std::set<KODI::MEDIA::Capability> CGUILibraryAnnouncementHandler::ChangedAspectsOf(
    const CGUIMessage& message)
{
  std::set<KODI::MEDIA::Capability> changed;
  if (message.GetParam1() != GUI_MSG_UPDATE_ITEM)
    return changed;
  for (size_t i = 0; i < message.GetNumStringParams(); ++i)
  {
    if (const auto capability{KODI::MEDIA::CapabilityFromName(message.GetStringParam(i))})
      changed.insert(*capability);
  }
  return changed;
}

void CGUILibraryAnnouncementHandler::UpdateItem(const std::shared_ptr<CFileItem>& item, int flags)
{
  if (!item || KODI::LIBRARIES::CLibraryManager::IsLibraryItem(*item))
    return;
  CGUIMessage message(GUI_MSG_NOTIFY_ALL, 0, 0, GUI_MSG_UPDATE_ITEM, flags, item);
  CServiceBroker::GetGUI()->GetWindowManager().SendThreadMessage(message);
}

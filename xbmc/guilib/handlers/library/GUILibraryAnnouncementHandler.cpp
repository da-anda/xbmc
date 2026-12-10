/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "GUILibraryAnnouncementHandler.h"

#include "FileItem.h"
#include "GUIUserMessages.h"
#include "ServiceBroker.h"
#include "guilib/GUIComponent.h"
#include "guilib/GUIWindowManager.h"
#include "interfaces/AnnouncementEvents.h"
#include "interfaces/AnnouncementManager.h"
#include "media/LibraryItemReference.h"
#include "media/MediaType.h"

#include <memory>
#include <string>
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
    // Windows find the item by its path, which is the same in every listing
    CGUIMessage message(GUI_MSG_NOTIFY_ALL, 0, 0, GUI_MSG_UPDATE_ITEM, 0,
                        std::make_shared<CFileItem>(*update->item));
    CServiceBroker::GetGUI()->GetWindowManager().SendThreadMessage(message);

    // Listings of the types holding it may show it too, such as a season its watched episodes
    const auto reference{KODI::MEDIA::ReferenceOf(*update->item)};
    std::vector<KODI::MEDIA::MediaType> holding;
    for (const auto& type : update->affected)
    {
      if (!reference || type != reference->type)
        holding.push_back(type);
    }
    if (!holding.empty())
      RefreshListingsOf(holding);
  }
  else if (const auto* refresh = std::get_if<LIBRARY::Refresh>(&event);
           refresh && !refresh->backend.empty())
    RefreshListingsOf(refresh->affected);
}

void CGUILibraryAnnouncementHandler::UpdateItem(const std::shared_ptr<CFileItem>& item, int flags)
{
  if (!item || KODI::MEDIA::ReferenceOf(*item))
    return;
  CGUIMessage message(GUI_MSG_NOTIFY_ALL, 0, 0, GUI_MSG_UPDATE_ITEM, flags, item);
  CServiceBroker::GetGUI()->GetWindowManager().SendThreadMessage(message);
}

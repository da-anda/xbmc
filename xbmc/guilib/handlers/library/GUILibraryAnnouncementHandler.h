/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "interfaces/IAnnouncer.h"
#include "media/ItemCapabilities.h"
#include "media/LibraryItemReference.h"

#include <memory>
#include <optional>
#include <set>

class CFileItem;
class CGUIMessage;

/*!
 * \brief Updates the windows for library events of the library backends: a changed item in every
 * window, a replaced item where the item it replaces is listed, and the active window's listing if
 * it lists a type the change affects. Also updates the art of the playing item and of playlist
 * items when it comes from the changed item, e.g. a song showing its album's thumb.
 */
class CGUILibraryAnnouncementHandler : public ANNOUNCEMENT::IAnnouncer
{
public:
  CGUILibraryAnnouncementHandler();
  ~CGUILibraryAnnouncementHandler() override;

  void OnLibraryBackendEvent(const ANNOUNCEMENT::LibraryBackendEvent& event) override;

  /*!
   * \brief Updates a changed item in every window listing it, unless it's a library item: its
   * library reports the change, which updates the windows from what it stored.
   * \param flags GUI_MSG_FLAG_... for GUI_MSG_UPDATE_ITEM
   */
  static void UpdateItem(const std::shared_ptr<CFileItem>& item, int flags = 0);

  //! \brief The item a GUI_MSG_ITEM_REPLACED names as the one its item replaces.
  static std::optional<KODI::MEDIA::ItemReference> ReplacedItemOf(const CGUIMessage& message);

  /*!
   * \brief The item a library change gives for a library item a dialog shows: the item a
   * GUI_MSG_UPDATE_ITEM carries for it, or the one a GUI_MSG_ITEM_REPLACED carries in its place;
   * nullptr for any other message.
   */
  static std::shared_ptr<CFileItem> LibraryChangeOf(const CGUIMessage& message,
                                                    const CFileItem& shown);

  //! \brief What a GUI_MSG_UPDATE_ITEM names as changed of its item; empty for anything.
  static std::set<KODI::MEDIA::Capability> ChangedAspectsOf(const CGUIMessage& message);
};

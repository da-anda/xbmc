/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "interfaces/IAnnouncer.h"

/*!
 * \brief Updates the windows for library events of the library backends: a changed item in every
 * window, and the active window's listing after items it may list were added or removed.
 */
class CGUILibraryAnnouncementHandler : public ANNOUNCEMENT::IAnnouncer
{
public:
  CGUILibraryAnnouncementHandler();
  ~CGUILibraryAnnouncementHandler() override;

  void OnLibraryBackendEvent(const ANNOUNCEMENT::LibraryBackendEvent& event) override;
};

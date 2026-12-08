/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

class CFileItem;

namespace KODI::LIBRARIES
{
struct ItemChanges;

/*!
 * \brief Stores a change to an item of a library backend in the background, so the GUI doesn't
 * wait for the backend, and tells the user if it fails. For changes nothing waits for, such as a
 * rating while playing.
 * \return false for an item of no library backend, whose change the caller stores itself
 */
bool UpdateItemInBackground(const CFileItem& item, const ItemChanges& changes);

/*!
 * \brief Stores a change to an item of a library backend while the busy dialog shows, and tells
 * the user if it fails. For a change the GUI refreshes after, such as an edit in a dialog, so the
 * refreshed listing has it.
 * \return false if it wasn't stored, or for an item of no library backend
 */
bool UpdateItemWaiting(const CFileItem& item, const ItemChanges& changes);

//! \brief Has the backend of an item look up its information again, as UpdateItemWaiting() does.
bool RefreshItemWaiting(const CFileItem& item);

//! \brief Has the backend of an item remove it from its library, as UpdateItemWaiting() does.
bool RemoveItemWaiting(const CFileItem& item);
} // namespace KODI::LIBRARIES

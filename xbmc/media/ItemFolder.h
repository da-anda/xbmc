/*
 *  Copyright (C) 2027 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <string>

class CFileItem;

namespace KODI::MEDIA
{
/*!
 * \brief The folder an item belongs to, whose items are its siblings, such as to play on from it:
 * the listing it was in (ITEM::PROPERTY::PARENT_PATH), else the folder of its path. A library item
 * by its identity path belongs to its holder, such as an episode to its season, else to the node
 * of its type, never to a whole section.
 * \return empty if there is none
 */
std::string FolderOf(const CFileItem& item);
} // namespace KODI::MEDIA

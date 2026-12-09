/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "library/LibraryNode.h"

#include <chrono>
#include <set>
#include <string>
#include <vector>

/*!
 * \brief The disk cache of listings that can hold items of library backends.
 *
 * Windows save listings that were slow to build. Those of library paths are named by their media
 * group, so a change a backend reports clears the cached listings of the groups it serves only.
 * They are used for a few minutes only: backends that can't push rely on that.
 */
namespace KODI::LIBRARIES::LISTING_CACHE
{
//! \brief How long a cached listing is used.
constexpr std::chrono::minutes LIFETIME{5};

/*!
 * \brief The file name prefix of the cached listing of \p path: "lib-video-" or "lib-audio-",
 * "lib-mixed-" for a listing of no single group (such as media://), and empty for a path that
 * isn't a library path.
 */
std::string PrefixOf(const std::string& path);

//! \brief Whether \p cacheFile is a cached listing of a library path older than LIFETIME.
bool IsExpired(const std::string& cacheFile);

//! \brief The groups of content types; every group for a content type of no known group.
std::set<MediaGroup> GroupsOf(const std::vector<std::string>& contentTypes);

/*!
 * \brief Clears the cached listings of \p groups, those of no single group, and those of smart
 * playlists, which list from every backend.
 */
void Clear(const std::set<MediaGroup>& groups);
} // namespace KODI::LIBRARIES::LISTING_CACHE

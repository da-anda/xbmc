/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "media/MediaType.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class CFileItem;

namespace KODI::MEDIA
{

//! \brief The backend instance ids of the local video and music databases.
inline constexpr std::string_view LOCAL_VIDEO_LIBRARY{"database/video"};
inline constexpr std::string_view LOCAL_MUSIC_LIBRARY{"database/music"};

/*!
 * \brief The list item property naming a backend instance: the one a library item belongs to, or
 * the one an item of the backends listings stands for.
 */
inline constexpr const char* PROPERTY_BACKEND{"library.backend"};

//! \brief The list item property telling skins a backend instance or a linked item is unavailable
inline constexpr const char* PROPERTY_UNAVAILABLE{"library.unavailable"};

//! \brief Whether a backend instance id is one of the local databases.
constexpr bool IsLocalLibrary(std::string_view backend)
{
  return backend == LOCAL_VIDEO_LIBRARY || backend == LOCAL_MUSIC_LIBRARY;
}

//! \brief The local database that keeps items of a type: music for artists, albums and songs.
std::string_view LocalLibraryOf(TYPE type);

/*!
 * \brief Which library item a list item is: the backend instance that owns it, its kind and the id
 * the backend gives it. Ids are unique only within one backend instance and kind.
 */
struct ItemReference
{
  //! "<provider>/<instance>"
  std::string backend;
  MediaType type{TYPE::NONE};
  std::string id;

  bool IsLocal() const { return IsLocalLibrary(backend); }

  //! \brief The database id of an item of the local libraries. Nullopt for any other item.
  std::optional<int> LocalId() const;

  bool operator==(const ItemReference&) const = default;
};

/*!
 * \brief The library item \p item is. A backend sets it on the items it lists; an item of the local
 * libraries has one from its database id. Nullopt for any other item, such as a plugin listing,
 * whatever database id it claims.
 */
std::optional<ItemReference> ReferenceOf(const CFileItem& item);

/*!
 * \brief Marks \p item as the library item \p reference names. Kept in list item properties, so it
 * stays with copies of the item.
 */
void SetReference(CFileItem& item, const ItemReference& reference);

/*!
 * \brief The items holding \p item, as its backend named them: the season and the show of an
 * episode, the set of a movie, the album of a song. Empty if it named none.
 */
std::vector<ItemReference> HoldersOf(const CFileItem& item);

/*!
 * \brief Sets the items holding \p item. Kept in a list item property, so they stay with copies of
 * the item.
 */
void SetHolders(CFileItem& item, const std::vector<ItemReference>& holders);

/*!
 * \brief The ids an item has in external databases, by the database's name: "imdb", "tmdb",
 * "tvdb", "musicbrainz", ... Whoever has the same id has the same item, across backends.
 */
using ExternalIds = std::map<std::string, std::string, std::less<>>;

//! \brief The external ids its backend gave \p item; empty if none.
ExternalIds ExternalIdsOf(const CFileItem& item);

/*!
 * \brief Sets the external ids of \p item. Kept in a list item property, so they stay with copies
 * of the item.
 */
void SetExternalIds(CFileItem& item, const ExternalIds& ids);

} // namespace KODI::MEDIA

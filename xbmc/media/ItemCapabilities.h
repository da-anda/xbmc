/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <optional>
#include <string_view>

class CFileItem;

namespace KODI::MEDIA
{

/*!
 * \brief A library feature an item may support.
 *
 * Every capability that changes stored data needs a profile that may write to the
 * databases (or the master user); only the *_LIST capabilities don't.
 *
 * A capability states what the item is able to do. Transient state is left to the caller:
 * whether a library scan is running, whether a scraper is set for the item's source, the
 * item's current watched state or resume point, and database lookups such as whether
 * any TV show exists to link a movie to.
 */
enum class Capability
{
  PROGRESS, //!< Mark as watched or unwatched; play count stored after playback
  RESUME, //!< Store or reset a resume point
  USER_RATING, //!< Set the user rating
  EDIT_DETAILS, //!< Edit stored details such as the title or sort title
  CHOOSE_ART, //!< Choose the artwork
  REFRESH, //!< Look up the information again
  DELETE, //!< Remove from the library
  SETS, //!< Change a movie's set, or a set's movies
  TAGS, //!< Add items to or remove them from a tag
  VERSIONS_LIST, //!< Show the versions of a movie
  VERSIONS_MANAGE, //!< Add, remove or change the versions of a movie
  EXTRAS_LIST, //!< Show the extras of a movie
  EXTRAS_MANAGE, //!< Add, remove or rename the extras of a movie
  RELATED_LIST, //!< Show the related items of an item, such as a movie's sequel
  LINK_TVSHOW, //!< Link a movie to a TV show, or unlink it
  SCAN_NEW_CONTENT, //!< Scan a TV show for new episodes
};

/*!
 * \brief The capability a skin names, e.g. "UserRating" for USER_RATING: its name without
 * underscores, in any case. Empty for any other text.
 */
std::optional<Capability> CapabilityFromName(std::string_view name);

//! \brief The name of a capability, such as "userrating" for USER_RATING.
std::string_view NameOf(Capability capability);

/*!
 * \brief Whether \p item supports \p capability for the current profile.
 *
 * An item the local video or music library holds is one whose library item reference names the
 * local libraries (see ReferenceOf()). Its path may point anywhere, including to a plugin.
 */
bool Can(const CFileItem& item, Capability capability);

/*!
 * \brief Whether \p item supports \p capability, for a user who may or may not write to the
 * databases. The library manager answers, with the library's rules and then the item's backend;
 * items without a reference by CanByPath().
 */
bool Can(const CFileItem& item, Capability capability, bool userCanWrite);

/*!
 * \brief What Kodi supports for \p item by its path, whether it is in a library or not, whatever
 * the profile: play state kept by file, refreshing through the scraper of its folder.
 */
bool CanByPath(const CFileItem& item, Capability capability);

} // namespace KODI::MEDIA

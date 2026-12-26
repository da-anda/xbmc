/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

class CFileItem;

namespace KODI::MEDIA
{

/*!
 * \brief A library feature an item may support.
 *
 * Every capability that changes stored data needs a profile that may write to the
 * databases (or the master user); only VARIANTS and EXTRAS don't.
 *
 * A capability states what the item is able to do. Transient state is left to the caller:
 * whether a library scan is running, whether a scraper is set for the item's source, the
 * item's current watched state or resume point, and database lookups such as whether
 * any TV show exists to link a movie to.
 */
enum class Capability
{
  PROGRESS, //!< Finished marks; play count stored after playback
  MARK_FINISHED, //!< Mark as finished, such as "Mark as watched"
  MARK_UNFINISHED, //!< Mark as unfinished, such as "Mark as unwatched"
  RESUME, //!< Resume; resume point stored after playback
  CLEAR_POSITION, //!< Reset the resume point
  USER_RATING, //!< Set the user rating
  EDIT_DETAILS, //!< Edit stored details such as the title or sort title
  CHOOSE_ART, //!< Choose the artwork
  REFRESH, //!< Look up the information again
  DELETE, //!< Remove from the library
  MANAGE_SETS, //!< Change a movie's set, or a set's movies
  MANAGE_TAGS, //!< Add items to or remove them from a tag
  VARIANTS, //!< Show the versions of a movie
  MANAGE_VARIANTS, //!< Add, remove or change the versions of a movie
  EXTRAS, //!< Show the extras of a movie
  MANAGE_EXTRAS, //!< Add, remove or rename the extras of a movie
  LINK_TVSHOW, //!< Link a movie to a TV show, or unlink it
  SCAN_NEW_CONTENT, //!< Scan a TV show for new episodes
};

/*!
 * \brief The capability a skin names, e.g. "UserRating" for USER_RATING: its name without
 * underscores, in any case. Empty for any other text.
 */
std::optional<Capability> CapabilityFromName(std::string_view name);

/*!
 * \brief The main capability that \p capability belongs to, e.g. PROGRESS for MARK_FINISHED.
 * An item supports a sub-capability only if it supports its main capability. Empty for a main
 * capability.
 */
std::optional<Capability> MainOf(Capability capability);

//! \brief The name of \p capability, as skins and add-ons write it in lower case.
std::string_view NameOf(Capability capability);

/*!
 * \brief One capability element of an add-on's declaration, with the names of its
 * sub-capabilities given in its <with> and <without> elements.
 */
struct CapabilityDeclaration
{
  std::string type;
  std::vector<std::string> with;
  std::vector<std::string> without;
};

/*!
 * \brief What an add-on declares: each declared capability with its members, except those in
 * <without>, and the additions in <with>. A name that isn't a main capability, or that names a
 * sub-capability of another kind or of another capability, is added to \p ignored instead.
 */
std::set<Capability> Declared(const std::vector<CapabilityDeclaration>& declarations,
                              std::vector<std::string>& ignored);

/*!
 * \brief What is left of \p capabilities after an item's list, such as "progress -markunfinished".
 * Names without a minus keep only these: a main capability with its sub-capabilities, a
 * sub-capability with its main capability. Names with a minus remove a capability with its
 * sub-capabilities. Unknown names are ignored.
 */
std::set<Capability> Narrowed(const std::set<Capability>& capabilities, std::string_view list);

/*!
 * \brief Whether \p item supports \p capability for the current profile.
 *
 * An item the local video or music library holds is one with a database id that is not
 * listed by a plugin. Its path may point anywhere, including to a plugin. A video item whose
 * path is a plugin path counts as listed by the plugin unless that path is the item's library
 * file.
 */
bool Can(const CFileItem& item, Capability capability);

/*!
 * \brief Whether \p item supports \p capability, for a user who may or may not write to the
 * databases.
 */
bool Can(const CFileItem& item, Capability capability, bool userCanWrite);

} // namespace KODI::MEDIA

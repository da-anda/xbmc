/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "media/MediaSection.h"
#include "utils/LabelFormatter.h"
#include "utils/SortUtils.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace KODI::LIBRARIES
{

//! \brief The kinds of library listings that are no media type.
namespace LISTING_KIND
{
inline constexpr std::string_view YEAR{"year"};
//! The roles of the people of songs: artist, composer, ...
inline constexpr std::string_view ROLE{"role"};
//! People in any role
inline constexpr std::string_view PERSON{"person"};
//! The labels of variants of a type: editions, releases, ...
inline constexpr std::string_view VARIANT{"variant"};
//! The related items of an item, of any type
inline constexpr std::string_view RELATED{"related"};
} // namespace LISTING_KIND

/*!
 * \brief Where a library listing comes from, as far as that changes its sort methods and labels.
 */
enum class ListingOrigin
{
  //! A node of the library
  NODE,
  //! A listing known by its content only: a smart playlist, a library folder or a UPnP server
  CONTENT,
  //! The songs of single releases
  SINGLES,
  //! The TV shows in progress
  IN_PROGRESS,
  //! The items added last, newest first
  ADDED_LAST,
  //! The items played last, latest first
  PLAYED_LAST,
  //! The items played most, most played first
  PLAYED_MOST,
};

/*!
 * \brief What a library listing lists, which decides how it can be sorted and how its items are
 * labelled.
 */
struct ListingContext
{
  MEDIA::MediaSection section{MEDIA::MediaSection::VIDEO};
  //! The kind of the listed items: the name of a media type (MEDIA::NameOf()) or a LISTING_KIND
  std::string kind{};
  //! The kind of the item the listing lists the children of, e.g. "season"; empty for none
  std::string parent{};
  ListingOrigin origin{ListingOrigin::NODE};

  bool operator==(const ListingContext&) const = default;
};

//! \brief A way to sort a library listing, and the labels of its items when sorted that way.
struct LibrarySortOption
{
  SortBy sortBy{SortBy::NONE};
  SortAttribute attributes{SortAttributeNone};
  //! The id of the localized name of the sort method
  int label{0};
  LABEL_MASKS masks;
};

/*!
 * \brief The sort methods of a library listing and how it starts: the global view states
 * (VIEW::STATE) it reads its view mode and sorting from, and the one changes to its view are kept
 * in besides its own path.
 */
struct LibraryListing
{
  std::vector<LibrarySortOption> sortOptions;
  //! The global view state of the view mode; empty for the list view
  std::string viewState;
  //! The global view state of the sort method and order where they are not set below
  std::string sortState;
  //! The global view state changes to the view are saved to; empty for none
  std::string saveState;
  //! The sort method to start with, when it is not the one of sortState
  std::optional<SortBy> sortBy;
  //! The sort order to start with, when it is not the one of sortState; NONE for the sort
  //! method's own
  std::optional<SortOrder> sortOrder;
  //! The labels of the items in the order a smart playlist defines
  LABEL_MASKS playlistMasks;
};

/*!
 * \brief The one place that knows the sort methods and labels of library listings, by what a
 * listing lists. It reads the settings they depend on: ignoring articles, the sort names of
 * artists, the track and album formats and the use of original release dates.
 */
class CLibrarySortOptions
{
public:
  /*!
   * \brief The sort methods and the start of a listing.
   * \param context What the listing lists. Without an entry for its parent, the entry of its kind
   * without a parent applies.
   * \return Nullopt for a listing that is not known.
   */
  static std::optional<LibraryListing> Get(const ListingContext& context);
};

} // namespace KODI::LIBRARIES

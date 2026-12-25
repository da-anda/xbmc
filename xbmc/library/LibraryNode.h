/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "media/LibraryItemReference.h"
#include "media/MediaType.h"
#include "utils/SortUtils.h"

#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace KODI::MEDIA
{
class CLibraryQuery;
}

/*!
 * \brief The browse model of the library backends. A library is a tree of nodes: collections
 * (genre, set, TV show, season, artist, album, person, year, ...) and items (movie, episode,
 * song, ...). Every listing is "the children of a node, of a kind, narrowed by a query"; special
 * listings such as the items added last are such listings with an order and a limit.
 */
namespace KODI::LIBRARIES
{

/*!
 * \brief The roles a person can have on an item. A role belongs to the link between a person and
 * an item, so one person can have several, also on the same item.
 */
namespace ROLE
{
inline constexpr std::string_view ACTOR{"actor"};
inline constexpr std::string_view DIRECTOR{"director"};
inline constexpr std::string_view WRITER{"writer"};
inline constexpr std::string_view ARTIST{"artist"};
inline constexpr std::string_view ALBUM_ARTIST{"albumartist"};
} // namespace ROLE

/*!
 * \brief Types of labels a variant has, for what its streams don't tell. Content types declare
 * which of them their variants have.
 */
namespace VARIANT_LABEL
{
//! Such as theatrical, director's cut, extended, remastered
inline constexpr std::string_view EDITION{"edition"};
//! How the copy was made, such as a Blu-ray rip, a remux or a web download
inline constexpr std::string_view RELEASE{"release"};
} // namespace VARIANT_LABEL

/*!
 * \brief Kodi's types of categories: typed values items carry, which can be identified by something
 * other than their text. Content types declare which of them their items carry.
 */
namespace CATEGORY
{
inline constexpr std::string_view GENRE{"genre"};
inline constexpr std::string_view STUDIO{"studio"};
inline constexpr std::string_view COUNTRY{"country"};
inline constexpr std::string_view RECORD_LABEL{"recordlabel"};
inline constexpr std::string_view MOOD{"mood"};
inline constexpr std::string_view STYLE{"style"};
inline constexpr std::string_view THEME{"theme"};
} // namespace CATEGORY

/*!
 * \brief Kodi's types of related links between items. An owned type makes the linked item an extra
 * of the item, listed only through it.
 */
namespace RELATED
{
//! An extra nothing more specific fits
inline constexpr std::string_view EXTRA{"extra"};
inline constexpr std::string_view TRAILER{"trailer"};
//! An album of an artist's discography, which may be in no library
inline constexpr std::string_view DISCOGRAPHY{"discography"};
} // namespace RELATED

/*!
 * \brief The kind of media a content type is, which decides where Kodi shows it (the video or the
 * music library), not how its items play. Pictures and games join with their content types.
 */
enum class MediaGroup
{
  VIDEO,
  AUDIO,
};

//! \brief A kind of node that is no media type.
enum class Facet
{
  NONE,
  //! A person in any role: actor, director, artist, composer, ...
  PERSON,
  YEAR,
  //! The role of a music artist: composer, conductor, ...
  ROLE,
  //! A label of variants of a type, such as the edition "Director's Cut"
  VARIANT,
  //! A category of a type, such as the genre "Drama"
  CATEGORY,
  //! A free label, identified by its text only
  TAG,
};

//! \brief What a node is: a media type, or a facet, with the name below the facet.
struct Kind
{
  Kind() = default;
  Kind(MEDIA::TYPE type) : type(type) {}
  Kind(MEDIA::MediaType type) : type(std::move(type)) {}
  Kind(Facet facet, std::string subtype = {}) : facet(facet), subtype(std::move(subtype)) {}

  //! NONE for a facet
  MEDIA::MediaType type{MEDIA::TYPE::NONE};
  Facet facet{Facet::NONE};
  //! The name below the facet, of an open vocabulary: the role of a person (empty for any role),
  //! the type of a variant label or of a category
  std::string subtype;

  bool operator==(const Kind&) const = default;
};

//! \brief A node of a backend's tree: the item it is, and what kind of node it is.
struct Node
{
  //! The backend and the id; the id of a year is the year. A combined value has no backend; its id
  //! is its text.
  MEDIA::ItemReference reference;
  Kind kind{};
  //! Of a combined category value, the external ids it was merged by
  MEDIA::ExternalIds externalIds{};

  bool operator==(const Node&) const = default;
};

/*!
 * \brief What a listed item can carry beyond its base set, named in the library model's terms.
 */
enum class Detail
{
  ART,
  //! Everyone credited on the item, in every role
  PEOPLE,
  //! The scores of every rating source, besides the default one of the base set
  RATINGS,
  TAGS,
  EXTERNAL_IDS,
  STREAM_DETAILS,
  //! The item's variants, listed in place of the item
  VARIANTS,
  //! Of a value, such as a person or a genre, the total of the listing it leads to
  TOTAL,
};

//! \brief Which related links of an item a listing asks for.
struct Relation
{
  //! The item's extras (the links of owned types), or its related items (the other links)
  bool owned{false};
  //! The related type of the links, such as "trailer"; empty for any
  std::string type{};

  bool operator==(const Relation&) const = default;
};

//! \brief What a listing asks a backend for.
struct ListRequest
{
  //! What is listed: movies, genres, people as directors, ...
  Kind kind{};
  //! The media type the listed items are, or for collections are of: MOVIE for movie genres
  MEDIA::MediaType of{MEDIA::TYPE::NONE};
  //! The node whose children are listed, such as a TV show's seasons; nullopt for the top level
  std::optional<Node> parent{};
  //! The parent's related links listed instead of its children, such as a movie's extras
  std::optional<Relation> relation{};
  //! Whether the nodes of the kind anywhere within the parent are listed, such as a TV show's
  //! episodes, rather than its immediate children only
  bool recursive{false};
  //! Narrows the listed items; null for all of them. Owned by the caller.
  const MEDIA::CLibraryQuery* query{nullptr};
  //! The order and the page (limitStart, limitEnd) of the listing
  SortDescription sorting{};
  //! Only the items with these ids, such as items that changed; empty for any
  std::vector<std::string> ids{};
  //! What the items carry beyond what every listing gives; empty for that only
  std::set<Detail> details{};
  //! Kodi has the items already and needs only the details asked for; a backend may answer each
  //! item with just its reference and them, or ignore this and answer complete items
  bool detailsOnly{false};
};

} // namespace KODI::LIBRARIES

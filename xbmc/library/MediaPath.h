/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "library/LibraryNode.h"
#include "library/LibrarySortOptions.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace KODI::LIBRARIES
{

/*!
 * \brief A media:// path: the libraries of the library backends.
 *
 * - media://                                    the sections and the ways to browse ("backends")
 * - media://<section>/<node>/[<value>/]         combined: the section from every instance; values
 *                                               (a genre, a year, a person) are keyed by name
 * - media://backends/                           every backend instance
 * - media://backends/<provider>/<instance>/     the ways to browse an instance
 * - media://backends/<provider>/<instance>/content/<section>/variant/[<label type>/[<label>/]]
 *                                               the types of labels of a section's variants, the
 *                                               labels of a type, and the variants with a label
 * - media://backends/<provider>/<instance>/content/<section>/category/[<type>/[<value>/]]
 *                                               the category types of a section, the values of a
 *                                               type, and the items with a value
 * - media://backends/<provider>/<instance>/content/<section>/person/[<person>/[role/<role>/]]
 *                                               the people of a section in any role, a person's
 *                                               items, and those it has a role on
 * - media://backends/<provider>/<instance>/content/<section>/role/[<role>/]
 *                                               the roles people have, the people of a role
 * - media://backends/<provider>/<instance>/content/<section>/<node>/[<value>/]
 *                                               browse paths: nodes without an identity of their
 *                                               own, such as a section's movies or years, and
 *                                               the items of a year, tag or person
 * - media://backends/<provider>/<instance>/items/<type>/<id>[/]
 *                                               identity paths: a node of the instance that has an
 *                                               id, such as a TV show, a season or a movie; the
 *                                               same wherever it is listed. Folders end with "/".
 * - media://backends/<provider>/<instance>/items/<type>/<id>/within/<type>/
 *                                               the nodes of a type anywhere within a node, such
 *                                               as every episode of a TV show
 * - media://backends/<provider>/<instance>/items/<type>/<id>/variant/
 *                                               the variants of an item, such as the editions of
 *                                               a movie
 * - media://backends/<provider>/<instance>/items/<type>/<id>/extra/[<related type>/]
 *                                               the extras of an item, of any owned related type or
 *                                               of one, such as its trailers
 * - media://backends/<provider>/<instance>/items/<type>/<id>/related/[<related type>/]
 *                                               the related items of an item, of any related type
 *                                               that isn't owned or of one, such as its sequels
 * - media://backends/<provider>/<instance>/items/<type>/<id>/artchoices/<art type>/[<folder>/]
 *                                               what the instance offers to choose from for an
 *                                               art type of a node, and its folders of more
 *                                               choices; browsed only to choose art
 * - media://backends/<provider>/<instance>/art/<relative path>
 *                                               an image the instance gives relative to its
 *                                               server; read through its access description
 * - media://backends/<provider>/<instance>/views/...  reserved for the backend's own structure
 *
 * Sections are "movies", "tvshows", "musicvideos" and "music"; nodes are named after the kind
 * they list, "movie", "year", "person", ... as the section has them. A query is the "filter"
 * option.
 */
/*!
 * \brief The properties of a listing of library backends, which skins read as Container labels:
 * the abstraction's terms for what the listing is.
 */
namespace LISTING_PROPERTY
{
//! The content type of the section the listing belongs to, such as "movies"
inline constexpr char CONTENT_TYPE[] = "library.contenttype";
//! The kind listed (CMediaPath::NameOfKind()), and the name below its facet
inline constexpr char KIND[] = "library.kind";
inline constexpr char KIND_SUBTYPE[] = "library.kindsubtype";
//! The node the listing is about: its type or facet, its title, its identity path
inline constexpr char NODE_TYPE[] = "library.nodetype";
inline constexpr char NODE_TITLE[] = "library.nodetitle";
inline constexpr char NODE_PATH[] = "library.nodepath";
//! The backend of the listing; empty for a combined listing
inline constexpr char BACKEND[] = "library.backend";
} // namespace LISTING_PROPERTY

class CMediaPath
{
public:
  enum class Level
  {
    ROOT,
    BACKENDS,
    INSTANCE,
    //! An instance's content: the content types it serves, browsed by Kodi's nodes
    CONTENT,
    //! Reserved
    VIEWS,
    //! A section's nodes
    SECTION,
    //! A section's node, or a value of it
    NODE,
    //! A node with an identity
    ITEM,
    //! What a backend offers to choose from for an art type of a node with an identity
    ART_CHOICES,
  };

  static std::optional<CMediaPath> Parse(std::string_view path);

  /*!
   * \brief A backend instance's listing of a section's node; without a section the instance, and
   * without a backend every instance.
   */
  static CMediaPath OfBackend(std::string_view backend,
                              std::string_view section = {},
                              std::string_view node = {});

  //! \brief The combined listing of a section's node, or without a node the section.
  static CMediaPath Combined(std::string_view section, std::string_view node = {});

  //! \brief The identity path of a node, a folder when \p folder.
  static std::string IdentityPath(const MEDIA::ItemReference& reference, bool folder);

  /*!
   * \brief The identity path of an item's direct holder, such as the season of an episode or the TV
   * show of a season, which the item's own identity path doesn't name.
   * \param holders The item's holders (MEDIA::HoldersOf())
   * \return empty if none of them holds the item directly
   */
  static std::string HolderPathOf(const MEDIA::ItemReference& item,
                                  const std::vector<MEDIA::ItemReference>& holders);

  /*!
   * \brief The path of what the backend of a node offers to choose from for an art type of it, or
   * of a folder of more choices it listed there.
   */
  static std::string ArtChoicesPath(const MEDIA::ItemReference& reference,
                                    std::string_view artType,
                                    std::string_view folder = {});

  /*!
   * \brief The path of an image a backend gives relative to its server. It holds nothing that is
   * valid only for a while, such as a token, so it can be cached and stored.
   */
  static std::string ArtPath(std::string_view backend, std::string_view relativePath);

  /*!
   * \brief The backend and the relative path of an image's ArtPath().
   * \return nullopt for any other path
   */
  static std::optional<std::pair<std::string, std::string>> SplitArtPath(std::string_view path);

  //! \brief The name of a kind: of its media type, or of its facet ("person", "year", "role", "variant").
  static std::string NameOfKind(const Kind& kind);

  //! \brief Whether nodes of a type have an identity path: those that have an id of their own.
  static bool HasIdentityPath(MEDIA::TYPE type);

  //! \brief Whether a node of a type has children, such as a TV show's seasons.
  static bool HasChildren(MEDIA::TYPE type);

  //! \brief The type of the children of a node of a type, such as SEASON for a TV show; NONE for none.
  static MEDIA::TYPE ChildTypeOf(MEDIA::TYPE type);

  //! \brief The path listing the nodes of a type anywhere within a node, such as a TV show's episodes.
  static std::string WithinPath(const MEDIA::ItemReference& node, const MEDIA::MediaType& type);

  //! \brief The path listing the variants of an item, such as the editions of a movie.
  static std::string VariantsPath(const MEDIA::ItemReference& item);

  //! \brief The path listing the extras or the related items of an item.
  static std::string RelatedPath(const MEDIA::ItemReference& item, const Relation& relation);

  /*!
   * \brief The path listing the relations of an item: its holders and its related items, each
   * marked with its relation (LIBRARY_RELATION).
   * \param filter the relations to list, holder types and related types such as "set" or
   * "sequel"; every relation if empty
   */
  static std::string RelationsPath(const MEDIA::ItemReference& item,
                                   const std::vector<std::string>& filter = {});

  std::string ToString() const;

  /*!
   * \brief Where going up from this path leads, without its filter: as the path is built, past
   * segments that aren't listings, and from an identity path to the node of its type, else its
   * section. nullopt for the root. The listing of an item's children knows its holder
   * (ITEM::PROPERTY::PARENT_PATH).
   */
  std::optional<CMediaPath> Parent() const;

  /*!
   * \brief The path of a value of this node, such as a genre of the genres, with the external ids of
   * a combined category value. It keeps the node's
   * filter: the items of the value are narrowed as the node's values are.
   */
  std::string ValuePath(std::string_view value, const MEDIA::ExternalIds& externalIds = {}) const;

  //! \brief This path of another backend, such as the listing of one backend's person.
  CMediaPath WithBackend(std::string_view backend) const;

  //! \brief A role as Kodi names it: a lowercase identifier, such as "composer" for "Composer".
  static std::string RoleOf(std::string_view name);

  Level GetLevel() const { return m_level; }
  //! "<provider>/<instance>"
  //! \brief Empty for a combined path, and for the root and the list of instances
  const std::string& GetBackend() const { return m_backend; }
  //! \brief Whether the path lists a section from every instance
  bool IsCombined() const
  {
    return m_backend.empty() && (m_level == Level::SECTION || m_level == Level::NODE);
  }
  const std::string& GetSection() const { return m_section; }
  const std::string& GetNode() const { return m_node; }
  //! The value of a node, or the id of an item
  const std::string& GetId() const { return m_id; }
  //! The name below a node's facet: the role of people or narrowing a person's items, the type of
  //! variant label or category its values are of
  const std::string& GetSubtype() const { return m_subtype; }
  //! The type name of an item, also one Kodi doesn't know
  const std::string& GetType() const { return m_type; }
  //! The art type of art choices
  const std::string& GetArtType() const { return m_artType; }
  //! The folder of art choices; empty for the art type's choices
  const std::string& GetArtFolder() const { return m_artFolder; }
  //! The type of the nodes listed anywhere within an item; empty for its children
  const std::string& GetWithin() const { return m_within; }
  //! Whether the path lists the variants of an item
  bool IsVariants() const { return m_variants; }
  //! The related links of an item the path lists; nullopt for none
  const std::optional<Relation>& GetRelation() const { return m_relation; }
  //! Whether the path lists the relations of an item
  bool IsRelations() const { return m_relations; }
  //! The relations the path lists; empty for every relation
  const std::vector<std::string>& GetRelationFilter() const { return m_relationFilter; }
  //! Whether the path is an item's identity path, not a listing below the item
  bool IsIdentityPath() const
  {
    return m_level == Level::ITEM && m_within.empty() && !m_relation && !m_variants && !m_relations;
  }
  const std::string& GetFilter() const { return m_filter; }
  //! Of a combined category value, its external ids
  const MEDIA::ExternalIds& GetExternalIds() const { return m_externalIds; }
  void SetFilter(std::string filter) { m_filter = std::move(filter); }

  /*!
   * \brief The listing this path asks for, without the query. Nullopt for a level above a node and
   * for an item that has no children.
   */
  std::optional<ListRequest> ToRequest() const;

  /*!
   * \brief What the listing of this path lists, to sort and label it as the local library's
   * listings of the same kind. Nullopt where ToRequest() is.
   */
  std::optional<ListingContext> ToListingContext() const;

  //! \brief The sections there are, in the order they are shown.
  static const std::vector<std::string_view>& Sections();

  /*!
   * \brief The group of a section's content type: video for movies, TV shows and music videos,
   * audio for music. Nullopt for no section.
   */
  static std::optional<MediaGroup> GroupOf(std::string_view section);

  /*!
   * \brief The entries a section's listing has, of a backend or, without one, combined: its nodes in
   * the order they are shown, with each category type it browses as an entry of its own.
   */
  static std::vector<CMediaPath> EntriesOf(std::string_view backend, std::string_view section);

  /*!
   * \brief The names below a facet a section declares: the types of labels its variants have
   * ("edition", "release") or the category types it browses ("genre", "studio"), in the order they
   * are shown; none for no section or another facet.
   */
  static std::vector<std::string_view> SubtypesOf(std::string_view section, Facet facet);

  /*!
   * \brief The label naming a type of variant label or a category type, such as "Editions" or
   * "Genres"; 0 for one Kodi doesn't know.
   */
  static int LabelOfSubtype(Facet facet, std::string_view type);

  //! \brief Whether a section's items carry a category type, browsed or not.
  static bool Carries(std::string_view section, std::string_view categoryType);

  //! \brief The field of a library query a value of a category type is given in; empty if none.
  static std::string_view QueryFieldOfCategory(std::string_view type);

  //! \brief The facet of the path's node; NONE for no node or a node of a media type.
  Facet GetFacet() const;

  /*!
   * \brief Whether the path lists the types of variant labels or the category types of its section,
   * which Kodi knows from the declaration.
   */
  bool ListsSubtypes() const;

  //! \brief The path of a type below this node of variant labels or categories.
  CMediaPath SubtypePath(std::string_view type) const;

  //! \brief The section items of a type are browsed in, such as "tvshows" for episodes; empty if none.
  static std::string_view SectionOf(MEDIA::TYPE type);

  /*!
   * \brief The path listing a kind in a section, of a backend or, without one, combined, such as
   * the genres of movies or the editions of their variants; nullopt if the section has no node of it.
   */
  static std::optional<CMediaPath> OfKind(std::string_view backend,
                                          std::string_view section,
                                          const Kind& kind);

  bool operator==(const CMediaPath&) const = default;

private:
  bool ParseSection(const std::vector<std::string>& segments, size_t first);
  //! The segments of a node of a section, with what is below it
  std::string NodeSegments() const;
  //! The URL options: the filter, the external ids of a combined value
  std::string Options() const;

  Level m_level{Level::ROOT};
  std::string m_backend;
  std::string m_section;
  std::string m_node;
  std::string m_type;
  std::string m_id;
  std::string m_artType;
  std::string m_artFolder;
  std::string m_filter;
  //! Of a combined category value, its external ids
  MEDIA::ExternalIds m_externalIds;
  std::string m_within;
  bool m_variants{false};
  std::optional<Relation> m_relation;
  bool m_relations{false};
  std::vector<std::string> m_relationFilter;
  std::string m_subtype;
};

} // namespace KODI::LIBRARIES

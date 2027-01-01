/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "MediaPath.h"

#include "URL.h"
#include "library/LibraryRelated.h"
#include "utils/StringUtils.h"
#include "utils/UrlOptions.h"
#include "utils/Variant.h"

#include <algorithm>
#include <array>

namespace KODI::LIBRARIES
{
namespace
{
constexpr std::string_view SCHEME{"media://"};
constexpr std::string_view BACKENDS{"backends"};
constexpr std::string_view CONTENT{"content"};
constexpr std::string_view ITEMS{"items"};
constexpr std::string_view ART_CHOICES{"artchoices"};
constexpr std::string_view WITHIN{"within"};
//! The nodes of variant labels, people and roles, and an item's variants; named after their kind
constexpr std::string_view VARIANT{"variant"};
constexpr std::string_view PERSON_NODE{"person"};
constexpr std::string_view ROLE_NODE{"role"};
constexpr std::string_view CATEGORY_NODE{"category"};
constexpr std::string_view TAG_NODE{"tag"};
//! Below an item, its extras and its related items
constexpr std::string_view EXTRA_SEGMENT{"extra"};
constexpr std::string_view RELATED_SEGMENT{"related"};
//! Below an item, its relations, and the option naming those listed
constexpr std::string_view RELATIONS_SEGMENT{"relations"};
constexpr std::string_view RELATION_OPTION{"relation"};
//! Below a person, the role narrowing its items
constexpr std::string_view ROLE_SEGMENT{"role"};

//! Kodi's types of variant labels and their labels; a content type's declaration names its own
struct VariantLabelInfo
{
  std::string_view type;
  int label;
};
constexpr std::array<VariantLabelInfo, 2> VARIANT_LABEL_TYPES{{
    {VARIANT_LABEL::EDITION, 40872}, // Editions
    {VARIANT_LABEL::RELEASE, 40873}, // Releases
}};

//! Kodi's category types: their labels, and the field of a library query giving a value of them
struct CategoryTypeInfo
{
  std::string_view type;
  int label;
  std::string_view field;
};
constexpr std::array<CategoryTypeInfo, 7> CATEGORY_TYPES{{
    {CATEGORY::GENRE, 135, "genre"}, // Genres
    {CATEGORY::STUDIO, 20388, "studio"}, // Studios
    {CATEGORY::COUNTRY, 20451, "country"}, // Countries
    {CATEGORY::RECORD_LABEL, 21899, "label"}, // Label
    {CATEGORY::MOOD, 175, "moods"}, // Moods
    {CATEGORY::STYLE, 176, "styles"}, // Styles
    {CATEGORY::THEME, 21895, "themes"}, // Themes
}};

//! The option of a combined path naming an external id of its value, "<id type>:<id>", once per id
constexpr std::string_view ID_OPTION{"id"};

//! The external ids a path's options name, each "id=<id type>:<id>"
MEDIA::ExternalIds ExternalIdsOfOptions(std::string_view options)
{
  MEDIA::ExternalIds ids;
  for (const std::string& option : StringUtils::Split(std::string{options}, '&'))
  {
    const size_t equals{option.find('=')};
    if (equals == std::string::npos || option.substr(0, equals) != ID_OPTION)
      continue;
    const std::string value{CURL::Decode(option.substr(equals + 1))};
    if (const size_t colon{value.find(':')}; colon != std::string::npos && colon > 0)
      ids.emplace(value.substr(0, colon), value.substr(colon + 1));
  }
  return ids;
}

constexpr std::string_view VIEWS{"views"};
constexpr std::string_view ART{"art"};

struct NodeInfo
{
  std::string_view name;
  MEDIA::TYPE type;
  Facet facet{Facet::NONE};
};

struct SectionInfo
{
  std::string_view name;
  MediaGroup group;
  MEDIA::TYPE itemType;
  std::vector<NodeInfo> nodes;
  //! The types of labels the variants of its items have, in the order they are shown
  std::vector<std::string_view> variantLabels;
  //! The category types its items carry, in the order they are shown, and whether each is browsed
  std::vector<std::pair<std::string_view, bool>> categories;
};

using enum MEDIA::TYPE;

const std::vector<SectionInfo>& SectionTable()
{
  static const std::vector<SectionInfo> sections{
      {"movies",
       MediaGroup::VIDEO,
       MOVIE,
       {{"movie", MOVIE},
        {CATEGORY_NODE, NONE, Facet::CATEGORY},
        {"year", NONE, Facet::YEAR},
        {PERSON_NODE, PERSON, Facet::PERSON},
        {ROLE_NODE, NONE, Facet::ROLE},
        {"set", VIDEO_COLLECTION},
        {TAG_NODE, NONE, Facet::TAG},
        {VARIANT, NONE, Facet::VARIANT}},
       {VARIANT_LABEL::EDITION, VARIANT_LABEL::RELEASE},
       {{CATEGORY::GENRE, true}, {CATEGORY::STUDIO, true}, {CATEGORY::COUNTRY, true}}},
      {"tvshows",
       MediaGroup::VIDEO,
       TV_SHOW,
       {{"tvshow", TV_SHOW},
        {CATEGORY_NODE, NONE, Facet::CATEGORY},
        {"year", NONE, Facet::YEAR},
        {PERSON_NODE, PERSON, Facet::PERSON},
        {ROLE_NODE, NONE, Facet::ROLE},
        {TAG_NODE, NONE, Facet::TAG},
        {VARIANT, NONE, Facet::VARIANT}},
       {VARIANT_LABEL::EDITION, VARIANT_LABEL::RELEASE},
       {{CATEGORY::GENRE, true}, {CATEGORY::STUDIO, true}}},
      {"musicvideos",
       MediaGroup::VIDEO,
       MUSIC_VIDEO,
       {{"musicvideo", MUSIC_VIDEO},
        {CATEGORY_NODE, NONE, Facet::CATEGORY},
        {"year", NONE, Facet::YEAR},
        {PERSON_NODE, PERSON, Facet::PERSON},
        {ROLE_NODE, NONE, Facet::ROLE},
        {TAG_NODE, NONE, Facet::TAG},
        {VARIANT, NONE, Facet::VARIANT}},
       {VARIANT_LABEL::EDITION, VARIANT_LABEL::RELEASE},
       {{CATEGORY::GENRE, true}, {CATEGORY::STUDIO, true}}},
      {"music",
       MediaGroup::AUDIO,
       ALBUM,
       {{"album", ALBUM},
        {"song", SONG},
        {CATEGORY_NODE, NONE, Facet::CATEGORY},
        {"year", NONE, Facet::YEAR},
        {PERSON_NODE, PERSON, Facet::PERSON},
        {ROLE_NODE, NONE, Facet::ROLE},
        {VARIANT, NONE, Facet::VARIANT}},
       {VARIANT_LABEL::EDITION, VARIANT_LABEL::RELEASE},
       {{CATEGORY::GENRE, true},
        {CATEGORY::RECORD_LABEL, false},
        {CATEGORY::MOOD, false},
        {CATEGORY::STYLE, false},
        {CATEGORY::THEME, false}}},
  };
  return sections;
}

const SectionInfo* FindSection(std::string_view name)
{
  const auto& sections{SectionTable()};
  const auto it{std::ranges::find(sections, name, &SectionInfo::name)};
  return it != sections.end() ? &*it : nullptr;
}

const NodeInfo* FindNode(const SectionInfo& section, std::string_view name)
{
  const auto it{std::ranges::find(section.nodes, name, &NodeInfo::name)};
  return it != section.nodes.end() ? &*it : nullptr;
}

/*!
 * The names below a facet a section declares: the types of its variants' labels, the category
 * types it browses; none for another facet.
 */
std::vector<std::string_view> DeclaredSubtypes(const SectionInfo& section, Facet facet)
{
  if (facet == Facet::VARIANT)
    return section.variantLabels;
  std::vector<std::string_view> subtypes;
  if (facet == Facet::CATEGORY)
  {
    for (const auto& [type, browsed] : section.categories)
    {
      if (browsed)
        subtypes.push_back(type);
    }
  }
  return subtypes;
}

bool Declares(const SectionInfo& section, Facet facet, std::string_view subtype)
{
  const std::vector<std::string_view> subtypes{DeclaredSubtypes(section, facet)};
  return std::ranges::find(subtypes, subtype) != subtypes.end();
}

Kind KindOf(const NodeInfo& node)
{
  if (node.facet != Facet::NONE)
    return Kind{node.facet};
  return Kind{node.type};
}

//! The kind a listing context names: the media type, the role of a person, or the facet
std::string NameOf(const Kind& kind)
{
  switch (kind.facet)
  {
    case Facet::PERSON:
      return kind.subtype.empty() ? std::string{LISTING_KIND::PERSON} : kind.subtype;
    case Facet::YEAR:
      return std::string{LISTING_KIND::YEAR};
    case Facet::ROLE:
      return std::string{LISTING_KIND::ROLE};
    case Facet::VARIANT:
      return std::string{LISTING_KIND::VARIANT};
    case Facet::CATEGORY:
      return kind.subtype;
    case Facet::TAG:
      return MEDIA::NameOf(MEDIA::TYPE::TAG);
    case Facet::NONE:
      break;
  }
  return MEDIA::NameOf(kind.type);
}

std::vector<std::string> SplitSegments(std::string_view path)
{
  std::vector<std::string> segments;
  for (const std::string& segment : StringUtils::Split(std::string{path}, '/'))
  {
    if (!segment.empty())
      segments.push_back(CURL::Decode(segment));
  }
  return segments;
}

std::string Encoded(std::string_view segment)
{
  return CURL::Encode(std::string{segment});
}
} // namespace

std::optional<CMediaPath> CMediaPath::Parse(std::string_view path)
{
  if (!StringUtils::StartsWithNoCase(path, SCHEME))
    return std::nullopt;
  path.remove_prefix(SCHEME.size());

  CMediaPath result;
  if (const size_t options{path.find('?')}; options != std::string_view::npos)
  {
    const CUrlOptions urlOptions{std::string{path.substr(options)}};
    CVariant filter;
    if (urlOptions.GetOption("filter", filter))
      result.m_filter = filter.asString();
    CVariant relations;
    if (urlOptions.GetOption(std::string{RELATION_OPTION}, relations))
      result.m_relationFilter = StringUtils::Split(relations.asString(), ",");
    result.m_externalIds = ExternalIdsOfOptions(path.substr(options + 1));
    path = path.substr(0, options);
  }

  const std::vector<std::string> segments{SplitSegments(path)};
  if (segments.empty())
    return result;
  if (segments[0] != BACKENDS)
    return result.ParseSection(segments, 0) ? std::optional{result} : std::nullopt;

  result.m_level = Level::BACKENDS;
  if (segments.size() == 1)
    return result;
  if (segments.size() < 3)
    return std::nullopt;
  result.m_backend = segments[1] + "/" + segments[2];
  result.m_level = Level::INSTANCE;
  if (segments.size() == 3)
    return result;

  if (segments[3] == VIEWS)
  {
    result.m_level = Level::VIEWS;
    return result;
  }

  if (segments[3] == ITEMS)
  {
    if (segments.size() < 6)
      return std::nullopt;
    // Kodi's types and those a backend defines; another name could later become one of Kodi's
    if (MEDIA::MediaType::Of(segments[4]) == MEDIA::TYPE::NONE)
      return std::nullopt;
    result.m_level = Level::ITEM;
    result.m_type = segments[4];
    result.m_id = segments[5];
    if (segments.size() == 6)
      return result;
    if (segments.size() == 8 && segments[6] == WITHIN &&
        MEDIA::MediaType::Of(segments[7]) != MEDIA::TYPE::NONE)
    {
      result.m_within = segments[7];
      return result;
    }
    if (segments.size() <= 8 && (segments[6] == EXTRA_SEGMENT || segments[6] == RELATED_SEGMENT))
    {
      const bool owned{segments[6] == EXTRA_SEGMENT};
      result.m_relation = Relation{owned};
      if (segments.size() == 7)
        return result;
      // Only the declared types of the relation
      const RelatedTypeInfo* type{FindRelatedType(segments[7])};
      if (!type || type->owned != owned)
        return std::nullopt;
      result.m_relation->type = segments[7];
      return result;
    }
    if (segments.size() == 7 && segments[6] == VARIANT)
    {
      result.m_variants = true;
      return result;
    }
    if (segments.size() == 7 && segments[6] == RELATIONS_SEGMENT)
    {
      result.m_relations = true;
      return result;
    }
    if (segments.size() > 9 || segments.size() < 8 || segments[6] != ART_CHOICES)
      return std::nullopt;
    result.m_level = Level::ART_CHOICES;
    result.m_artType = segments[7];
    if (segments.size() == 9)
      result.m_artFolder = segments[8];
    return result;
  }

  if (segments[3] != CONTENT)
    return std::nullopt;
  result.m_level = Level::CONTENT;
  if (segments.size() == 4)
    return result;
  return result.ParseSection(segments, 4) ? std::optional{result} : std::nullopt;
}

bool CMediaPath::ParseSection(const std::vector<std::string>& segments, size_t first)
{
  const SectionInfo* section{FindSection(segments[first])};
  if (!section)
    return false;
  m_section = section->name;
  m_level = Level::SECTION;
  if (segments.size() == first + 1)
    return true;

  const NodeInfo* node{FindNode(*section, segments[first + 1])};
  if (!node)
    return false;
  m_node = node->name;
  m_level = Level::NODE;
  if (segments.size() == first + 2)
    return true;

  // Below the node of variant labels or categories their types, as the section declares them, and
  // their values
  if (node->facet == Facet::VARIANT || node->facet == Facet::CATEGORY)
  {
    if (segments.size() > first + 4 || !Declares(*section, node->facet, segments[first + 2]))
      return false;
    m_subtype = segments[first + 2];
    if (segments.size() == first + 4)
      m_id = segments[first + 3];
    return true;
  }

  // Below the node of roles a role, open; its people lead to the person node
  if (node->facet == Facet::ROLE)
  {
    if (segments.size() != first + 3)
      return false;
    m_subtype = RoleOf(segments[first + 2]);
    return true;
  }

  // Nodes with an identity are reached by their identity path, not below their listing; the values
  // of a facet (a genre, a year, a person) narrow the section's items below it. Combined, a person
  // is reached below their backend: a name doesn't tell one person from another.
  if ((node->facet == Facet::NONE && HasIdentityPath(node->type)) ||
      (m_backend.empty() && node->facet == Facet::PERSON))
    return false;
  m_id = segments[first + 2];
  if (segments.size() == first + 3)
    return true;
  // Below a person the role narrowing its items
  if (node->facet != Facet::PERSON || segments.size() != first + 5 ||
      segments[first + 3] != ROLE_SEGMENT)
    return false;
  m_subtype = RoleOf(segments[first + 4]);
  return true;
}

CMediaPath CMediaPath::OfBackend(std::string_view backend,
                                 std::string_view section,
                                 std::string_view node)
{
  CMediaPath path;
  path.m_backend = backend;
  path.m_section = section;
  path.m_node = node;
  if (backend.empty())
    path.m_level = Level::BACKENDS;
  else if (section.empty())
    path.m_level = Level::INSTANCE;
  else
    path.m_level = node.empty() ? Level::SECTION : Level::NODE;
  return path;
}

CMediaPath CMediaPath::Combined(std::string_view section, std::string_view node)
{
  CMediaPath path;
  path.m_section = section;
  path.m_node = node;
  path.m_level = node.empty() ? Level::SECTION : Level::NODE;
  return path;
}

std::string CMediaPath::IdentityPath(const MEDIA::ItemReference& reference, bool folder)
{
  CMediaPath path{OfBackend(reference.backend)};
  path.m_level = Level::ITEM;
  path.m_type = MEDIA::NameOf(reference.type);
  path.m_id = reference.id;
  std::string result{path.ToString()};
  if (!folder)
    result.pop_back();
  return result;
}

std::string CMediaPath::WithinPath(const MEDIA::ItemReference& node, const MEDIA::MediaType& type)
{
  CMediaPath path{OfBackend(node.backend)};
  path.m_level = Level::ITEM;
  path.m_type = MEDIA::NameOf(node.type);
  path.m_id = node.id;
  path.m_within = type.Name();
  return path.ToString();
}

std::string CMediaPath::VariantsPath(const MEDIA::ItemReference& item)
{
  CMediaPath path{OfBackend(item.backend)};
  path.m_level = Level::ITEM;
  path.m_type = MEDIA::NameOf(item.type);
  path.m_id = item.id;
  path.m_variants = true;
  return path.ToString();
}

std::string CMediaPath::RelatedPath(const MEDIA::ItemReference& item, const Relation& relation)
{
  CMediaPath path{OfBackend(item.backend)};
  path.m_level = Level::ITEM;
  path.m_type = MEDIA::NameOf(item.type);
  path.m_id = item.id;
  path.m_relation = relation;
  return path.ToString();
}

std::string CMediaPath::RelationsPath(const MEDIA::ItemReference& item,
                                      const std::vector<std::string>& filter /* = {} */)
{
  CMediaPath path{OfBackend(item.backend)};
  path.m_level = Level::ITEM;
  path.m_type = MEDIA::NameOf(item.type);
  path.m_id = item.id;
  path.m_relations = true;
  path.m_relationFilter = filter;
  return path.ToString();
}

std::string CMediaPath::ArtChoicesPath(const MEDIA::ItemReference& reference,
                                       std::string_view artType,
                                       std::string_view folder)
{
  CMediaPath path{OfBackend(reference.backend)};
  path.m_level = Level::ART_CHOICES;
  path.m_type = MEDIA::NameOf(reference.type);
  path.m_id = reference.id;
  path.m_artType = artType;
  path.m_artFolder = folder;
  return path.ToString();
}

std::string CMediaPath::ArtPath(std::string_view backend, std::string_view relativePath)
{
  // As given: the backend's own path, including its query, which only the backend's server reads
  return OfBackend(backend).ToString() + std::string{ART} + "/" + std::string{relativePath};
}

std::optional<std::pair<std::string, std::string>> CMediaPath::SplitArtPath(std::string_view path)
{
  const std::string prefix{std::string{SCHEME} + std::string{BACKENDS} + "/"};
  if (!StringUtils::StartsWithNoCase(path, prefix))
    return std::nullopt;
  path.remove_prefix(prefix.size());

  std::vector<std::string> segments;
  for (int i = 0; i < 3; ++i)
  {
    const size_t slash{path.find('/')};
    if (slash == std::string_view::npos || slash == 0)
      return std::nullopt;
    segments.push_back(CURL::Decode(std::string{path.substr(0, slash)}));
    path.remove_prefix(slash + 1);
  }
  if (segments[2] != ART || path.empty())
    return std::nullopt;
  return std::pair{segments[0] + "/" + segments[1], std::string{path}};
}

std::string CMediaPath::NameOfKind(const Kind& kind)
{
  switch (kind.facet)
  {
    case Facet::PERSON:
      return "person";
    case Facet::YEAR:
      return std::string{LISTING_KIND::YEAR};
    case Facet::ROLE:
      return std::string{LISTING_KIND::ROLE};
    case Facet::VARIANT:
      return std::string{LISTING_KIND::VARIANT};
    case Facet::CATEGORY:
      return std::string{CATEGORY_NODE};
    case Facet::TAG:
      return std::string{TAG_NODE};
    case Facet::NONE:
      break;
  }
  return MEDIA::NameOf(kind.type);
}

bool CMediaPath::HasIdentityPath(MEDIA::TYPE type)
{
  switch (type)
  {
    case MOVIE:
    case EPISODE:
    case MUSIC_VIDEO:
    case SONG:
    case TV_SHOW:
    case SEASON:
    case ARTIST:
    case ALBUM:
    case VIDEO_COLLECTION:
    case PERSON:
    case EXTRA:
    case EXTRA_FOLDER:
    case CUSTOM:
      return true;
    default:
      return false;
  }
}

MEDIA::TYPE CMediaPath::ChildTypeOf(MEDIA::TYPE type)
{
  switch (type)
  {
    case TV_SHOW:
      return SEASON;
    case SEASON:
      return EPISODE;
    case ARTIST:
      return ALBUM;
    case ALBUM:
      return SONG;
    case VIDEO_COLLECTION:
      return MOVIE;
    // Extras folders hold extras folders too, which the listing of extras takes
    case EXTRA_FOLDER:
      return EXTRA;
    default:
      return NONE;
  }
}

bool CMediaPath::HasChildren(MEDIA::TYPE type)
{
  return ChildTypeOf(type) != NONE;
}

std::string CMediaPath::ToString() const
{
  std::string path{SCHEME};
  if (m_level == Level::ROOT)
    return path;

  if (IsCombined())
  {
    path += Encoded(m_section) + "/";
    if (m_level == Level::NODE)
    {
      path += NodeSegments();
    }
    return path + Options();
  }

  path += std::string{BACKENDS} + "/";
  if (m_level != Level::BACKENDS)
  {
    const size_t slash{m_backend.find('/')};
    path += Encoded(m_backend.substr(0, slash)) + "/";
    path += Encoded(slash == std::string::npos ? "" : m_backend.substr(slash + 1)) + "/";
  }

  switch (m_level)
  {
    case Level::VIEWS:
      path += std::string{VIEWS} + "/";
      break;
    case Level::ITEM:
    case Level::ART_CHOICES:
      path += std::string{ITEMS} + "/" + Encoded(m_type) + "/" + Encoded(m_id) + "/";
      if (!m_within.empty())
        path += std::string{WITHIN} + "/" + Encoded(m_within) + "/";
      if (m_relation)
      {
        path += std::string{m_relation->owned ? EXTRA_SEGMENT : RELATED_SEGMENT} + "/";
        if (!m_relation->type.empty())
          path += Encoded(m_relation->type) + "/";
      }
      if (m_variants)
        path += std::string{VARIANT} + "/";
      if (m_relations)
        path += std::string{RELATIONS_SEGMENT} + "/";
      if (m_level == Level::ITEM)
        break;
      path += std::string{ART_CHOICES} + "/" + Encoded(m_artType) + "/";
      if (!m_artFolder.empty())
        path += Encoded(m_artFolder) + "/";
      break;
    case Level::CONTENT:
    case Level::SECTION:
    case Level::NODE:
      path += std::string{CONTENT} + "/";
      if (m_level == Level::CONTENT)
        break;
      path += Encoded(m_section) + "/";
      if (m_level == Level::SECTION)
        break;
      path += NodeSegments();
      break;
    default:
      break;
  }

  return path + Options();
}

std::string CMediaPath::HolderPathOf(const MEDIA::ItemReference& item,
                                     const std::vector<MEDIA::ItemReference>& holders)
{
  for (const MEDIA::ItemReference& holder : holders)
  {
    if (HasIdentityPath(holder.type) && ChildTypeOf(holder.type) == item.type)
      return IdentityPath(holder, true);
  }
  return {};
}

std::optional<CMediaPath> CMediaPath::Parent() const
{
  if (m_level == Level::ROOT)
    return std::nullopt;

  // An identity path isn't below a listing of its own: it leads to the node listing the items of
  // its type, such as a section's TV shows, else to its section
  if (IsIdentityPath())
  {
    const MEDIA::MediaType type{MEDIA::MediaType::Of(m_type)};
    const std::string_view section{SectionOf(type)};
    if (std::optional<CMediaPath> node{OfKind(m_backend, section, Kind{type})})
      return node;
    CMediaPath parent{OfBackend(m_backend, section)};
    if (section.empty())
      parent.m_level = Level::CONTENT;
    return parent;
  }

  // Otherwise up as the path is built, past the segments that aren't listings of their own
  CMediaPath unfiltered{*this};
  unfiltered.m_filter.clear();
  unfiltered.m_externalIds.clear();
  std::string path{unfiltered.ToString()};
  while (path.size() > SCHEME.size())
  {
    path.pop_back();
    path.resize(path.rfind('/') + 1);
    std::optional<CMediaPath> parent{Parse(path)};
    if (!parent)
      continue;
    // An item that doesn't open as a listing, such as a movie above its variants
    if (parent->IsIdentityPath() && !HasChildren(MEDIA::MediaType::Of(parent->m_type)))
      return parent->Parent();
    return parent;
  }
  return std::nullopt;
}

std::string CMediaPath::Options() const
{
  std::vector<std::string> options;
  if (!m_filter.empty())
    options.push_back("filter=" + CURL::Encode(m_filter));
  for (const auto& [type, id] : m_externalIds)
    options.push_back(std::string{ID_OPTION} + "=" + CURL::Encode(type + ":" + id));
  if (!m_relationFilter.empty())
    options.push_back(std::string{RELATION_OPTION} + "=" +
                      CURL::Encode(StringUtils::Join(m_relationFilter, ",")));
  return options.empty() ? std::string{} : "?" + StringUtils::Join(options, "&");
}

std::string CMediaPath::NodeSegments() const
{
  std::string segments{Encoded(m_node) + "/"};
  // A person's role narrows its items, below it; other names below a facet come before its value
  const bool person{m_node == PERSON_NODE};
  if (!m_subtype.empty() && !person)
    segments += Encoded(m_subtype) + "/";
  if (!m_id.empty())
    segments += Encoded(m_id) + "/";
  if (!m_subtype.empty() && person)
    segments += std::string{ROLE_SEGMENT} + "/" + Encoded(m_subtype) + "/";
  return segments;
}

std::string CMediaPath::ValuePath(std::string_view value,
                                  const MEDIA::ExternalIds& externalIds) const
{
  CMediaPath child{*this};
  child.m_externalIds = externalIds;
  const SectionInfo* section{FindSection(m_section)};
  const NodeInfo* node{section ? FindNode(*section, m_node) : nullptr};
  if (node && node->facet == Facet::ROLE)
  {
    // A role leads to its people, a person of a role to its items in the role
    if (m_subtype.empty())
    {
      child.m_subtype = RoleOf(value);
      return child.ToString();
    }
    const auto person{std::ranges::find(section->nodes, Facet::PERSON, &NodeInfo::facet)};
    if (person == section->nodes.end())
      return {};
    child.m_node = person->name;
  }
  child.m_id = value;
  return child.ToString();
}

CMediaPath CMediaPath::WithBackend(std::string_view backend) const
{
  CMediaPath path{*this};
  path.m_backend = backend;
  return path;
}

std::string CMediaPath::RoleOf(std::string_view name)
{
  return StringUtils::ToLower(std::string{name});
}

std::optional<ListRequest> CMediaPath::ToRequest() const
{
  if (m_level == Level::ITEM)
  {
    const MEDIA::MediaType type{MEDIA::MediaType::Of(m_type)};
    // Kodi puts an item's relations together from several listings (CMediaDirectory)
    if (m_relations)
      return std::nullopt;
    if (m_variants)
    {
      // The item, with its variants listed in its place and their streams, which tell them apart,
      // as the local library lists the versions of a movie
      ListRequest request;
      request.kind = Kind{type};
      request.of = type;
      request.ids = {m_id};
      request.details = {Detail::VARIANTS, Detail::STREAM_DETAILS};
      return request;
    }
    if (m_relation)
    {
      // Answers can be of any type: extras and extras folders, or items of any type
      ListRequest request;
      request.kind = m_relation->owned ? Kind{EXTRA} : Kind{};
      request.of = request.kind.type;
      request.parent = Node{{m_backend, type, m_id}, Kind{type}};
      request.relation = m_relation;
      return request;
    }
    if (!m_within.empty())
    {
      const MEDIA::MediaType within{MEDIA::MediaType::Of(m_within)};
      ListRequest request;
      request.kind = Kind{within};
      request.of = within;
      request.parent = Node{{m_backend, type, m_id}, Kind{type}};
      request.recursive = true;
      return request;
    }
    const MEDIA::TYPE child{ChildTypeOf(type)};
    if (child == NONE)
      return std::nullopt;
    ListRequest request;
    request.kind = Kind{child};
    request.of = child;
    request.parent = Node{{m_backend, type, m_id}, Kind{type}};
    return request;
  }

  if (m_level != Level::NODE)
    return std::nullopt;
  const SectionInfo* section{FindSection(m_section)};
  const NodeInfo* node{section ? FindNode(*section, m_node) : nullptr};
  if (!node)
    return std::nullopt;

  ListRequest request;
  Kind nodeKind{KindOf(*node)};
  const MEDIA::TYPE items{section->itemType};
  if (node->facet == Facet::VARIANT || node->facet == Facet::CATEGORY)
  {
    // Kodi lists the types of variant labels and categories itself, from the declaration
    if (m_subtype.empty())
      return std::nullopt;
    nodeKind.subtype = m_subtype;
  }
  else if (node->facet == Facet::ROLE && !m_subtype.empty())
  {
    // The people in a role
    request.kind = Kind{Facet::PERSON, m_subtype};
    request.of = items;
    return request;
  }
  else if (node->facet == Facet::PERSON)
  {
    // A person's items, in a role or in any
    nodeKind.subtype = m_subtype;
  }
  if (m_id.empty())
  {
    request.kind = nodeKind;
    // Sets are listed like genres: the sets of movies
    request.of = MEDIA::IsMedia(node->type) && node->type != VIDEO_COLLECTION ? node->type : items;
    return request;
  }

  request.kind = Kind{items};
  request.of = items;
  request.parent = Node{{m_backend, node->type, m_id}, nodeKind};
  // A combined category value names its external ids, by which the backends that know one of their
  // types find their own value
  if (node->facet == Facet::CATEGORY)
    request.parent->externalIds = m_externalIds;
  // The variants with a label, each in place of its item
  if (node->facet == Facet::VARIANT)
    request.details = {Detail::VARIANTS};
  return request;
}

std::optional<ListingContext> CMediaPath::ToListingContext() const
{
  const std::optional<ListRequest> request{ToRequest()};
  if (!request)
    return std::nullopt;

  ListingContext context;
  const MEDIA::TYPE of{request->of};
  context.section = of == ARTIST || of == ALBUM || of == SONG ? MEDIA::MediaSection::MUSIC
                                                              : MEDIA::MediaSection::VIDEO;
  // Related items can be of any type
  context.kind = request->relation && !request->relation->owned ? std::string{LISTING_KIND::RELATED}
                                                                : NameOf(request->kind);
  if (request->parent)
    context.parent = NameOf(request->parent->kind);
  // The variants of an item are below it, of its type
  else if (IsVariants())
    context.parent = context.kind;
  return context;
}

const std::vector<std::string_view>& CMediaPath::Sections()
{
  static const std::vector<std::string_view> names{[]
                                                   {
                                                     std::vector<std::string_view> result;
                                                     for (const SectionInfo& s : SectionTable())
                                                       result.push_back(s.name);
                                                     return result;
                                                   }()};
  return names;
}

std::optional<MediaGroup> CMediaPath::GroupOf(std::string_view section)
{
  const SectionInfo* info{FindSection(section)};
  return info ? std::optional{info->group} : std::nullopt;
}

int CMediaPath::LabelOfSubtype(Facet facet, std::string_view type)
{
  if (facet == Facet::VARIANT)
  {
    const auto it{std::ranges::find(VARIANT_LABEL_TYPES, type, &VariantLabelInfo::type)};
    return it != VARIANT_LABEL_TYPES.end() ? it->label : 0;
  }
  if (facet == Facet::CATEGORY)
  {
    const auto it{std::ranges::find(CATEGORY_TYPES, type, &CategoryTypeInfo::type)};
    return it != CATEGORY_TYPES.end() ? it->label : 0;
  }
  return 0;
}

Facet CMediaPath::GetFacet() const
{
  const SectionInfo* section{FindSection(m_section)};
  const NodeInfo* node{section ? FindNode(*section, m_node) : nullptr};
  return node ? node->facet : Facet::NONE;
}

bool CMediaPath::ListsSubtypes() const
{
  const Facet facet{GetFacet()};
  return m_level == Level::NODE && m_subtype.empty() &&
         (facet == Facet::VARIANT || facet == Facet::CATEGORY);
}

CMediaPath CMediaPath::SubtypePath(std::string_view type) const
{
  CMediaPath path{*this};
  path.m_subtype = type;
  path.m_id.clear();
  return path;
}

std::vector<std::string_view> CMediaPath::SubtypesOf(std::string_view section, Facet facet)
{
  const SectionInfo* info{FindSection(section)};
  return info ? DeclaredSubtypes(*info, facet) : std::vector<std::string_view>{};
}

bool CMediaPath::Carries(std::string_view section, std::string_view categoryType)
{
  const SectionInfo* info{FindSection(section)};
  return info &&
         std::ranges::find(info->categories, categoryType,
                           &std::pair<std::string_view, bool>::first) != info->categories.end();
}

std::string_view CMediaPath::QueryFieldOfCategory(std::string_view type)
{
  const auto it{std::ranges::find(CATEGORY_TYPES, type, &CategoryTypeInfo::type)};
  return it != CATEGORY_TYPES.end() ? it->field : std::string_view{};
}

std::vector<CMediaPath> CMediaPath::EntriesOf(std::string_view backend, std::string_view section)
{
  std::vector<CMediaPath> entries;
  const SectionInfo* info{FindSection(section)};
  if (!info)
    return entries;
  for (const NodeInfo& node : info->nodes)
  {
    const CMediaPath path{backend.empty() ? Combined(section, node.name)
                                          : OfBackend(backend, section, node.name)};
    // Each category type the section browses is an entry of its own
    if (node.facet == Facet::CATEGORY)
    {
      for (const std::string_view type : DeclaredSubtypes(*info, node.facet))
        entries.push_back(path.SubtypePath(type));
    }
    else
      entries.push_back(path);
  }
  return entries;
}

std::string_view CMediaPath::SectionOf(MEDIA::TYPE type)
{
  switch (type)
  {
    case MOVIE:
    case VIDEO_COLLECTION:
      return "movies";
    case TV_SHOW:
    case SEASON:
    case EPISODE:
      return "tvshows";
    case MUSIC_VIDEO:
      return "musicvideos";
    case ARTIST:
    case ALBUM:
    case SONG:
      return "music";
    default:
      return {};
  }
}

std::optional<CMediaPath> CMediaPath::OfKind(std::string_view backend,
                                             std::string_view section,
                                             const Kind& kind)
{
  const SectionInfo* info{FindSection(section)};
  if (!info)
    return std::nullopt;
  for (const NodeInfo& node : info->nodes)
  {
    // The nodes of variant labels and categories list every type the section declares, the node
    // of roles every role's people, each below it
    const bool variants{(node.facet == Facet::VARIANT || node.facet == Facet::CATEGORY) &&
                        kind.facet == node.facet && Declares(*info, node.facet, kind.subtype)};
    const bool role{node.facet == Facet::ROLE && kind.facet == Facet::PERSON &&
                    !kind.subtype.empty()};
    if (!variants && !role && KindOf(node) != kind)
      continue;
    CMediaPath path{backend.empty() ? Combined(section, node.name)
                                    : OfBackend(backend, section, node.name)};
    if (variants || role)
      path.m_subtype = role ? RoleOf(kind.subtype) : kind.subtype;
    return path;
  }
  return std::nullopt;
}

} // namespace KODI::LIBRARIES

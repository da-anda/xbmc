/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "MediaDirectory.h"

#include "FileItem.h"
#include "FileItemList.h"
#include "ServiceBroker.h"
#include "URL.h"
#include "filesystem/Directory.h"
#include "filesystem/File.h"
#include "library/DatabaseBackend.h"
#include "library/ILibraryBackend.h"
#include "library/LibraryManager.h"
#include "library/LibraryRelated.h"
#include "library/LibraryTotals.h"
#include "library/LibraryVariants.h"
#include "library/MediaPath.h"
#include "library/PlaybackOption.h"
#include "media/LibraryItemReference.h"
#include "media/LibraryItemSource.h"
#include "media/LibraryQuery.h"
#include "media/MediaType.h"
#include "resources/LocalizeStrings.h"
#include "resources/ResourcesComponent.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "utils/ArtTypes.h"
#include "utils/ContentNames.h"
#include "utils/DefaultArt.h"
#include "utils/ItemProperties.h"
#include "utils/URIUtils.h"
#include "utils/Variant.h"
#include "utils/log.h"
#include "video/VideoDatabase.h"
#include "video/VideoInfoTag.h"

#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

using namespace XFILE;
using namespace KODI;
using LIBRARIES::CMediaPath;

namespace
{
std::string Localized(int id)
{
  return CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(id);
}


void AddFolder(CFileItemList& items, const std::string& path, const std::string& label)
{
  auto item{std::make_shared<CFileItem>(path, true)};
  item->SetLabel(label);
  items.Add(item);
}

/*!
 * \brief The content name of a listing of variants or their labels, of items of a type.
 * \todo "variants" for every type once skins know it; until then videos are listed as the local
 * library lists its version types and the versions of a movie.
 */
std::string VariantsContentOf(MEDIA::TYPE type)
{
  return CMediaPath::GroupOf(CMediaPath::SectionOf(type)) == LIBRARIES::MediaGroup::VIDEO
             ? MEDIA::CONTENT::VIDEOVERSIONS
             : "variants";
}

/*!
 * \brief Shows a label of variants of a section's items as the local library shows its version
 * types: for videos, typed as versions (ListItem.DBType), which skins and the thumb loader go by.
 * \todo Typeless once skins know variants, with VariantsContentOf().
 */
void ShowAsVariantLabel(CFileItem& item, const LIBRARIES::Kind& listed, std::string_view section)
{
  if (listed.facet == LIBRARIES::Facet::VARIANT &&
      CMediaPath::GroupOf(section) == LIBRARIES::MediaGroup::VIDEO)
    item.GetVideoInfoTag()->SetMediaType(MEDIA::TYPE::VIDEO_VERSION);
}

//! Shows the variants a label lists without that label, which all of them have
void ShowVariantsOfLabel(CFileItemList& items, const LIBRARIES::ListRequest& request)
{
  if (!request.parent || request.parent->kind.facet != LIBRARIES::Facet::VARIANT)
    return;
  for (const auto& item : items)
  {
    if (LIBRARIES::VariantOf(*item))
      LIBRARIES::ShowLabelsWithout(*item, request.parent->kind.subtype);
  }
}

//! The content name of a listing of a kind, of items of a type
std::string ContentOf(const LIBRARIES::Kind& kind, MEDIA::TYPE of)
{
  switch (kind.facet)
  {
    case LIBRARIES::Facet::PERSON:
      // People in any role as the local library lists its cast
      if (kind.subtype.empty())
        return MEDIA::CONTENT::ACTORS;
      return kind.subtype == LIBRARIES::ROLE::ARTIST ? "artists" : kind.subtype + "s";
    case LIBRARIES::Facet::YEAR:
      return "years";
    case LIBRARIES::Facet::ROLE:
      return "roles";
    case LIBRARIES::Facet::VARIANT:
      return VariantsContentOf(of);
    case LIBRARIES::Facet::CATEGORY:
    {
      // The content names of the local library's values; none for the other category types
      const MEDIA::TYPE type{MEDIA::MediaType::Of(kind.subtype)};
      return type != MEDIA::TYPE::NONE && type != MEDIA::TYPE::CUSTOM ? MEDIA::PluralNameOf(type)
                                                                      : std::string{};
    }
    case LIBRARIES::Facet::TAG:
      return MEDIA::PluralNameOf(MEDIA::TYPE::TAG);
    default:
      return MEDIA::PluralNameOf(kind.type);
  }
}

//! The label of an entry of a section or of a node of declared types, such as "Genres"
std::string LabelOfEntry(const CMediaPath& entry)
{
  if (entry.GetSubtype().empty())
    return CMediaDirectory::LabelOf(entry.GetNode());
  const int label{CMediaPath::LabelOfSubtype(entry.GetFacet(), entry.GetSubtype())};
  return label ? Localized(label) : entry.GetSubtype();
}

/*!
 * \brief Gives a node with an identity its path: an item with variants a hybrid folder (opened, it
 * lists its variants; played, its own source, that of its default variant), any other node,
 * a variant too, its identity path.
 */
void SetIdentityPath(CFileItem& item, const MEDIA::ItemReference& reference)
{
  item.SetDynPath({});
  const bool folder{CMediaPath::HasChildren(reference.type)};
  if (!folder && LIBRARIES::HasVariants(item))
  {
    item.SetFolder(true);
    item.SetProperty(ITEM::PROPERTY::IS_HYBRID_FOLDER, true);
    item = CFileItem{item, CMediaPath::VariantsPath(reference)};
    item.SetDynPath(CMediaPath::IdentityPath(reference, false));
    return;
  }
  item.SetFolder(folder);
  item = CFileItem{item, CMediaPath::IdentityPath(reference, folder)};
}


/*!
 * \brief Gives a listed item its path. Backends set none: a value of the listed facet (a genre, a
 * year, a person in a role) gets the path below the node, any other node with an identity its
 * identity path. The database's items keep their own paths.
 * \return false for an item that can't have a path here, such as one without a reference
 */
bool SetPath(CFileItem& item,
             std::string_view backend,
             const CMediaPath& path,
             const LIBRARIES::Kind& listed)
{
  if (MEDIA::IsLocalLibrary(backend))
    return true;

  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  if (!reference || reference->backend != backend)
    return false;

  if (listed.facet == LIBRARIES::Facet::NONE && CMediaPath::HasIdentityPath(reference->type))
  {
    SetIdentityPath(item, *reference);
    return true;
  }

  item.SetDynPath({});
  if (path.GetLevel() != CMediaPath::Level::NODE || !path.GetId().empty())
    return false;
  item.SetFolder(true);
  item = CFileItem{item, path.ValuePath(reference->id)};
  ShowAsVariantLabel(item, listed, path.GetSection());
  return true;
}

//! The details the caller of a listing asks for, such as JSON-RPC for the properties it wants
std::set<LIBRARIES::Detail> DetailsWantedBy(const CFileItemList& items)
{
  static constexpr std::array<std::pair<int, LIBRARIES::Detail>, 5> details{{
      {VideoDbDetailsCast, LIBRARIES::Detail::PEOPLE},
      {VideoDbDetailsRating, LIBRARIES::Detail::RATINGS},
      {VideoDbDetailsTag, LIBRARIES::Detail::TAGS},
      {VideoDbDetailsUniqueID, LIBRARIES::Detail::EXTERNAL_IDS},
      {VideoDbDetailsStream, LIBRARIES::Detail::STREAM_DETAILS},
  }};
  const int flags{
      items.GetProperty(ITEM::PROPERTY::SET_VIDEODB_DETAILS).asInteger32(VideoDbDetailsNone)};
  std::set<LIBRARIES::Detail> wanted;
  for (const auto& [flag, detail] : details)
  {
    if (flags & flag)
      wanted.insert(detail);
  }
  return wanted;
}

//! Whether nodes of a type are held by nodes of another, directly or further up, such as a season
//! by a TV show
bool IsHeldBy(MEDIA::TYPE type, MEDIA::TYPE holder)
{
  // Each type once: a type can hold its own, as extras folders do
  std::vector<MEDIA::TYPE> holders{MEDIA::ParentsOf(type)};
  for (size_t i = 0; i < holders.size(); ++i)
  {
    if (holders[i] == holder)
      return true;
    for (const MEDIA::TYPE parent : MEDIA::ParentsOf(holders[i]))
    {
      if (std::ranges::find(holders, parent) == holders.end())
        holders.push_back(parent);
    }
  }
  return false;
}

/*!
 * \brief Gives a listing about a node with an identity the node's reference, and the node's name,
 * art and show, asked from its backend for that node alone and with no details. The art is set as
 * it is and prefixed with the node's type, such as "tvshow.poster" for the seasons of a TV show.
 * Returns the node as its backend gave it; nullptr if it gave none.
 */
std::shared_ptr<CFileItem> ShowNodeOf(const MEDIA::ItemReference& node, CFileItemList& items)
{
  MEDIA::SetReference(items, node);
  std::shared_ptr<CFileItem> item{CServiceBroker::GetLibraryManager().GetItem(node)};
  if (!item)
    return nullptr;

  if (!item->GetLabel().empty())
    items.SetLabel(item->GetLabel());
  items.AppendArt(item->GetArt());
  items.AppendArt(item->GetArt(), MEDIA::NameOf(node.type));
  // Video items have no thumb of their own
  if (items.HasArt(ART::TYPE::POSTER))
    items.SetArtFallback(ART::TYPE::THUMB, ART::TYPE::POSTER);
  else if (items.HasArt(ART::TYPE::BANNER))
    items.SetArtFallback(ART::TYPE::THUMB, ART::TYPE::BANNER);

  // Skins read the show of a listing about a TV show, or a node it holds, as Container.ShowTitle
  // and Container.ShowPlot
  const bool show{node.type == MEDIA::TYPE::TV_SHOW};
  if (!show && !IsHeldBy(node.type, MEDIA::TYPE::TV_SHOW))
    return item;
  const CVideoInfoTag& tag{*item->GetVideoInfoTag()};
  const std::string& showTitle{show ? tag.m_strTitle : tag.m_strShowTitle};
  if (!showTitle.empty())
    items.SetProperty("showtitle", showTitle);
  if (show)
    items.SetProperty("showplot", tag.m_strPlot);
  return item;
}

/*!
 * \brief Tells where going up from the listing of an item's children leads: to the item's holder,
 * such as the TV show of a season, which its identity path doesn't name.
 */
void SetParentOf(const CMediaPath& path, const CFileItem& node, CFileItemList& items)
{
  if (!path.IsIdentityPath())
    return;
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(node)};
  if (!reference)
    return;
  if (const std::string holder{CMediaPath::HolderPathOf(*reference, MEDIA::HoldersOf(node))};
      !holder.empty())
    items.SetProperty(ITEM::PROPERTY::PARENT_PATH, holder);
}

/*!
 * \brief Tells skins what a listing is, in the abstraction's terms (CMediaPath::LISTING_PROPERTY):
 * the content type it belongs to, the kind it lists, the node it is about and its backend. Named
 * after its node already (NameAfterNode()).
 */
void DescribeListing(const CMediaPath& path, CFileItemList& items)
{
  namespace PROPERTY = LIBRARIES::LISTING_PROPERTY;
  const MEDIA::MediaType itemType{MEDIA::MediaType::Of(path.GetType())};
  items.SetProperty(
      PROPERTY::CONTENT_TYPE,
      std::string{path.GetSection().empty() ? CMediaPath::SectionOf(itemType) : path.GetSection()});
  items.SetProperty(PROPERTY::BACKEND, path.GetBackend());

  const std::optional<LIBRARIES::ListRequest> request{path.ToRequest()};
  if (path.ListsSubtypes())
    items.SetProperty(PROPERTY::KIND, CMediaPath::NameOfKind(LIBRARIES::Kind{path.GetFacet()}));
  else if (request)
  {
    items.SetProperty(PROPERTY::KIND, CMediaPath::NameOfKind(request->kind));
    items.SetProperty(PROPERTY::KIND_SUBTYPE, request->kind.subtype);
  }

  // The node: an item whose children or variants are listed, or the value narrowing the listing
  std::optional<LIBRARIES::Node> node;
  if (path.GetLevel() == CMediaPath::Level::ITEM)
    node = LIBRARIES::Node{{path.GetBackend(), itemType, path.GetId()}, LIBRARIES::Kind{itemType}};
  else if (request && request->parent)
    node = request->parent;
  if (!node)
    return;
  const MEDIA::ItemReference& reference{node->reference};
  const bool identity{node->kind.facet == LIBRARIES::Facet::NONE &&
                      CMediaPath::HasIdentityPath(reference.type) && !reference.backend.empty()};
  items.SetProperty(PROPERTY::NODE_TYPE, CMediaPath::NameOfKind(node->kind));
  items.SetProperty(PROPERTY::NODE_TITLE, items.GetLabel());
  if (identity)
    items.SetProperty(PROPERTY::NODE_PATH,
                      CMediaPath::IdentityPath(reference, CMediaPath::HasChildren(reference.type)));
}

//! The request a path's listing makes, narrowed by \p query if the path has a filter
std::optional<LIBRARIES::ListRequest> RequestOf(const CMediaPath& path, MEDIA::CLibraryQuery& query)
{
  std::optional<LIBRARIES::ListRequest> request{path.ToRequest()};
  if (!request || path.GetFilter().empty())
    return request;
  if (!query.LoadFromJson(path.GetFilter()))
    return std::nullopt;
  request->query = &query;
  return request;
}

//! Lists a node of a backend
bool ListNode(LIBRARIES::ILibraryBackend& backend, const CMediaPath& path, CFileItemList& items)
{
  MEDIA::CLibraryQuery query;
  std::optional<LIBRARIES::ListRequest> request{RequestOf(path, query)};
  if (!request)
    return false;
  request->details.merge(DetailsWantedBy(items));
  if (CMediaDirectory::ListsVariants(*request))
    request->details.insert(LIBRARIES::Detail::VARIANTS);

  CFileItemList listed;
  if (!CServiceBroker::GetLibraryManager().ListFrom(backend, *request, listed))
    return false;

  for (const auto& item : listed)
  {
    if (SetPath(*item, backend.GetId(), path, request->kind))
      items.Add(item);
    else
      CLog::LogF(LOGDEBUG, "{} listed {} without a reference of its own, left out", backend.GetId(),
                 item->GetLabel());
  }
  if (const std::optional<int> total{LIBRARIES::TotalOf(listed)})
    LIBRARIES::SetTotal(items, *total);
  items.SetContent(ContentOf(request->kind, request->of));
  ShowVariantsOfLabel(items, *request);
  return true;
}

/*!
 * \brief Gives an item of a combined listing its path. Values are merged by name and lead to what
 * every backend has of them; a person leads to what its backend has of them, nodes with an
 * identity to their backend's identity path, and the database's items keep their own paths.
 * \return false for an item that can't have a path here, such as one without a reference
 */
bool SetCombinedPath(CFileItem& item, const CMediaPath& path, const LIBRARIES::Kind& listed)
{
  const bool person{listed.facet == LIBRARIES::Facet::PERSON};
  if (!person && !CMediaPath::HasIdentityPath(listed.type))
  {
    item.SetDynPath({});
    item.SetFolder(true);
    // A category value by its text and its external ids, by which backends naming it differently
    // find it
    item =
        CFileItem{item, path.ValuePath(item.GetLabel(), listed.facet == LIBRARIES::Facet::CATEGORY
                                                            ? MEDIA::ExternalIdsOf(item)
                                                            : MEDIA::ExternalIds{})};
    ShowAsVariantLabel(item, listed, path.GetSection());
    return true;
  }

  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  if (!reference)
    return false;
  if (reference->IsLocal())
    return true;
  if (person)
  {
    item.SetDynPath({});
    item.SetFolder(true);
    item = CFileItem{item, path.WithBackend(reference->backend).ValuePath(reference->id)};
    return true;
  }
  if (!CMediaPath::HasIdentityPath(reference->type))
    return false;
  SetIdentityPath(item, *reference);
  return true;
}

/*!
 * \brief The local library's path a combined path stands for: its section, or a node of it.
 * Nullopt for a value, which the local library's listings don't lead to.
 */
std::optional<std::string> DatabasePathOf(const CMediaPath& path)
{
  if (path.GetLevel() == CMediaPath::Level::SECTION)
  {
    static const std::map<std::string_view, std::string_view, std::less<>> sections{
        {"movies", "videodb://movies/"},
        {"tvshows", "videodb://tvshows/"},
        {"musicvideos", "videodb://musicvideos/"},
        {"music", "musicdb://"},
    };
    const auto it{sections.find(path.GetSection())};
    return it != sections.end() ? std::optional{std::string{it->second}} : std::nullopt;
  }

  MEDIA::CLibraryQuery query;
  const std::optional<LIBRARIES::ListRequest> request{RequestOf(path, query)};
  if (!request || request->parent)
    return std::nullopt;
  return LIBRARIES::CDatabaseBackend::PathOf(*request);
}

//! Lists a node of a section from every backend serving it
/*!
 * \brief Names a listing about one node after it: a node with an identity, such as a show or a
 * person, as its backend gives it, and a value, such as a genre or a year, by itself. Returns the
 * node with an identity as its backend gave it; nullptr for none.
 */
std::shared_ptr<CFileItem> NameAfterNode(const CMediaPath& path, CFileItemList& items)
{
  if (path.IsVariants())
    return ShowNodeOf({path.GetBackend(), MEDIA::MediaType::Of(path.GetType()), path.GetId()},
                      items);
  const std::optional<LIBRARIES::ListRequest> request{path.ToRequest()};
  if (!request || !request->parent)
    return nullptr;
  const MEDIA::ItemReference& node{request->parent->reference};
  if (CMediaPath::HasIdentityPath(node.type) && !node.backend.empty())
    return ShowNodeOf(node, items);
  items.SetLabel(node.id);
  return nullptr;
}

/*!
 * \brief Lists the relations of an item: its holders of the filter's types, nearest first, then
 * its related items of the filter's related types, each marked with its relation. They are put
 * together from what its backends answer anyway: the holders by their references, one request
 * per backend and type, and the item's related items.
 */
bool ListRelations(const CMediaPath& path, CFileItemList& items)
{
  const MEDIA::ItemReference reference{path.GetBackend(), MEDIA::MediaType::Of(path.GetType()),
                                       path.GetId()};
  const std::shared_ptr<CFileItem> node{ShowNodeOf(reference, items)};
  if (!node)
    return false;

  const std::vector<std::string>& filter{path.GetRelationFilter()};
  const auto wanted{
      [&filter](std::string_view relation)
      { return filter.empty() || std::ranges::find(filter, relation) != filter.end(); }};
  auto& manager{CServiceBroker::GetLibraryManager()};

  std::vector<MEDIA::ItemReference> holders;
  std::map<std::pair<std::string, std::string>, std::vector<std::string>> idsByBackendAndType;
  for (const MEDIA::ItemReference& holder : MEDIA::HoldersOf(*node))
  {
    const std::string type{MEDIA::NameOf(holder.type)};
    if (!wanted(type))
      continue;
    holders.push_back(holder);
    idsByBackendAndType[{holder.backend, type}].push_back(holder.id);
  }
  CFileItemList listedHolders;
  for (const auto& [backendAndType, ids] : idsByBackendAndType)
  {
    const auto& [backendId, typeName] = backendAndType;
    const std::shared_ptr<LIBRARIES::ILibraryBackend> backend{manager.GetBackend(backendId)};
    if (!backend)
      continue;
    const MEDIA::MediaType type{MEDIA::MediaType::Of(typeName)};
    LIBRARIES::ListRequest request;
    request.kind = LIBRARIES::Kind{type};
    request.of = type;
    request.ids = ids;
    CFileItemList listed;
    if (!manager.ListFrom(*backend, request, listed))
      continue;
    for (const auto& item : listed)
    {
      if (SetPath(*item, backendId, path, request.kind))
        listedHolders.Add(item);
    }
  }
  for (const MEDIA::ItemReference& holder : holders)
  {
    for (const auto& item : listedHolders)
    {
      if (MEDIA::ReferenceOf(*item) == holder)
      {
        LIBRARIES::SetRelation(*item, MEDIA::NameOf(holder.type));
        items.Add(item);
        break;
      }
    }
  }

  // Related items of the declared related types, which aren't the item's extras
  const bool relatedWanted{filter.empty() ||
                           std::ranges::any_of(filter,
                                               [](const std::string& relation)
                                               {
                                                 const LIBRARIES::RelatedTypeInfo* type{
                                                     LIBRARIES::FindRelatedType(relation)};
                                                 return type && !type->owned;
                                               })};
  const std::shared_ptr<LIBRARIES::ILibraryBackend> backend{manager.GetBackend(reference.backend)};
  if (relatedWanted && backend && LIBRARIES::HasRelated(*node))
  {
    const std::optional<CMediaPath> relatedPath{
        CMediaPath::Parse(CMediaPath::RelatedPath(reference, LIBRARIES::Relation{}))};
    std::optional<LIBRARIES::ListRequest> request{relatedPath ? relatedPath->ToRequest()
                                                              : std::nullopt};
    CFileItemList listed;
    if (request && manager.ListFrom(*backend, *request, listed))
    {
      for (const auto& item : listed)
      {
        const std::optional<std::string> relation{LIBRARIES::RelatedTypeOf(*item)};
        if (relation && wanted(*relation) &&
            SetPath(*item, reference.backend, *relatedPath, request->kind))
        {
          LIBRARIES::SetRelation(*item, *relation);
          items.Add(item);
        }
      }
    }
  }
  return true;
}

bool ListCombinedNode(const CMediaPath& path, CFileItemList& items)
{
  MEDIA::CLibraryQuery query;
  std::optional<LIBRARIES::ListRequest> request{RequestOf(path, query)};
  if (!request)
    return false;
  request->details.merge(DetailsWantedBy(items));
  if (CMediaDirectory::ListsVariants(*request))
    request->details.insert(LIBRARIES::Detail::VARIANTS);

  CFileItemList listed;
  if (!CServiceBroker::GetLibraryManager().List(*request, listed))
    return false;

  for (const auto& item : listed)
  {
    if (SetCombinedPath(*item, path, request->kind))
      items.Add(item);
    else
      CLog::LogF(LOGDEBUG, "{} was listed without a reference, left out", item->GetLabel());
  }
  if (const std::optional<int> total{LIBRARIES::TotalOf(listed)})
    LIBRARIES::SetTotal(items, *total);
  items.SetContent(ContentOf(request->kind, request->of));
  ShowVariantsOfLabel(items, *request);
  NameAfterNode(path, items);
  DescribeListing(path, items);
  return true;
}
/*!
 * \brief Lists what a backend offers to choose from for an art type of one of its items. Images
 * keep their paths and show themselves; folders get their art choices path.
 */
bool ListArtChoices(const CMediaPath& path, CFileItemList& items)
{
  const MEDIA::ItemReference reference{path.GetBackend(), MEDIA::MediaType::Of(path.GetType()),
                                       path.GetId()};
  CFileItemList choices;
  if (!CServiceBroker::GetLibraryManager().GetArtChoices(reference, path.GetArtType(),
                                                         path.GetArtFolder(), choices))
    return false;

  for (const auto& choice : choices)
  {
    if (choice->GetPath().empty())
      continue;
    if (choice->IsFolder())
    {
      *choice = CFileItem{
          *choice, CMediaPath::ArtChoicesPath(reference, path.GetArtType(), choice->GetPath())};
    }
    else
    {
      if (!choice->HasArt(ART::TYPE::THUMB))
        choice->SetArt(ART::TYPE::THUMB, choice->GetPath());
      choice->SetArt(ART::TYPE::ICON, ART::DEFAULT::PICTURE);
      if (choice->GetLabel().empty())
        choice->SetLabel(Localized(13513));
    }
    items.Add(choice);
  }
  return true;
}
//! The URL Kodi plays an option from; for a direct path the file as Kodi reaches it, by path
//! substitution, or nullopt if it isn't there.
std::optional<std::string> PlayUrlOf(const LIBRARIES::PlaybackOption& option)
{
  if (option.method == LIBRARIES::PlayMethod::DIRECT_PATH)
  {
    std::string path{URIUtils::SubstitutePath(option.url)};
    if (!CFile::Exists(path))
    {
      CLog::Log(LOGINFO, "Library backend file {} isn't reachable as {}", option.url, path);
      return std::nullopt;
    }
    return path;
  }
  if (option.headers.empty())
    return option.url;
  CURL url{option.url};
  for (const auto& [name, value] : option.headers)
    url.SetProtocolOption(name, value);
  return url.Get();
}

} // namespace

std::string CMediaDirectory::LabelOf(std::string_view name)
{
  static const std::map<std::string_view, int, std::less<>> labels{
      {"movies", 342},    {"tvshows", 20343},   {"musicvideos", 20389}, {"music", 2},
      {"movie", 10024},   {"tvshow", 10024},    {"musicvideo", 10024},  {"year", 652},
      {"actors", 344},    {"directors", 20348}, {"writers", 20418},     {"set", 20434},
      {"tag", 20459},     {"artists", 133},     {"album", 132},         {"song", 134},
      {"content", 14022},
  };
  const auto it{labels.find(name)};
  return it != labels.end() ? Localized(it->second) : std::string{name};
}

void CMediaDirectory::SetBackend(CFileItem& item, const LIBRARIES::ILibraryBackend& backend)
{
  item.SetProperty(MEDIA::PROPERTY_BACKEND, backend.GetId());
  if (!backend.IsAvailable())
    item.SetProperty(MEDIA::PROPERTY_UNAVAILABLE, true);
}

bool CMediaDirectory::ListsVariants(const LIBRARIES::ListRequest& request)
{
  if (request.kind.facet != LIBRARIES::Facet::NONE || request.kind.type != request.of ||
      !CMediaPath::HasIdentityPath(request.of) || CMediaPath::HasChildren(request.of) ||
      CMediaPath::GroupOf(CMediaPath::SectionOf(request.of)) != LIBRARIES::MediaGroup::VIDEO)
    return false;
  const auto settingsComponent{CServiceBroker::GetSettingsComponent()};
  const std::shared_ptr<CSettings> settings{settingsComponent ? settingsComponent->GetSettings()
                                                              : nullptr};
  return settings && settings->GetBool(CSettings::SETTING_VIDEOLIBRARY_FLATTENVERSIONS);
}

bool CMediaDirectory::SetListedPath(CFileItem& item,
                                    const CMediaPath& node,
                                    const LIBRARIES::Kind& listed)
{
  return node.IsCombined() ? SetCombinedPath(item, node, listed)
                           : SetPath(item, node.GetBackend(), node, listed);
}

bool CMediaDirectory::GetDirectory(const CURL& url, CFileItemList& items)
{
  const std::optional<CMediaPath> path{CMediaPath::Parse(url.Get())};
  if (!path)
    return false;

  // The types of variant labels and categories are the section's declaration, combined and per
  // backend alike
  if (path->ListsSubtypes())
  {
    for (const std::string_view type : CMediaPath::SubtypesOf(path->GetSection(), path->GetFacet()))
    {
      const CMediaPath entry{path->SubtypePath(type)};
      AddFolder(items, entry.ToString(), LabelOfEntry(entry));
    }
    DescribeListing(*path, items);
    return true;
  }

  auto& manager{CServiceBroker::GetLibraryManager()};
  switch (path->GetLevel())
  {
    case CMediaPath::Level::ROOT:
      for (const std::string_view section : CMediaPath::Sections())
        AddFolder(items, CMediaPath::Combined(section).ToString(), LabelOf(section));
      AddFolder(items, CMediaPath::OfBackend("").ToString(), Localized(24083));
      return true;

    case CMediaPath::Level::BACKENDS:
      for (const auto& backend : manager.GetBackends())
      {
        AddFolder(items, CMediaPath::OfBackend(backend->GetId()).ToString(), backend->GetName());
        SetBackend(*items[items.Size() - 1], *backend);
      }
      return true;

    default:
      break;
  }

  if (path->IsCombined())
  {
    // Until another backend serves the section, its listings are the local library's
    if (manager.IsLocalOnly(path->GetSection()))
    {
      if (const std::optional<std::string> local{DatabasePathOf(*path)})
      {
        items.SetPath(*local);
        return CDirectory::GetDirectory(*local, items, "", DIR_FLAG_DEFAULTS);
      }
    }
    if (path->GetLevel() == CMediaPath::Level::NODE)
      return ListCombinedNode(*path, items);
    items.SetLabel(LabelOf(path->GetSection()));
    for (const CMediaPath& entry : CMediaPath::EntriesOf({}, path->GetSection()))
      AddFolder(items, entry.ToString(), LabelOfEntry(entry));
    return true;
  }

  const std::shared_ptr<LIBRARIES::ILibraryBackend> backend{manager.GetBackend(path->GetBackend())};
  if (!backend)
  {
    CLog::LogF(LOGDEBUG, "no library backend {} for {}", path->GetBackend(), url.GetRedacted());
    return false;
  }
  items.SetLabel(backend->GetName());

  switch (path->GetLevel())
  {
    case CMediaPath::Level::INSTANCE:
      AddFolder(items, CMediaPath::OfBackend(backend->GetId()).ToString() + "content/",
                CMediaDirectory::LabelOf("content"));
      return true;

    case CMediaPath::Level::CONTENT:
      for (const std::string_view section : CMediaPath::Sections())
      {
        if (backend->Offers(section))
          AddFolder(items, CMediaPath::OfBackend(backend->GetId(), section).ToString(),
                    CMediaDirectory::LabelOf(section));
      }
      return true;

    case CMediaPath::Level::SECTION:
      for (const CMediaPath& entry : CMediaPath::EntriesOf(backend->GetId(), path->GetSection()))
        AddFolder(items, entry.ToString(), LabelOfEntry(entry));
      return true;

    case CMediaPath::Level::NODE:
    case CMediaPath::Level::ITEM:
    {
      if (path->IsRelations())
      {
        if (!ListRelations(*path, items))
          return false;
        DescribeListing(*path, items);
        return true;
      }
      if (!ListNode(*backend, *path, items))
        return false;
      if (const std::shared_ptr<CFileItem> node{NameAfterNode(*path, items)})
        SetParentOf(*path, *node, items);
      if (path->IsVariants())
      {
        // As the local library labels and lists the versions of a movie and marks the default one
        for (const auto& item : items)
        {
          if (const std::string labels{LIBRARIES::ShownLabelsOf(*item)}; !labels.empty())
            item->SetLabel(labels);
          item->Select(LIBRARIES::IsDefaultVariant(*item));
        }
        items.SetContent(VariantsContentOf(MEDIA::MediaType::Of(path->GetType())));
      }
      DescribeListing(*path, items);
      return true;
    }

    case CMediaPath::Level::ART_CHOICES:
      return ListArtChoices(*path, items);

    default:
      return false;
  }
}

std::shared_ptr<CFileItem> CMediaDirectory::ItemOf(const std::string& path)
{
  const std::optional<CMediaPath> parsed{CMediaPath::Parse(path)};
  if (!parsed || !parsed->IsIdentityPath())
    return nullptr;
  return CServiceBroker::GetLibraryManager().GetItem(
      {parsed->GetBackend(), MEDIA::MediaType::Of(parsed->GetType()), parsed->GetId()});
}

bool CMediaDirectory::Resolve(CFileItem& item) const
{
  const std::optional<CMediaPath> path{CMediaPath::Parse(item.GetDynPath())};
  if (!path || path->GetLevel() != CMediaPath::Level::ITEM)
    return true;

  const MEDIA::ItemReference reference{path->GetBackend(), MEDIA::MediaType::Of(path->GetType()),
                                       path->GetId()};
  const LIBRARIES::CLibraryManager& manager{CServiceBroker::GetLibraryManager()};
  std::optional<MEDIA::ItemSource> source{MEDIA::SourceOf(item)};
  if (!source)
  {
    // An item known only by its path, such as a favourite
    if (const std::shared_ptr<CFileItem> listed{ItemOf(item.GetDynPath())})
    {
      item.UpdateInfo(*listed);
      item.AppendProperties(*listed);
      source = MEDIA::SourceOf(*listed);
    }
  }
  if (!source)
  {
    CLog::LogF(LOGERROR, "Library backend {} has no source of {} {}", reference.backend,
               path->GetType(), reference.id);
    return false;
  }

  for (const LIBRARIES::PlaybackOption& option : manager.ResolveSource(reference, source->id))
  {
    const std::optional<std::string> url{PlayUrlOf(option)};
    if (!url)
      continue;
    item.SetDynPath(*url);
    item.SetProperty(LIBRARIES::PLAY_METHOD_PROPERTY,
                     std::string{LIBRARIES::NameOf(option.method)});
    if (!source->mimeType.empty())
      item.SetMimeType(source->mimeType);
    return true;
  }
  return false;
}

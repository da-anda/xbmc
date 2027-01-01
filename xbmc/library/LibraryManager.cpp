/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "LibraryManager.h"

#include "FileItem.h"
#include "FileItemList.h"
#include "ServiceBroker.h"
#include "URL.h"
#include "library/AddonBackends.h"
#include "library/DatabaseBackend.h"
#include "library/ILibraryBackend.h"
#include "library/LibraryChanges.h"
#include "library/LibraryPresentation.h"
#include "library/LibraryRelated.h"
#include "library/LibraryTotals.h"
#include "library/LibraryVariants.h"
#include "library/ListingCache.h"
#include "library/MediaPath.h"
#include "media/LibraryItemReference.h"
#include "media/LibraryItemSource.h"
#include "media/MediaType.h"
#include "music/tags/MusicInfoTag.h"
#include "profiles/ProfileManager.h"
#include "settings/SettingsComponent.h"
#include "utils/ArtTypes.h"
#include "utils/StringUtils.h"
#include "utils/log.h"
#include "video/VideoInfoTag.h"
#include "video/VideoUtils.h"

#include <algorithm>
#include <map>
#include <mutex>
#include <set>
#include <vector>

namespace KODI::LIBRARIES
{
namespace
{
//! The content type a request's media are of; empty if any backend could answer it
std::string_view ContentTypeOf(const ListRequest& request)
{
  return CMediaPath::SectionOf(request.of != MEDIA::TYPE::NONE ? request.of : request.kind.type);
}

//! Adds the page \p sorting asks for of \p listed to \p items, sorting \p listed first if \p sort
void AddPage(CFileItemList& listed, const SortDescription& sorting, bool sort, CFileItemList& items)
{
  if (sort)
  {
    SortDescription order{sorting};
    order.limitStart = 0;
    order.limitEnd = -1;
    listed.Sort(order);
  }
  const int start{std::max(sorting.limitStart, 0)};
  const int end{sorting.limitEnd >= 0 ? std::min(sorting.limitEnd, listed.Size()) : listed.Size()};
  for (int i = start; i < end; ++i)
    items.Add(listed[i]);
}

/*!
 * Lists the nodes of a recursive request's kind within its parent level by level, with requests
 * for immediate children only, for a backend that doesn't answer the request itself. Unpaged.
 */
bool ListWithin(ILibraryBackend& backend, const ListRequest& request, CFileItemList& items)
{
  const MEDIA::TYPE childType{CMediaPath::ChildTypeOf(request.parent->reference.type)};
  if (childType == MEDIA::TYPE::NONE)
    return false;

  ListRequest each{request};
  each.sorting.limitStart = 0;
  each.sorting.limitEnd = -1;
  if (request.kind == Kind{childType})
  {
    each.recursive = false;
    return backend.List(each, items);
  }

  ListRequest children;
  children.kind = Kind{childType};
  children.of = childType;
  children.parent = request.parent;
  CFileItemList listed;
  if (!backend.List(children, listed))
    return false;
  for (const auto& child : listed)
  {
    const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(*child)};
    if (!reference)
      continue;
    each.parent = Node{*reference, Kind{reference->type}};
    if (!ListWithin(backend, each, items))
      return false;
  }
  return true;
}

} // namespace

CLibraryManager::CLibraryManager() : m_reports(std::make_shared<CLibraryChanges>(*this))
{
}

CLibraryManager::~CLibraryManager() = default;

void CLibraryManager::Register(const std::shared_ptr<ILibraryBackend>& backend)
{
  {
    std::unique_lock lock(m_lock);
    std::erase_if(m_backends,
                  [&backend](const auto& known) { return known->GetId() == backend->GetId(); });
    m_backends.push_back(backend);
  }
  CLog::Log(LOGINFO, "Library backend {} ({}) registered", backend->GetId(), backend->GetName());
  LISTING_CACHE::Clear(LISTING_CACHE::GroupsOf(backend->GetContentTypes()));
  NotifyBackendChanged();
}

void CLibraryManager::Unregister(std::string_view id)
{
  std::shared_ptr<ILibraryBackend> backend;
  {
    std::unique_lock lock(m_lock);
    const auto it{
        std::ranges::find_if(m_backends, [id](const auto& known) { return known->GetId() == id; })};
    if (it == m_backends.end())
      return;
    backend = *it;
    m_backends.erase(it);
  }
  ForgetAccess(id);
  CLog::Log(LOGINFO, "Library backend {} unregistered", id);
  LISTING_CACHE::Clear(LISTING_CACHE::GroupsOf(backend->GetContentTypes()));
  NotifyBackendChanged();
}

void CLibraryManager::NotifyBackendChanged()
{
  ++m_changes;
  m_events.HandleEvent(BackendsChanged{});
}

void CLibraryManager::StartAddonBackends(ADDON::CAddonMgr& addonMgr)
{
  m_addonBackends = std::make_unique<CAddonBackends>(addonMgr, *this);
  m_addonBackends->Start();
  m_reports->Start();
}

void CLibraryManager::StopAddonBackends()
{
  m_addonBackends.reset();
}

bool CLibraryManager::ConnectAddonBackend(const std::string& addonId,
                                          const std::string& instanceId,
                                          std::shared_ptr<IAddonBackendConnection> connection)
{
  ForgetAccess(addonId + "/" + instanceId);
  return m_addonBackends && m_addonBackends->Connect(addonId, instanceId, std::move(connection));
}

void CLibraryManager::DisconnectAddonBackend(const std::string& addonId,
                                             const IAddonBackendConnection& connection)
{
  ForgetAccessOfAddon(addonId);
  if (m_addonBackends)
    m_addonBackends->Disconnect(addonId, connection);
}

void CLibraryManager::SetAddonBackendOnline(const std::string& addonId,
                                            const IAddonBackendConnection& connection,
                                            bool online)
{
  ForgetAccessOfAddon(addonId);
  if (m_addonBackends)
    m_addonBackends->SetOnline(addonId, connection, online);
}

std::shared_ptr<ILibraryBackend> CLibraryManager::GetBackend(std::string_view id) const
{
  std::unique_lock lock(m_lock);
  const auto it{
      std::ranges::find_if(m_backends, [id](const auto& known) { return known->GetId() == id; })};
  return it != m_backends.end() ? *it : nullptr;
}

std::vector<std::shared_ptr<ILibraryBackend>> CLibraryManager::GetBackends() const
{
  std::unique_lock lock(m_lock);
  return m_backends;
}

bool CLibraryManager::IsLocalOnly(std::string_view contentType) const
{
  return std::ranges::none_of(
      GetBackends(), [contentType](const auto& backend)
      { return !MEDIA::IsLocalLibrary(backend->GetId()) && backend->Serves(contentType); });
}

bool CLibraryManager::IsLibraryItem(const CFileItem& item)
{
  return MEDIA::ReferenceOf(item).has_value();
}

namespace
{
//! The keys a value is merged by: its external ids, if it is a category value, and its text
std::vector<std::string> MergeKeysOf(const CFileItem& item, const Kind& kind)
{
  std::vector<std::string> keys;
  if (kind.facet == Facet::CATEGORY)
  {
    for (const auto& [type, id] : MEDIA::ExternalIdsOf(item))
      keys.push_back(type + ":" + id);
  }
  keys.push_back("text:" + StringUtils::ToLower(item.GetLabel()));
  return keys;
}

//! Adds the external ids of a value merged into another to it, so its path names them all
void AddExternalIds(CFileItem& into, const CFileItem& merged)
{
  MEDIA::ExternalIds ids{MEDIA::ExternalIdsOf(into)};
  ids.merge(MEDIA::ExternalIdsOf(merged));
  MEDIA::SetExternalIds(into, ids);
}
} // namespace

bool CLibraryManager::MergesByName(const Kind& kind)
{
  // Nodes with an identity and people need an external id to be matched by
  return !CMediaPath::HasIdentityPath(kind.type) && kind.facet != Facet::PERSON;
}

bool CLibraryManager::List(const ListRequest& request, CFileItemList& items) const
{
  // A value merged across backends is asked of each as the parent, by its text and the external ids
  // it was merged by
  ListRequest each{request};
  // Every backend lists the first items up to the page's end; the page is cut from the merge
  each.sorting.limitStart = 0;

  const bool byName{MergesByName(request.kind)};
  std::map<std::string, std::shared_ptr<CFileItem>, std::less<>> named;
  const std::string_view contentType{ContentTypeOf(request)};
  int answered{0};
  std::optional<int> total{0};
  CFileItemList merged;
  for (const auto& backend : GetBackends())
  {
    if (!contentType.empty() && !backend->Serves(contentType))
      continue;
    CFileItemList backendItems;
    if (!ListFrom(*backend, each, backendItems))
      continue;
    ++answered;
    if (const std::optional<int> listed{TotalOf(backendItems)}; total && listed)
      *total += *listed;
    else
      total.reset();
    for (const auto& item : backendItems)
    {
      if (!byName)
      {
        merged.Add(item);
        continue;
      }
      // The same value by an external id both have, else by its text
      const std::vector<std::string> keys{MergeKeysOf(*item, request.kind)};
      const auto found{std::ranges::find_if(keys, [&named](const std::string& key)
                                            { return named.contains(key); })};
      if (found != keys.end())
      {
        const std::shared_ptr<CFileItem>& into{named.at(*found)};
        AddTotal(*into, *item);
        if (request.kind.facet == Facet::CATEGORY)
        {
          AddExternalIds(*into, *item);
          for (const std::string& key : keys)
            named.try_emplace(key, into);
        }
        continue;
      }
      merged.Add(item);
      for (const std::string& key : keys)
        named.try_emplace(key, item);
    }
  }

  // Values merged by name share some, so their backends' totals count those twice
  if (byName)
    total = IsLimited(request) ? std::nullopt : std::optional{merged.Size()};
  AddPage(merged, request.sorting, answered > 1, items);
  if (total)
    SetTotal(items, *total);
  return answered > 0;
}

namespace
{
//! Kodi keeps no play state of its own for a backend that doesn't store it, and shows none
void ClearPlayState(CFileItem& item)
{
  if (item.HasVideoInfoTag())
  {
    CVideoInfoTag& tag{*item.GetVideoInfoTag()};
    tag.ResetPlayCount();
    tag.m_lastPlayed.Reset();
    tag.SetResumePoint(CBookmark{});
    item.SetOverlayImage(CGUIListItem::ICON_OVERLAY_NONE);
  }
  else if (item.HasMusicInfoTag())
  {
    MUSIC_INFO::CMusicInfoTag& tag{*item.GetMusicInfoTag()};
    tag.SetPlayCount(0);
    tag.SetLastPlayed(CDateTime{});
  }
}

//! How many types hold a type above it at most: 0 for a TV show, 2 for an episode. A type holding
//! its own, as extras folders do, counts once.
int DepthOf(MEDIA::TYPE type)
{
  int depth{0};
  for (const MEDIA::TYPE parent : MEDIA::ParentsOf(type))
  {
    if (parent != type)
      depth = std::max(depth, DepthOf(parent) + 1);
  }
  return depth;
}

//! The types holding a type, directly or further up, the nearest first: season before TV show
std::vector<MEDIA::TYPE> HoldersOf(MEDIA::TYPE type)
{
  std::vector<MEDIA::TYPE> holders{MEDIA::ParentsOf(type)};
  for (size_t i = 0; i < holders.size(); ++i)
  {
    for (const MEDIA::TYPE parent : MEDIA::ParentsOf(holders[i]))
    {
      if (std::ranges::find(holders, parent) == holders.end())
        holders.push_back(parent);
    }
  }
  std::ranges::stable_sort(holders, std::ranges::greater{}, DepthOf);
  return holders;
}

/*!
 * \brief Lets an item without art of a type show that art of its nearest holder that lends it
 * (MEDIA::LendsArt()), which the backend sends as "<holder type>.<art type>", such as a song's
 * "album.thumb". Any other art of a holder stays under its prefixed name only.
 */
void ShowHoldersArt(CFileItem& item)
{
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  if (!reference)
    return;
  for (const MEDIA::TYPE holder : HoldersOf(reference->type))
  {
    const std::string prefix{MEDIA::NameOf(holder) + "."};
    for (const auto& [name, url] : item.GetArt())
    {
      if (!name.starts_with(prefix))
        continue;
      if (const std::string type{name.substr(prefix.size())};
          !item.HasArt(type) && MEDIA::LendsArt(holder, reference->type, type))
        item.SetArtFallback(type, name);
    }
  }
}

//! Dates an item the backend gave no date (as the local library does). Used for "Date" sorts and labels
void ShowDateOfDetails(CFileItem& item)
{
  if (!item.GetDateTime().IsValid() && item.HasVideoInfoTag())
    VIDEO::UTILS::SetDateOfItem(item, *item.GetVideoInfoTag());
}

//! Lets the player choice and the playlist check know an item's MIME type before it is resolved
void ShowMimeTypeOfSource(CFileItem& item)
{
  if (const std::optional<MEDIA::ItemSource> source{MEDIA::SourceOf(item)};
      source && !source->mimeType.empty())
    item.SetMimeType(source->mimeType);
}

//! Whether an image is given relative to its backend's server: a path without a protocol
bool IsRelativeToServer(std::string_view url)
{
  return !url.empty() && url.find("://") == std::string_view::npos && url.front() != '/' &&
         url.front() != '\\' && !(url.size() > 1 && url[1] == ':');
}

//! The path Kodi keeps of an image of a backend, which is relative to its server if it has no protocol
std::string ArtPathOf(std::string_view backend, const std::string& url)
{
  return IsRelativeToServer(url) ? CMediaPath::ArtPath(backend, url) : url;
}

//! Gives the images of an item and its cast that are relative to its backend's server their art paths
void ShowArtOfServer(CFileItem& item, std::string_view backend)
{
  const KODI::ART::Artwork art{item.GetArt()};
  for (const auto& [type, url] : art)
  {
    if (IsRelativeToServer(url))
      item.SetArt(type, CMediaPath::ArtPath(backend, url));
  }
  if (!item.HasVideoInfoTag())
    return;
  for (SActorInfo& actor : item.GetVideoInfoTag()->m_cast)
  {
    if (IsRelativeToServer(actor.thumb))
    {
      actor.thumb = CMediaPath::ArtPath(backend, actor.thumb);
      actor.thumbUrl = CScraperUrl(actor.thumb);
    }
  }
}

//! Whether Kodi clears the play state of a backend's items
bool ShowsNoPlayState(const ILibraryBackend& backend)
{
  return !backend.Stores(MEDIA::Capability::PROGRESS);
}

/*!
 * \brief Shows on the items that have variants the progress of their variants. Asks the backend
 * for the variants once per media type, by the ids of those items.
 */
void ShowProgressOfVariants(ILibraryBackend& backend, const CFileItemList& items)
{
  std::map<std::string, std::vector<std::string>, std::less<>> idsByType;
  for (const auto& item : items)
  {
    if (const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(*item)};
        reference && HasVariants(*item))
      idsByType[reference->type.Name()].push_back(reference->id);
  }
  for (const auto& [type, ids] : idsByType)
  {
    ListRequest request;
    request.kind = Kind{MEDIA::MediaType::Of(type)};
    request.of = MEDIA::MediaType::Of(type);
    request.ids = ids;
    request.details = {Detail::VARIANTS};
    CFileItemList answer;
    if (!backend.List(request, answer))
      continue;
    std::map<std::string, std::vector<std::shared_ptr<CFileItem>>, std::less<>> variantsOf;
    for (const auto& variant : answer)
    {
      if (const std::optional<std::string> of{VariantOf(*variant)})
        variantsOf[*of].push_back(variant);
    }
    for (const auto& item : items)
    {
      const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(*item)};
      if (!reference || reference->type.Name() != type || !HasVariants(*item))
        continue;
      if (const auto variants{variantsOf.find(reference->id)}; variants != variantsOf.end())
        LIBRARIES::ShowProgressOfVariants(*item, variants->second);
    }
  }
}
} // namespace

std::shared_ptr<CFileItem> CLibraryManager::GetItem(const MEDIA::ItemReference& reference,
                                                    const std::set<Detail>& details) const
{
  const std::shared_ptr<ILibraryBackend> backend{GetBackend(reference.backend)};
  if (!backend || !backend->IsAvailable())
    return nullptr;
  std::shared_ptr<CFileItem> item{backend->GetItem(reference, details)};
  if (!item)
    return nullptr;
  if (const std::optional<std::string> of{VariantOf(*item)})
  {
    if (const std::shared_ptr<CFileItem> holder{
            backend->GetItem({reference.backend, reference.type, *of}, details)})
      item = CompleteVariant(*holder, *item);
  }
  if (ShowsNoPlayState(*backend))
    ClearPlayState(*item);
  else if (HasVariants(*item))
  {
    CFileItemList items;
    items.Add(item);
    ShowProgressOfVariants(*backend, items);
  }
  if (!MEDIA::IsLocalLibrary(backend->GetId()))
  {
    ShowArtOfServer(*item, backend->GetId());
    ShowHoldersArt(*item);
    ShowMimeTypeOfSource(*item);
    ShowDateOfDetails(*item);
    ShowVariantData(*item);
  }
  return item;
}

bool CLibraryManager::ListFrom(ILibraryBackend& backend,
                               const ListRequest& request,
                               CFileItemList& items) const
{
  if (!backend.IsAvailable())
    return false;
  ListRequest asked{request};
  if (ShowsTotals(request))
    asked.details.insert(Detail::TOTAL);
  if (!backend.List(asked, items))
  {
    if (!request.recursive || !request.parent)
      return false;
    items.Clear();
    CFileItemList within;
    if (!ListWithin(backend, asked, within))
      return false;
    AddPage(within, request.sorting, true, items);
    SetTotal(items, within.Size());
  }
  if (ShowsNoPlayState(backend))
  {
    for (const auto& item : items)
      ClearPlayState(*item);
  }
  // Where the variants aren't listed in place of their items
  else if (!request.details.contains(Detail::VARIANTS))
    ShowProgressOfVariants(backend, items);
  if (!MEDIA::IsLocalLibrary(backend.GetId()))
  {
    for (const auto& item : items)
    {
      ShowArtOfServer(*item, backend.GetId());
      ShowHoldersArt(*item);
      ShowMimeTypeOfSource(*item);
      ShowDateOfDetails(*item);
    }
  }
  if (request.details.contains(Detail::VARIANTS))
    ListVariantsInPlace(items);
  if (request.relation)
    KeepRelated(items, *request.relation);
  // The local library lists its items of a version type itself
  if (!MEDIA::IsLocalLibrary(backend.GetId()))
  {
    if (request.parent && request.parent->kind.facet == Facet::VARIANT)
      KeepVariantsLabelled(items, request.parent->kind.subtype, request.parent->reference.id);
    for (const auto& item : items)
      ShowAsLocalLibrary(*item, request);
  }
  if (!TotalOf(items) && !IsLimited(request))
    SetTotal(items, items.Size());
  return true;
}

std::string CLibraryManager::ChildrenPathOf(const CFileItem& item) const
{
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  if (!reference || !CMediaPath::HasChildren(reference->type))
    return {};
  // Until another backend serves the item's section, its listings are the local library's
  if (reference->IsLocal() && IsLocalOnly(CMediaPath::SectionOf(reference->type)))
    return CDatabaseBackend::ChildrenPathOf(item).value_or("");
  return CMediaPath::IdentityPath(*reference, true);
}

std::optional<bool> CLibraryManager::HasContent(Content content) const
{
  std::optional<bool> result;
  for (const auto& backend : GetBackends())
  {
    if (const std::optional<bool> has{backend->HasContent(content)})
    {
      if (*has)
        return true;
      result = false;
    }
  }
  return result;
}

std::optional<bool> CLibraryManager::HasPeopleInRole(const std::string& role, MEDIA::TYPE of) const
{
  ListRequest request;
  request.kind = Kind{Facet::PERSON, CMediaPath::RoleOf(role)};
  request.of = of;
  request.sorting.limitEnd = 1;
  CFileItemList items;
  if (!List(request, items))
    return std::nullopt;
  return !items.IsEmpty();
}

bool CLibraryManager::ListPeopleOf(const MEDIA::ItemReference& item,
                                   std::string_view role,
                                   CFileItemList& people) const
{
  const std::shared_ptr<ILibraryBackend> backend{GetBackend(item.backend)};
  if (!backend)
    return false;
  ListRequest request;
  request.kind = Kind{Facet::PERSON, CMediaPath::RoleOf(role)};
  request.of = item.type;
  request.parent = Node{item, Kind{item.type}};
  if (!ListFrom(*backend, request, people))
    return false;
  // Listed outside a directory, a person gets the path a directory gives it
  for (const auto& person : people)
  {
    if (const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(*person)})
    {
      *person = CFileItem{*person, CMediaPath::IdentityPath(*reference, true)};
      person->SetFolder(true);
    }
  }
  return true;
}

namespace
{
//! What a change changes, by the capability that changes it
std::set<MEDIA::Capability> AspectsOf(const ItemChanges& changes)
{
  std::set<MEDIA::Capability> aspects;
  if (changes.HasPlayState())
    aspects.insert({MEDIA::Capability::PROGRESS, MEDIA::Capability::RESUME});
  if (changes.userRating)
    aspects.insert(MEDIA::Capability::USER_RATING);
  if (!changes.art.empty())
    aspects.insert(MEDIA::Capability::CHOOSE_ART);
  if (changes.title || changes.sortTitle)
    aspects.insert(MEDIA::Capability::EDIT_DETAILS);
  return aspects;
}

std::shared_ptr<ILibraryBackend> BackendOf(const CLibraryManager& manager,
                                           const std::optional<MEDIA::ItemReference>& reference)
{
  if (!reference)
    return {};
  auto backend{manager.GetBackend(reference->backend)};
  return backend && backend->IsAvailable() ? backend : nullptr;
}
} // namespace

bool CLibraryManager::IsBackendItem(const CFileItem& item)
{
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  return reference && !reference->IsLocal();
}

bool CLibraryManager::Can(const CFileItem& item, MEDIA::Capability capability) const
{
  return Can(item, capability, UserCanWrite());
}

bool CLibraryManager::Can(const CFileItem& item,
                          MEDIA::Capability capability,
                          bool userCanWrite) const
{
  // Not again while a change of it waits for the backend
  return Allows(item, capability, userCanWrite) && !IsUpdating(item, capability);
}

bool CLibraryManager::Allows(const CFileItem& item,
                             MEDIA::Capability capability,
                             bool userCanWrite) const
{
  using enum MEDIA::Capability;
  if (item.IsParentFolder())
    return false;
  //! @todo Play state is stored in the locked database, so a read-only profile can't keep its
  //! own watched state or resume points.
  if (!userCanWrite && capability != VERSIONS_LIST && capability != EXTRAS_LIST &&
      capability != RELATED_LIST)
    return false;

  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  if (!reference)
    return MEDIA::CanByPath(item, capability);
  // A variant can always show its movie's variants, also when listed in place of the movie
  if ((capability == VERSIONS_LIST &&
       (HasRelations(item, {std::string{RELATIONS::VARIANTS}}) || VariantOf(item))) ||
      (capability == EXTRAS_LIST && HasRelations(item, {std::string{RELATIONS::EXTRAS}})) ||
      (capability == RELATED_LIST && HasRelations(item, {std::string{RELATIONS::RELATED}})))
    return true;
  // A value merged by name has no backend to store a change
  const auto backend{GetBackend(reference->backend)};
  return backend && backend->Can(item, capability);
}

bool CLibraryManager::UserCanWrite()
{
  const auto settings{CServiceBroker::GetSettingsComponent()};
  return settings && settings->GetProfileManager()->CanWriteDatabases();
}

bool CLibraryManager::UpdateItem(const CFileItem& item, const ItemChanges& changes) const
{
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  const auto backend{BackendOf(*this, reference)};
  if (!backend)
    return false;
  // A play state change is one of the item's play state, whether or not it resumes
  std::set<MEDIA::Capability> needed{AspectsOf(changes)};
  needed.erase(MEDIA::Capability::RESUME);
  if (!std::ranges::all_of(needed, [this, &item](MEDIA::Capability capability)
                           { return Allows(item, capability, UserCanWrite()); }))
    return false;

  // The backend knows its images by the path it gave
  ItemChanges stored{changes};
  for (auto& [type, art] : stored.art)
  {
    if (const auto server{CMediaPath::SplitArtPath(art.image)};
        server && server->first == reference->backend)
      art.image = server->second;
  }

  const std::set<MEDIA::Capability> aspects{AspectsOf(changes)};
  m_reports->BeginWrite(*reference, aspects);
  if (backend->UpdateItem(*reference, stored))
    return true;
  m_reports->EndWrite(*reference, aspects);
  CLog::Log(LOGWARNING, "Library backend {} didn't store a change to {} {}", backend->GetId(),
            MEDIA::NameOf(reference->type), reference->id);
  return false;
}

bool CLibraryManager::HandlesAsWhole(const CFileItem& item, MEDIA::Capability capability) const
{
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  const auto backend{BackendOf(*this, reference)};
  return backend && MEDIA::IsContainer(reference->type) &&
         backend->HandlesAsWhole(capability, reference->type);
}

std::vector<std::string> CLibraryManager::GetArtTypes(const CFileItem& item) const
{
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  const auto backend{BackendOf(*this, reference)};
  return backend ? backend->GetArtTypes(*reference) : std::vector<std::string>{};
}

ArtOptions CLibraryManager::GetArtOptions(const CFileItem& item, const std::string& artType) const
{
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  const auto backend{BackendOf(*this, reference)};
  return backend ? backend->GetArtOptions(*reference, artType) : ArtOptions{};
}

bool CLibraryManager::GetArtChoices(const MEDIA::ItemReference& reference,
                                    const std::string& artType,
                                    const std::string& folder,
                                    CFileItemList& choices) const
{
  const auto backend{BackendOf(*this, reference)};
  if (!backend || !backend->GetArtChoices(reference, artType, folder, choices))
    return false;
  for (const auto& choice : choices)
  {
    if (!choice->IsFolder())
      *choice = CFileItem{*choice, ArtPathOf(backend->GetId(), choice->GetPath())};
    if (choice->HasArt(KODI::ART::TYPE::THUMB))
      choice->SetArt(KODI::ART::TYPE::THUMB,
                     ArtPathOf(backend->GetId(), choice->GetArt(KODI::ART::TYPE::THUMB)));
  }
  return true;
}

std::vector<PlaybackOption> CLibraryManager::ResolveSource(const MEDIA::ItemReference& reference,
                                                           const std::string& sourceId) const
{
  const auto backend{BackendOf(*this, reference)};
  if (!backend)
    return {};
  std::vector<PlaybackOption> options{backend->ResolveSource(reference, sourceId)};
  std::erase_if(options, [](const PlaybackOption& option) { return option.url.empty(); });
  if (options.empty())
    CLog::Log(LOGWARNING, "Library backend {} didn't resolve source {} of {} {}", backend->GetId(),
              sourceId, MEDIA::NameOf(reference.type), reference.id);
  return options;
}

bool CLibraryManager::RefreshItem(const CFileItem& item) const
{
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  const auto backend{BackendOf(*this, reference)};
  if (!backend || !Allows(item, MEDIA::Capability::REFRESH, UserCanWrite()))
    return false;
  m_reports->BeginWrite(*reference, {MEDIA::Capability::REFRESH});
  if (backend->RefreshItem(*reference))
    return true;
  m_reports->EndWrite(*reference, {MEDIA::Capability::REFRESH});
  CLog::Log(LOGWARNING, "Library backend {} didn't refresh {} {}", backend->GetId(),
            MEDIA::NameOf(reference->type), reference->id);
  return false;
}

bool CLibraryManager::RemoveItem(const CFileItem& item) const
{
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  const auto backend{BackendOf(*this, reference)};
  if (!backend || !Allows(item, MEDIA::Capability::DELETE, UserCanWrite()))
    return false;
  m_reports->BeginWrite(*reference, {MEDIA::Capability::DELETE});
  if (backend->RemoveItem(*reference))
    return true;
  m_reports->EndWrite(*reference, {MEDIA::Capability::DELETE});
  CLog::Log(LOGWARNING, "Library backend {} didn't remove {} {}", backend->GetId(),
            MEDIA::NameOf(reference->type), reference->id);
  return false;
}

std::optional<Access> CLibraryManager::GetAccess(std::string_view backend) const
{
  std::unique_lock lock(m_accessLock);
  if (const auto it{m_access.find(backend)}; it != m_access.end())
    return it->second;
  return AskAccess(backend);
}

std::optional<Access> CLibraryManager::RenewAccess(std::string_view backend,
                                                   const Access& refused) const
{
  std::unique_lock lock(m_accessLock);
  if (const auto it{m_access.find(backend)}; it != m_access.end() && it->second != refused)
    return it->second;
  return AskAccess(backend);
}

std::optional<Access> CLibraryManager::AskAccess(std::string_view backend) const
{
  m_access.erase(std::string{backend});
  const auto known{BackendOf(*this, MEDIA::ItemReference{std::string{backend}, {}, {}})};
  if (!known)
    return std::nullopt;
  std::optional<Access> access{known->GetAccess()};
  if (!access || access->baseUrl.empty())
  {
    CLog::Log(LOGWARNING, "Library backend {} didn't tell how its server is reached", backend);
    return std::nullopt;
  }
  m_access.emplace(backend, *access);
  return access;
}

void CLibraryManager::ForgetAccess(std::string_view backend)
{
  std::unique_lock lock(m_accessLock);
  m_access.erase(std::string{backend});
}

void CLibraryManager::ForgetAccessOfAddon(std::string_view addonId)
{
  const std::string prefix{std::string{addonId} + "/"};
  std::unique_lock lock(m_accessLock);
  std::erase_if(m_access,
                [&prefix](const auto& access) { return access.first.starts_with(prefix); });
}

std::string CLibraryManager::ArtUrlOf(const Access& access, std::string_view relativePath)
{
  std::string url{access.baseUrl};
  if (url.ends_with('/') && relativePath.starts_with('/'))
    relativePath.remove_prefix(1);
  else if (!url.ends_with('/') && !relativePath.starts_with('/'))
    url += '/';
  url += relativePath;

  char separator{url.find('?') == std::string::npos ? '?' : '&'};
  for (const auto& [name, value] : access.query)
  {
    url += separator + CURL::Encode(name) + "=" + CURL::Encode(value);
    separator = '&';
  }
  if (access.headers.empty())
    return url;
  CURL withHeaders{url};
  for (const auto& [name, value] : access.headers)
    withHeaders.SetProtocolOption(name, value);
  return withHeaders.Get();
}

bool CLibraryManager::IsUpdating(const CFileItem& item,
                                 MEDIA::Capability aspect,
                                 std::chrono::milliseconds after) const
{
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  return reference && m_reports->IsWriting(*reference, aspect, after);
}

} // namespace KODI::LIBRARIES

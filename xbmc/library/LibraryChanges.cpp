/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "LibraryChanges.h"

#include "FileItem.h"
#include "FileItemList.h"
#include "ServiceBroker.h"
#include "interfaces/AnnouncementEvents.h"
#include "interfaces/AnnouncementManager.h"
#include "library/ILibraryBackend.h"
#include "library/LibraryManager.h"
#include "library/ListingCache.h"
#include "library/MediaPath.h"
#include "utils/log.h"

#include <algorithm>
#include <chrono>
#include <initializer_list>
#include <mutex>
#include <optional>
#include <vector>

namespace KODI::LIBRARIES
{
namespace
{
void AddOnce(std::vector<MEDIA::ItemReference>& to, const std::vector<MEDIA::ItemReference>& items)
{
  for (const auto& item : items)
  {
    if (std::ranges::find(to, item) == to.end())
      to.push_back(item);
  }
}

//! Gives a listed item its identity path, as listings give it; false if it has none
bool SetIdentityPath(CFileItem& item, const MEDIA::ItemReference& reference)
{
  if (!CMediaPath::HasIdentityPath(reference.type))
    return false;
  const bool folder{CMediaPath::HasChildren(reference.type)};
  item.SetDynPath({});
  item.SetFolder(folder);
  item = CFileItem{item, CMediaPath::IdentityPath(reference, folder)};
  return true;
}

//! Clears the cached listings of the groups the reported items and content types are in
void ClearListingCaches(const ILibraryBackend& backend,
                        const std::set<std::string>& reportedContentTypes,
                        std::initializer_list<const std::vector<MEDIA::ItemReference>*> items)
{
  std::vector<std::string> contentTypes{reportedContentTypes.begin(), reportedContentTypes.end()};
  for (const auto* references : items)
  {
    for (const auto& reference : *references)
      contentTypes.emplace_back(CMediaPath::SectionOf(reference.type));
  }
  // An empty content type is everything of the backend, as is a type of no section
  if (std::ranges::any_of(contentTypes, [](const std::string& type) { return type.empty(); }))
    contentTypes = backend.GetContentTypes();
  LISTING_CACHE::Clear(LISTING_CACHE::GroupsOf(contentTypes));
}

//! How long no report comes before what was reported is handled
constexpr std::chrono::milliseconds PAUSE{200};

void Add(std::vector<MEDIA::MediaType>& to, const std::vector<MEDIA::MediaType>& types)
{
  for (const auto& type : types)
  {
    if (std::ranges::find(to, type) == to.end())
      to.push_back(type);
  }
}

//! The types holding an item of a type that show its changes as their own
std::vector<MEDIA::MediaType> HoldingAffected(const MEDIA::MediaType& type)
{
  std::vector<MEDIA::MediaType> holding{MEDIA::AffectedBy(type)};
  std::erase(holding, type);
  return holding;
}

/*!
 * The types a changed content type affects; nullopt for a content type of a backend's own, whose
 * items may be of any type
 */
std::optional<std::vector<MEDIA::MediaType>> TypesOf(const std::string& contentType)
{
  using enum MEDIA::TYPE;
  std::vector<MEDIA::MediaType> types;
  for (const MEDIA::TYPE type :
       {MOVIE, VIDEO_COLLECTION, TV_SHOW, SEASON, EPISODE, MUSIC_VIDEO, ARTIST, ALBUM, SONG})
  {
    if (CMediaPath::SectionOf(type) == contentType)
      Add(types, MEDIA::AffectedByAddingOrRemoving(type));
  }
  if (types.empty())
    return std::nullopt;
  return types;
}
} // namespace

CLibraryChanges::CLibraryChanges(CLibraryManager& manager,
                                 std::chrono::milliseconds delay,
                                 Announce announce)
  : CThread("LibraryChanges"),
    m_manager(manager),
    m_delay(delay),
    m_announce(std::move(announce))
{
  if (!m_announce)
    m_announce = [](const ANNOUNCEMENT::Announcement& announcement)
    {
      if (const auto announcer{CServiceBroker::GetAnnouncementManager()})
        announcer->Announce(announcement);
    };
}

CLibraryChanges::~CLibraryChanges()
{
  m_bStop = true;
  m_reported.Set();
  StopThread();
}

void CLibraryChanges::Start()
{
  if (!IsRunning())
    Create();
}

void CLibraryChanges::ItemsChanged(const std::string& backend,
                                   const std::vector<MEDIA::ItemReference>& items)
{
  Report(backend, [&items](Pending& pending) { AddOnce(pending.changed, items); });
}

void CLibraryChanges::ItemsAdded(const std::string& backend,
                                 const std::vector<MEDIA::ItemReference>& items)
{
  Report(backend, [&items](Pending& pending) { AddOnce(pending.added, items); });
}

void CLibraryChanges::ItemsRemoved(const std::string& backend,
                                   const std::vector<MEDIA::ItemReference>& items)
{
  Report(backend, [&items](Pending& pending) { AddOnce(pending.removed, items); });
}

void CLibraryChanges::ContentChanged(const std::string& backend, const std::string& contentType)
{
  Report(backend, [&contentType](Pending& pending) { pending.contentTypes.insert(contentType); });
}

void CLibraryChanges::Report(const std::string& backend, const std::function<void(Pending&)>& add)
{
  {
    std::unique_lock lock(m_lock);
    add(m_pending[backend]);
  }
  m_reported.Set();
}

void CLibraryChanges::Process()
{
  while (!m_bStop)
  {
    m_reported.Wait();
    // What's reported until the reports pause is handled with it, at the latest after m_delay
    const auto until{std::chrono::steady_clock::now() + m_delay};
    for (auto now{std::chrono::steady_clock::now()}; now < until && !m_bStop;
         now = std::chrono::steady_clock::now())
    {
      const auto left{std::chrono::duration_cast<std::chrono::milliseconds>(until - now)};
      if (!m_reported.Wait(std::min(PAUSE, left)))
        break;
    }
    if (m_bStop)
      break;
    Flush();
  }
}

void CLibraryChanges::Flush()
{
  std::map<std::string, Pending> pending;
  {
    std::unique_lock lock(m_lock);
    pending.swap(m_pending);
  }
  for (const auto& [backend, changes] : pending)
    Handle(backend, changes);
}

bool CLibraryChanges::ListAgain(ILibraryBackend& backend,
                                const MEDIA::MediaType& type,
                                const std::vector<MEDIA::ItemReference>& references,
                                CFileItemList& items) const
{
  if (references.size() == 1)
  {
    const std::shared_ptr<CFileItem> item{m_manager.GetItem(references.front())};
    if (!item)
      return false;
    items.Add(item);
    return true;
  }

  ListRequest request;
  request.kind = Kind{type};
  request.of = type;
  for (const auto& reference : references)
    request.ids.push_back(reference.id);
  return m_manager.ListFrom(backend, request, items);
}

void CLibraryChanges::Handle(const std::string& backendId, const Pending& pending)
{
  namespace LIBRARY = ANNOUNCEMENT::EVENT::LIBRARY;
  const auto backend{m_manager.GetBackend(backendId)};
  if (!backend)
  {
    CLog::LogF(LOGDEBUG, "changes of library backend {}, which is gone", backendId);
    return;
  }

  ClearListingCaches(*backend, pending.contentTypes,
                     {&pending.changed, &pending.added, &pending.removed});

  // Changed items are listed again, a type at a time; what can't be is refreshed, as are the
  // listings of the types holding them, once for all of them
  std::vector<MEDIA::MediaType> refreshed;
  bool everything{false};
  std::map<std::string, std::vector<MEDIA::ItemReference>> changedByType;
  for (const auto& reference : pending.changed)
    changedByType[MEDIA::NameOf(reference.type)].push_back(reference);
  for (const auto& [typeName, references] : changedByType)
  {
    const MEDIA::MediaType type{references.front().type};
    CFileItemList items;
    if (!ListAgain(*backend, type, references, items))
    {
      Add(refreshed, MEDIA::AffectedBy(type));
      continue;
    }
    for (const auto& item : items)
    {
      const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(*item)};
      // An item keeps a path its backend gives it
      if (!reference || reference->backend != backendId ||
          (item->GetPath().empty() && !SetIdentityPath(*item, *reference)))
        continue;
      m_announce(ANNOUNCEMENT::LibraryBackendEvent{
          LIBRARY::Update{.item = item, .affected = {reference->type}}});
      Add(refreshed, HoldingAffected(reference->type));
    }
  }

  // Added and removed items make one refresh of what they affect
  for (const auto& reference : pending.added)
    Add(refreshed, MEDIA::AffectedByAddingOrRemoving(reference.type));
  for (const auto& reference : pending.removed)
    Add(refreshed, MEDIA::AffectedByAddingOrRemoving(reference.type));
  for (const auto& contentType : pending.contentTypes)
  {
    if (const auto types{TypesOf(contentType)})
      Add(refreshed, *types);
    else
      everything = true;
  }
  if (everything)
    m_announce(ANNOUNCEMENT::LibraryBackendEvent{LIBRARY::Refresh{.backend = backendId}});
  else if (!refreshed.empty())
    m_announce(ANNOUNCEMENT::LibraryBackendEvent{
        LIBRARY::Refresh{.backend = backendId, .affected = refreshed}});

  if (!pending.added.empty() || !pending.removed.empty() || !pending.contentTypes.empty())
  {
    backend->LearnContent();
    m_manager.NotifyBackendChanged();
  }
}

} // namespace KODI::LIBRARIES

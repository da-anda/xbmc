/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "AddonBackend.h"

#include "FileItem.h"
#include "FileItemList.h"
#include "library/LibraryVariants.h"
#include "library/MediaPath.h"
#include "media/LibraryItemReference.h"
#include "utils/StringUtils.h"
#include "utils/Variant.h"

#include <algorithm>
#include <array>
#include <mutex>

namespace KODI::LIBRARIES
{
namespace
{
constexpr const char* CAPABILITIES_PROPERTY{"library.capabilities"};

//! Whether a capability the add-on declares applies to an item, as the item names them
bool Applies(const CFileItem& item, MEDIA::Capability capability)
{
  if (!item.HasProperty(CAPABILITIES_PROPERTY))
    return true;
  if (capability == MEDIA::Capability::RESUME)
    capability = MEDIA::Capability::PLAY_STATE;
  const std::vector<std::string> names{
      StringUtils::Split(item.GetProperty(CAPABILITIES_PROPERTY).asString(), ' ')};
  return std::ranges::any_of(names, [capability](const std::string& name)
                             { return MEDIA::CapabilityFromName(name) == capability; });
}

//! Whether the video info dialog and "Manage" menu handle items of an item's type
bool IsManagedAsVideo(const CFileItem& item)
{
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  if (!reference)
    return false;
  using enum MEDIA::TYPE;
  switch (reference->type)
  {
    case MOVIE:
    case TV_SHOW:
    case SEASON:
    case EPISODE:
    case MUSIC_VIDEO:
    case VIDEO_COLLECTION:
      return true;
    default:
      return false;
  }
}

//! Whether the info dialogs let the user choose the art of items of an item's type
bool HasChoosableArt(const CFileItem& item)
{
  if (IsManagedAsVideo(item))
    return true;
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  using enum MEDIA::TYPE;
  return reference &&
         (reference->type == PERSON || reference->type == ALBUM || reference->type == SONG);
}

//! Whether items of an item's type have a user rating
bool IsRated(const CFileItem& item)
{
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  if (!reference)
    return false;
  using enum MEDIA::TYPE;
  switch (reference->type)
  {
    case MOVIE:
    case TV_SHOW:
    case SEASON:
    case EPISODE:
    case MUSIC_VIDEO:
    case ALBUM:
    case SONG:
    case CUSTOM:
      return true;
    default:
      return false;
  }
}

//! How a backend is asked whether it has a kind of content: for one item of it
struct ContentRequest
{
  Content content;
  MEDIA::TYPE kind;
  MEDIA::TYPE of;
};

// Singles, compilations and box sets would need a query each; they stay unknown
constexpr std::array CONTENT_REQUESTS{
    ContentRequest{Content::MOVIES, MEDIA::TYPE::MOVIE, MEDIA::TYPE::MOVIE},
    ContentRequest{Content::MOVIE_SETS, MEDIA::TYPE::VIDEO_COLLECTION, MEDIA::TYPE::MOVIE},
    ContentRequest{Content::TV_SHOWS, MEDIA::TYPE::TV_SHOW, MEDIA::TYPE::TV_SHOW},
    ContentRequest{Content::MUSIC_VIDEOS, MEDIA::TYPE::MUSIC_VIDEO, MEDIA::TYPE::MUSIC_VIDEO},
    ContentRequest{Content::SONGS, MEDIA::TYPE::SONG, MEDIA::TYPE::SONG},
};
} // namespace

CAddonBackend::CAddonBackend(const std::string& addonId,
                             const std::string& instance,
                             std::string name,
                             std::string icon,
                             std::vector<std::string> contentTypes,
                             std::set<MEDIA::Capability> stored,
                             ArtOptions artOptions)
  : m_id(addonId + "/" + instance),
    m_name(std::move(name)),
    m_icon(std::move(icon)),
    m_contentTypes(std::move(contentTypes)),
    m_stored(std::move(stored)),
    m_artOptions(artOptions)
{
}

void CAddonBackend::SetCapabilities(CFileItem& item, const std::vector<std::string>& capabilities)
{
  item.SetProperty(CAPABILITIES_PROPERTY, StringUtils::Join(capabilities, " "));
}

bool CAddonBackend::Can(const CFileItem& item, MEDIA::Capability capability) const
{
  if (item.IsDeleted())
    return false;
  // A folder is marked through its items
  switch (capability)
  {
    case MEDIA::Capability::PLAY_STATE:
      return Stores(capability) && Applies(item, capability);
    case MEDIA::Capability::RESUME:
      return Stores(capability) && !item.IsFolder() && Applies(item, capability);
    case MEDIA::Capability::USER_RATING:
      return Stores(capability) && IsRated(item) && Applies(item, capability);
    case MEDIA::Capability::CHOOSE_ART:
      return Stores(capability) && HasChoosableArt(item) && Applies(item, capability);
    case MEDIA::Capability::REFRESH:
      return Stores(capability) && Applies(item, capability);
    case MEDIA::Capability::EDIT_DETAILS:
    case MEDIA::Capability::DELETE:
      return Stores(capability) && IsManagedAsVideo(item) && Applies(item, capability);
    case MEDIA::Capability::VERSIONS_LIST:
      return HasVariants(item);
    default:
      return false;
  }
}

bool CAddonBackend::Stores(MEDIA::Capability capability) const
{
  // "playstate" covers the play count, last played date and resume point
  if (capability == MEDIA::Capability::RESUME)
    capability = MEDIA::Capability::PLAY_STATE;
  return m_stored.contains(capability);
}

bool CAddonBackend::UpdateItem(const MEDIA::ItemReference& reference, const ItemChanges& changes)
{
  if ((changes.HasPlayState() && !Stores(MEDIA::Capability::PLAY_STATE)) ||
      (changes.userRating && !Stores(MEDIA::Capability::USER_RATING)) ||
      (!changes.art.empty() && !Stores(MEDIA::Capability::CHOOSE_ART)) ||
      std::ranges::any_of(changes.art, [this](const auto& art)
                          { return art.second.isFile && !m_artOptions.upload; }) ||
      ((changes.title || changes.sortTitle) && !Stores(MEDIA::Capability::EDIT_DETAILS)))
    return false;

  std::shared_ptr<IAddonBackendConnection> connection;
  {
    std::unique_lock lock(m_lock);
    connection = m_connection;
  }
  return connection && connection->Update(m_id, reference, changes);
}

std::vector<PlaybackOption> CAddonBackend::ResolveSource(const MEDIA::ItemReference& reference,
                                                         const std::string& sourceId)
{
  std::shared_ptr<IAddonBackendConnection> connection;
  {
    std::unique_lock lock(m_lock);
    connection = m_connection;
  }
  if (!connection)
    return {};
  return connection->ResolveSource(m_id, reference, sourceId);
}

std::optional<Access> CAddonBackend::GetAccess()
{
  std::shared_ptr<IAddonBackendConnection> connection;
  {
    std::unique_lock lock(m_lock);
    connection = m_connection;
  }
  return connection ? connection->DescribeAccess(m_id) : std::nullopt;
}

bool CAddonBackend::RefreshItem(const MEDIA::ItemReference& reference)
{
  if (!Stores(MEDIA::Capability::REFRESH))
    return false;
  std::shared_ptr<IAddonBackendConnection> connection;
  {
    std::unique_lock lock(m_lock);
    connection = m_connection;
  }
  return connection && connection->Refresh(m_id, reference);
}

bool CAddonBackend::RemoveItem(const MEDIA::ItemReference& reference)
{
  if (!Stores(MEDIA::Capability::DELETE))
    return false;
  std::shared_ptr<IAddonBackendConnection> connection;
  {
    std::unique_lock lock(m_lock);
    connection = m_connection;
  }
  return connection && connection->Remove(m_id, reference);
}

std::vector<std::string> CAddonBackend::GetArtTypes(const MEDIA::ItemReference& reference)
{
  if (!Stores(MEDIA::Capability::CHOOSE_ART))
    return {};
  std::shared_ptr<IAddonBackendConnection> connection;
  {
    std::unique_lock lock(m_lock);
    connection = m_connection;
  }
  return connection ? connection->ListArtTypes(m_id, reference) : std::vector<std::string>{};
}

ArtOptions CAddonBackend::GetArtOptions(const MEDIA::ItemReference& reference,
                                        const std::string& artType) const
{
  return Stores(MEDIA::Capability::CHOOSE_ART) ? m_artOptions : ArtOptions{};
}

bool CAddonBackend::GetArtChoices(const MEDIA::ItemReference& reference,
                                  const std::string& artType,
                                  const std::string& folder,
                                  CFileItemList& choices)
{
  if (!Stores(MEDIA::Capability::CHOOSE_ART))
    return false;
  std::shared_ptr<IAddonBackendConnection> connection;
  {
    std::unique_lock lock(m_lock);
    connection = m_connection;
  }
  return connection && connection->ListArt(m_id, reference, artType, folder, choices);
}

bool CAddonBackend::List(const ListRequest& request, CFileItemList& items)
{
  std::shared_ptr<IAddonBackendConnection> connection;
  {
    std::unique_lock lock(m_lock);
    connection = m_connection;
  }
  return connection && connection->List(m_id, request, items);
}

std::shared_ptr<CFileItem> CAddonBackend::GetItem(const MEDIA::ItemReference& reference,
                                                  const std::set<Detail>& details)
{
  std::shared_ptr<IAddonBackendConnection> connection;
  {
    std::unique_lock lock(m_lock);
    connection = m_connection;
  }
  return connection ? connection->GetItem(m_id, reference, details) : nullptr;
}

std::optional<bool> CAddonBackend::HasContent(Content content)
{
  std::unique_lock lock(m_lock);
  const auto it{m_content.find(content)};
  if (it == m_content.end())
    return std::nullopt;
  return it->second;
}

void CAddonBackend::Connect(std::shared_ptr<IAddonBackendConnection> connection)
{
  std::unique_lock lock(m_lock);
  m_connection = std::move(connection);
  m_online = true;
  m_content.clear();
}

bool CAddonBackend::IsAvailable() const
{
  std::unique_lock lock(m_lock);
  return m_connection && m_online;
}

bool CAddonBackend::SetOnline(bool online)
{
  std::unique_lock lock(m_lock);
  if (m_online == online)
    return false;
  m_online = online;
  return true;
}

void CAddonBackend::LearnContent()
{
  std::shared_ptr<IAddonBackendConnection> connection;
  {
    std::unique_lock lock(m_lock);
    connection = m_connection;
  }
  if (!connection)
    return;

  std::map<Content, bool> content;
  for (const auto& asked : CONTENT_REQUESTS)
  {
    if (!Serves(CMediaPath::SectionOf(asked.of)))
      continue;
    ListRequest request;
    request.kind = Kind{asked.kind};
    request.of = asked.of;
    request.sorting.limitEnd = 1;
    CFileItemList items;
    if (connection->List(m_id, request, items))
      content[asked.content] = !items.IsEmpty();
  }

  std::unique_lock lock(m_lock);
  // Answers of a connection that went away are no longer the add-on's
  if (m_connection == connection)
    m_content = std::move(content);
}

} // namespace KODI::LIBRARIES

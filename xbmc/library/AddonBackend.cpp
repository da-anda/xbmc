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
    capability = MEDIA::Capability::PROGRESS;
  const std::vector<std::string> names{
      StringUtils::Split(item.GetProperty(CAPABILITIES_PROPERTY).asString(), ' ')};
  return std::ranges::any_of(names, [capability](const std::string& name)
                             { return MEDIA::CapabilityFromName(name) == capability; });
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
                             ArtOptions artOptions,
                             std::vector<MEDIA::MediaType> holders)
  : m_id(addonId + "/" + instance),
    m_name(std::move(name)),
    m_icon(std::move(icon)),
    m_contentTypes(std::move(contentTypes)),
    m_stored(std::move(stored)),
    m_artOptions(artOptions),
    m_holders(std::move(holders))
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
  // Only items that play resume
  if (capability == MEDIA::Capability::RESUME && item.IsFolder())
    return false;
  return Stores(capability) && Applies(item, capability);
}

bool CAddonBackend::Stores(MEDIA::Capability capability) const
{
  // "progress" covers the play count, last played date and resume point
  if (capability == MEDIA::Capability::RESUME)
    capability = MEDIA::Capability::PROGRESS;
  return m_stored.contains(capability);
}

bool CAddonBackend::HandlesAsWhole(MEDIA::Capability capability,
                                   const MEDIA::MediaType& holder) const
{
  return capability == MEDIA::Capability::PROGRESS && Stores(capability) &&
         std::ranges::find(m_holders, holder) != m_holders.end();
}

bool CAddonBackend::UpdateItem(const MEDIA::ItemReference& reference, const ItemChanges& changes)
{
  if ((changes.HasPlayState() && !Stores(MEDIA::Capability::PROGRESS)) ||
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
  m_contentKnown = false;
}

bool CAddonBackend::IsAvailable() const
{
  std::unique_lock lock(m_lock);
  return m_connection && m_online && m_contentKnown;
}

bool CAddonBackend::MarkContentKnown(const IAddonBackendConnection* connection)
{
  std::unique_lock lock(m_lock);
  if (!m_connection || m_connection.get() != connection || m_contentKnown)
    return false;
  m_contentKnown = true;
  return true;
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

std::map<std::string, bool, std::less<>> CAddonBackend::GetContent() const
{
  std::map<std::string, bool, std::less<>> content;
  std::unique_lock lock(m_lock);
  for (const auto& asked : CONTENT_REQUESTS)
  {
    if (const auto it{m_content.find(asked.content)}; it != m_content.end())
      content.emplace(MEDIA::NameOf(asked.kind), it->second);
  }
  return content;
}

void CAddonBackend::SetContent(const std::map<std::string, bool, std::less<>>& content)
{
  std::map<Content, bool> known;
  for (const auto& asked : CONTENT_REQUESTS)
  {
    const auto it{content.find(MEDIA::NameOf(asked.kind))};
    if (it != content.end() && Serves(CMediaPath::SectionOf(asked.of)))
      known[asked.content] = it->second;
  }
  std::unique_lock lock(m_lock);
  m_content = std::move(known);
}

} // namespace KODI::LIBRARIES

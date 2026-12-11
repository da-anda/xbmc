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

#include <algorithm>
#include <array>
#include <mutex>

namespace KODI::LIBRARIES
{
namespace
{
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
                             std::set<MEDIA::Capability> stored)
  : m_id(addonId + "/" + instance),
    m_name(std::move(name)),
    m_icon(std::move(icon)),
    m_contentTypes(std::move(contentTypes)),
    m_stored(std::move(stored))
{
}

bool CAddonBackend::Can(const CFileItem& item, MEDIA::Capability capability) const
{
  if (item.IsDeleted())
    return false;
  // A folder is marked through its items
  switch (capability)
  {
    case MEDIA::Capability::PLAY_STATE:
      return Stores(capability);
    case MEDIA::Capability::RESUME:
      return Stores(capability) && !item.IsFolder();
    default:
      return false;
  }
}

bool CAddonBackend::Stores(MEDIA::Capability capability) const
{
  // "playstate" covers the play count, last played date and resume point
  switch (capability)
  {
    case MEDIA::Capability::PLAY_STATE:
    case MEDIA::Capability::RESUME:
      return m_stored.contains(MEDIA::Capability::PLAY_STATE);
    default:
      return false;
  }
}

bool CAddonBackend::UpdateItem(const MEDIA::ItemReference& reference, const ItemChanges& changes)
{
  std::shared_ptr<IAddonBackendConnection> connection;
  {
    std::unique_lock lock(m_lock);
    connection = m_connection;
  }
  return connection && connection->Update(m_id, reference, changes);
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

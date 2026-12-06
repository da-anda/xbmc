/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "LibraryManager.h"

#include "FileItemList.h"
#include "library/AddonBackends.h"
#include "library/ILibraryBackend.h"
#include "utils/log.h"

#include <algorithm>
#include <mutex>

namespace KODI::LIBRARIES
{

CLibraryManager::CLibraryManager() = default;

CLibraryManager::~CLibraryManager() = default;

void CLibraryManager::Register(const std::shared_ptr<ILibraryBackend>& backend)
{
  std::unique_lock lock(m_lock);
  std::erase_if(m_backends,
                [&backend](const auto& known) { return known->GetId() == backend->GetId(); });
  m_backends.push_back(backend);
  CLog::Log(LOGINFO, "Library backend {} ({}) registered", backend->GetId(), backend->GetName());
}

void CLibraryManager::Unregister(std::string_view id)
{
  std::unique_lock lock(m_lock);
  if (std::erase_if(m_backends, [id](const auto& known) { return known->GetId() == id; }) > 0)
    CLog::Log(LOGINFO, "Library backend {} unregistered", id);
}

void CLibraryManager::StartAddonBackends(ADDON::CAddonMgr& addonMgr)
{
  m_addonBackends = std::make_unique<CAddonBackends>(addonMgr, *this);
  m_addonBackends->Start();
}

void CLibraryManager::StopAddonBackends()
{
  m_addonBackends.reset();
}

bool CLibraryManager::ConnectAddonBackend(const std::string& addonId,
                                          const std::string& instanceId,
                                          std::shared_ptr<IAddonBackendConnection> connection)
{
  return m_addonBackends && m_addonBackends->Connect(addonId, instanceId, std::move(connection));
}

void CLibraryManager::DisconnectAddonBackend(const std::string& addonId,
                                             const IAddonBackendConnection& connection)
{
  if (m_addonBackends)
    m_addonBackends->Disconnect(addonId, connection);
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

bool CLibraryManager::List(const ListRequest& request, CFileItemList& items) const
{
  // Every backend lists the first items up to the page's end; the page is cut from the merge
  ListRequest each{request};
  each.sorting.limitStart = 0;

  int answered{0};
  CFileItemList merged;
  for (const auto& backend : GetBackends())
  {
    CFileItemList backendItems;
    if (backend->List(each, backendItems))
    {
      merged.Append(backendItems);
      ++answered;
    }
  }

  if (answered > 1)
  {
    SortDescription order{request.sorting};
    order.limitStart = 0;
    order.limitEnd = -1;
    merged.Sort(order);
  }
  const int start{std::max(request.sorting.limitStart, 0)};
  const int end{request.sorting.limitEnd >= 0 ? std::min(request.sorting.limitEnd, merged.Size())
                                              : merged.Size()};
  for (int i = start; i < end; ++i)
    items.Add(merged[i]);
  return answered > 0;
}

std::shared_ptr<CFileItem> CLibraryManager::GetItem(const MEDIA::ItemReference& reference,
                                                    const std::set<Detail>& details) const
{
  const std::shared_ptr<ILibraryBackend> backend{GetBackend(reference.backend)};
  return backend ? backend->GetItem(reference, details) : nullptr;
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

std::optional<int> CLibraryManager::CountArtistsInRole(const std::string& role) const
{
  std::optional<int> result;
  for (const auto& backend : GetBackends())
  {
    if (const std::optional<int> count{backend->CountArtistsInRole(role)})
      result = result.value_or(0) + *count;
  }
  return result;
}

} // namespace KODI::LIBRARIES

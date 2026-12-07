/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "AddonBackend.h"

#include "FileItemList.h"

#include <mutex>

namespace KODI::LIBRARIES
{

CAddonBackend::CAddonBackend(const std::string& addonId,
                             const std::string& instance,
                             std::string name,
                             std::string icon,
                             std::vector<std::string> contentTypes)
  : m_id(addonId + "/" + instance),
    m_name(std::move(name)),
    m_icon(std::move(icon)),
    m_contentTypes(std::move(contentTypes))
{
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

void CAddonBackend::Connect(std::shared_ptr<IAddonBackendConnection> connection)
{
  std::unique_lock lock(m_lock);
  m_connection = std::move(connection);
}

} // namespace KODI::LIBRARIES

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "LibraryManager.h"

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

std::vector<std::shared_ptr<ILibraryBackend>> CLibraryManager::GetBackends() const
{
  std::unique_lock lock(m_lock);
  return m_backends;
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

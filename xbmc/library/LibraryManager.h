/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "library/ILibraryBackend.h"
#include "threads/CriticalSection.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace KODI::LIBRARIES
{

/*!
 * \brief Knows the library backends and asks them on behalf of the rest of Kodi.
 */
class CLibraryManager
{
public:
  CLibraryManager();
  ~CLibraryManager();

  /*!
   * \brief Adds a backend, replacing one with the same id.
   */
  void Register(const std::shared_ptr<ILibraryBackend>& backend);

  std::vector<std::shared_ptr<ILibraryBackend>> GetBackends() const;

  /*!
   * \brief Whether any backend has content of a kind.
   * \return nullopt if no backend could tell
   */
  std::optional<bool> HasContent(Content content) const;

  //! \brief How many music artists every backend has with a role. Nullopt if none could tell.
  std::optional<int> CountArtistsInRole(const std::string& role) const;

private:
  mutable CCriticalSection m_lock;
  std::vector<std::shared_ptr<ILibraryBackend>> m_backends;
};

} // namespace KODI::LIBRARIES

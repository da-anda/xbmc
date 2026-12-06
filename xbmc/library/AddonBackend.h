/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "library/ILibraryBackend.h"

#include <string>
#include <vector>

namespace KODI::LIBRARIES
{

/*!
 * \brief The library backend of a library backend add-on (kodi.library.backend). Its id is
 * "<add-on id>/<instance>".
 */
class CAddonBackend : public ILibraryBackend
{
public:
  CAddonBackend(const std::string& addonId,
                const std::string& instance,
                std::string name,
                std::vector<std::string> contentTypes);

  const std::string& GetId() const override { return m_id; }
  std::string GetName() const override { return m_name; }
  std::vector<std::string> GetContentTypes() const override { return m_contentTypes; }
  //! \brief None: the add-on doesn't serve its library yet.
  std::shared_ptr<CFileItem> GetItem(const MEDIA::ItemReference& reference,
                                     const std::set<Detail>& details) override
  {
    return nullptr;
  }

private:
  std::string m_id;
  std::string m_name;
  std::vector<std::string> m_contentTypes;
};

} // namespace KODI::LIBRARIES

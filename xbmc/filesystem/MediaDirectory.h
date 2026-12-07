/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "IDirectory.h"

#include <string>
#include <string_view>

namespace XFILE
{
/*!
 * \brief media://, the libraries of the library backends.
 * \sa KODI::LIBRARIES::CMediaPath
 */
class CMediaDirectory : public IDirectory
{
public:
  bool GetDirectory(const CURL& url, CFileItemList& items) override;
  bool AllowAll() const override { return true; }
  CacheType GetCacheType(const CURL& url) const override { return CacheType::NEVER; }

  //! \brief The label of a section ("movies") or a section's node ("genres"); the name if unknown.
  static std::string LabelOf(std::string_view name);
};
} // namespace XFILE

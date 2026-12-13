/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "IDirectory.h"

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
};
} // namespace XFILE

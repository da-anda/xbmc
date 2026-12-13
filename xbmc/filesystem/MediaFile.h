/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "IFile.h"

#include <memory>

namespace XFILE
{
/*!
 * \brief The images of media:// that a library backend gives relative to its server
 * (media://backends/<provider>/<instance>/art/<relative path>). They are read from the server
 * as the backend's access description says, which Kodi keeps in memory only.
 * \sa KODI::LIBRARIES::CLibraryManager::GetAccess()
 */
class CMediaFile : public IFile
{
public:
  bool Open(const CURL& url) override;
  bool Exists(const CURL& url) override;
  int Stat(const CURL& url, struct __stat64* buffer) override;
  ssize_t Read(void* bufPtr, size_t bufSize) override;
  int64_t Seek(int64_t iFilePosition, int iWhence = SEEK_SET) override;
  void Close() override;
  int64_t GetPosition() override;
  int64_t GetLength() override;
  const std::string GetProperty(XFILE::FileProperty type,
                                const std::string& name = "") const override;

private:
  std::unique_ptr<IFile> m_file;
};
} // namespace XFILE

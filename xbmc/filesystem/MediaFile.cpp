/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "MediaFile.h"

#include "FileFactory.h"
#include "ServiceBroker.h"
#include "URL.h"
#include "library/LibraryManager.h"
#include "library/MediaPath.h"
#include "utils/StringUtils.h"

#include <optional>
#include <utility>
#include <vector>

using namespace XFILE;
using namespace KODI;

namespace
{
//! Whether the server refused the request for what was asked with: HTTP 401 or 403
bool Refused(const IFile& file)
{
  const std::vector<std::string> status{
      StringUtils::Split(file.GetProperty(FileProperty::RESPONSE_PROTOCOL), ' ')};
  return status.size() > 1 && (status[1] == "401" || status[1] == "403");
}

//! The file of an image on its backend's server, opened; null if it can't be
std::unique_ptr<IFile> OpenOnServer(const CURL& url)
{
  const auto art{LIBRARIES::CMediaPath::SplitArtPath(url.Get())};
  if (!art)
    return nullptr;
  const auto& [backend, relativePath] = *art;
  const LIBRARIES::CLibraryManager& manager{CServiceBroker::GetLibraryManager()};
  const std::optional<LIBRARIES::Access> access{manager.GetAccess(backend)};
  if (!access)
    return nullptr;

  const CURL target{LIBRARIES::CLibraryManager::ArtUrlOf(*access, relativePath)};
  std::unique_ptr<IFile> file{CFileFactory::CreateLoader(target)};
  if (file && file->Open(target))
    return file;
  if (!file || !Refused(*file))
    return nullptr;

  // A token may have run out: the backend is asked again, once
  const std::optional<LIBRARIES::Access> renewed{manager.RenewAccess(backend, *access)};
  if (!renewed || *renewed == *access)
    return nullptr;
  const CURL retry{LIBRARIES::CLibraryManager::ArtUrlOf(*renewed, relativePath)};
  file.reset(CFileFactory::CreateLoader(retry));
  return file && file->Open(retry) ? std::move(file) : nullptr;
}
} // namespace

bool CMediaFile::Open(const CURL& url)
{
  m_file = OpenOnServer(url);
  return m_file != nullptr;
}

bool CMediaFile::Exists(const CURL& url)
{
  return OpenOnServer(url) != nullptr;
}

int CMediaFile::Stat(const CURL& url, struct __stat64* buffer)
{
  std::unique_ptr<IFile> file{OpenOnServer(url)};
  if (!file)
    return -1;
  if (buffer)
  {
    *buffer = {};
    buffer->st_size = file->GetLength();
    buffer->st_mode = _S_IFREG;
  }
  return 0;
}

ssize_t CMediaFile::Read(void* bufPtr, size_t bufSize)
{
  return m_file ? m_file->Read(bufPtr, bufSize) : -1;
}

int64_t CMediaFile::Seek(int64_t iFilePosition, int iWhence)
{
  return m_file ? m_file->Seek(iFilePosition, iWhence) : -1;
}

void CMediaFile::Close()
{
  if (m_file)
    m_file->Close();
  m_file.reset();
}

int64_t CMediaFile::GetPosition()
{
  return m_file ? m_file->GetPosition() : -1;
}

int64_t CMediaFile::GetLength()
{
  return m_file ? m_file->GetLength() : -1;
}

const std::string CMediaFile::GetProperty(XFILE::FileProperty type, const std::string& name) const
{
  return m_file ? m_file->GetProperty(type, name) : "";
}

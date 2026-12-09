/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "ListingCache.h"

#include "FileItem.h"
#include "FileItemList.h"
#include "URL.h"
#include "filesystem/Directory.h"
#include "filesystem/File.h"
#include "library/MediaPath.h"
#include "media/MediaType.h"
#include "utils/StringUtils.h"
#include "utils/URIUtils.h"

#include <algorithm>
#include <ctime>
#include <optional>

namespace KODI::LIBRARIES::LISTING_CACHE
{
namespace
{
constexpr const char* CACHE_PATH{"special://temp/archive_cache/"};
constexpr const char* LIBRARY_PREFIX{"lib-"};
constexpr const char* MIXED_PREFIX{"lib-mixed-"};
//! Smart playlists are cached under this prefix (CFileItemList::GetDiscFileCache())
constexpr const char* SMART_PLAYLIST_PREFIX{"sp-"};

std::string PrefixOf(MediaGroup group)
{
  switch (group)
  {
    case MediaGroup::VIDEO:
      return "lib-video-";
    case MediaGroup::AUDIO:
      return "lib-audio-";
  }
  return MIXED_PREFIX;
}

std::optional<MediaGroup> GroupOfMediaPath(const std::string& path)
{
  const std::optional<CMediaPath> mediaPath{CMediaPath::Parse(path)};
  if (!mediaPath)
    return std::nullopt;
  if (!mediaPath->GetSection().empty())
    return CMediaPath::GroupOf(mediaPath->GetSection());
  // An item's children, or its art choices
  if (!mediaPath->GetType().empty())
    return CMediaPath::GroupOf(
        CMediaPath::SectionOf(MEDIA::MediaTypeFromName(mediaPath->GetType())));
  return std::nullopt;
}

std::optional<MediaGroup> GroupOfLibraryPath(const std::string& path)
{
  const std::string section{CURL(path).GetHostName()};
  if (section == "video")
    return MediaGroup::VIDEO;
  if (section == "music")
    return MediaGroup::AUDIO;
  return std::nullopt;
}
} // unnamed namespace

std::string PrefixOf(const std::string& path)
{
  std::optional<MediaGroup> group;
  if (URIUtils::IsProtocol(path, "media"))
    group = GroupOfMediaPath(path);
  else if (URIUtils::IsProtocol(path, "library"))
    group = GroupOfLibraryPath(path);
  else
    return {};
  return group ? PrefixOf(*group) : MIXED_PREFIX;
}

bool IsExpired(const std::string& cacheFile)
{
  if (!StringUtils::StartsWith(URIUtils::GetFileName(cacheFile), LIBRARY_PREFIX))
    return false;
  struct __stat64 buffer{};
  if (XFILE::CFile::Stat(cacheFile, &buffer) != 0)
    return false;
  const auto age{std::chrono::seconds{std::time(nullptr) - buffer.st_mtime}};
  return age >= LIFETIME;
}

std::set<MediaGroup> GroupsOf(const std::vector<std::string>& contentTypes)
{
  std::set<MediaGroup> groups;
  for (const auto& contentType : contentTypes)
  {
    if (const std::optional<MediaGroup> group{CMediaPath::GroupOf(contentType)})
      groups.insert(*group);
    else
      return {MediaGroup::VIDEO, MediaGroup::AUDIO};
  }
  return groups;
}

void Clear(const std::set<MediaGroup>& groups)
{
  std::vector<std::string> prefixes{MIXED_PREFIX, SMART_PLAYLIST_PREFIX};
  for (const MediaGroup group : groups)
    prefixes.push_back(PrefixOf(group));

  CFileItemList files;
  if (!XFILE::CDirectory::GetDirectory(CACHE_PATH, files, ".fi", XFILE::DIR_FLAG_NO_FILE_DIRS))
    return;
  for (const auto& file : files)
  {
    if (file->IsFolder())
      continue;
    const std::string name{URIUtils::GetFileName(file->GetPath())};
    if (std::ranges::any_of(prefixes, [&name](const std::string& prefix)
                            { return StringUtils::StartsWith(name, prefix); }))
      XFILE::CFile::Delete(file->GetPath());
  }
}
} // namespace KODI::LIBRARIES::LISTING_CACHE

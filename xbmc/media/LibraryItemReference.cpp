/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "LibraryItemReference.h"

#include "FileItem.h"
#include "music/tags/MusicInfoTag.h"
#include "video/VideoInfoTag.h"

#include <charconv>

namespace KODI::MEDIA
{
namespace
{
std::optional<ItemReference> LocalReference(TYPE type, int id)
{
  if (id <= 0)
    return std::nullopt;
  return ItemReference{std::string{LocalLibraryOf(type)}, type, std::to_string(id)};
}
} // namespace

std::string_view LocalLibraryOf(TYPE type)
{
  using enum TYPE;
  return type == ARTIST || type == ALBUM || type == SONG ? LOCAL_MUSIC_LIBRARY
                                                         : LOCAL_VIDEO_LIBRARY;
}

std::optional<int> ItemReference::LocalId() const
{
  int id{0};
  if (!IsLocal() ||
      std::from_chars(this->id.data(), this->id.data() + this->id.size(), id).ec != std::errc{})
    return std::nullopt;
  return id;
}

std::optional<ItemReference> ReferenceOf(const CFileItem& item)
{
  if (item.HasVideoInfoTag())
  {
    const CVideoInfoTag& tag{*item.GetVideoInfoTag()};
    // A refreshed library item's path is its file, which may be a plugin path
    if (item.IsPlugin() && item.GetPath() != tag.m_strFileNameAndPath)
      return std::nullopt;
    return LocalReference(tag.GetMediaType(), tag.m_iDbId);
  }
  if (item.HasMusicInfoTag())
  {
    if (item.IsPlugin())
      return std::nullopt;
    const MUSIC_INFO::CMusicInfoTag& tag{*item.GetMusicInfoTag()};
    return LocalReference(tag.GetMediaType(), tag.GetDatabaseId());
  }
  return std::nullopt;
}

} // namespace KODI::MEDIA

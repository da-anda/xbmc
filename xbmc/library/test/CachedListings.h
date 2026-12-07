/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "filesystem/Directory.h"
#include "filesystem/File.h"

#include <string>

namespace KODI::LIBRARIES::TEST
{

//! Cached listings of both groups, which a test then expects cleared or kept
class CCachedListings
{
public:
  CCachedListings()
  {
    XFILE::CDirectory::Create(PATH);
    Write();
  }
  ~CCachedListings() { XFILE::CDirectory::RemoveRecursive(PATH); }

  void Write() const
  {
    for (const char* name : {VIDEO, AUDIO})
    {
      XFILE::CFile file;
      if (file.OpenForWrite(std::string{PATH} + name, true))
        file.Write("x", 1);
    }
  }
  bool HasVideo() const { return XFILE::CFile::Exists(std::string{PATH} + VIDEO); }
  bool HasAudio() const { return XFILE::CFile::Exists(std::string{PATH} + AUDIO); }

private:
  static constexpr const char* PATH{"special://temp/archive_cache/"};
  static constexpr const char* VIDEO{"lib-video-1.fi"};
  static constexpr const char* AUDIO{"lib-audio-2.fi"};
};

} // namespace KODI::LIBRARIES::TEST

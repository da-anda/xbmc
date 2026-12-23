/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "ItemCapabilities.h"

#include "FileItem.h"
#include "ServiceBroker.h"
#include "library/ILibraryBackend.h"
#include "library/LibraryManager.h"
#include "media/MediaType.h"
#include "music/tags/MusicInfoTag.h"
#include "utils/StringUtils.h"
#include "video/VideoDatabase.h"
#include "video/VideoFileItemClassify.h"
#include "video/VideoInfoTag.h"

#include <array>
#include <utility>

namespace KODI::MEDIA
{
namespace
{
constexpr std::array<std::pair<std::string_view, Capability>, 16> NAMES{{
    {"progress", Capability::PROGRESS},
    {"resume", Capability::RESUME},
    {"userrating", Capability::USER_RATING},
    {"editdetails", Capability::EDIT_DETAILS},
    {"chooseart", Capability::CHOOSE_ART},
    {"refresh", Capability::REFRESH},
    {"delete", Capability::DELETE},
    {"sets", Capability::SETS},
    {"tags", Capability::TAGS},
    {"versionslist", Capability::VERSIONS_LIST},
    {"versionsmanage", Capability::VERSIONS_MANAGE},
    {"extraslist", Capability::EXTRAS_LIST},
    {"extrasmanage", Capability::EXTRAS_MANAGE},
    {"relatedlist", Capability::RELATED_LIST},
    {"linktvshow", Capability::LINK_TVSHOW},
    {"scannewcontent", Capability::SCAN_NEW_CONTENT},
}};
} // namespace

std::optional<Capability> CapabilityFromName(std::string_view name)
{
  for (const auto& [capabilityName, capability] : NAMES)
  {
    if (StringUtils::EqualsNoCase(name, capabilityName))
      return capability;
  }
  return {};
}

bool Can(const CFileItem& item, Capability capability)
{
  return CServiceBroker::GetLibraryManager().Can(item, capability);
}

bool Can(const CFileItem& item, Capability capability, bool userCanWrite)
{
  return CServiceBroker::GetLibraryManager().Can(item, capability, userCanWrite);
}

bool CanByPath(const CFileItem& item, Capability capability)
{
  switch (capability)
  {
    case Capability::PROGRESS:
      return !item.IsDeleted() && !(item.IsFolder() && item.IsPlugin());
    case Capability::RESUME:
      return !item.IsDeleted() && !item.IsFolder();
    case Capability::REFRESH:
    {
      if (!item.HasVideoInfoTag())
        return false;
      //! @todo add support to refresh movie version information
      const CVideoInfoTag& tag{*item.GetVideoInfoTag()};
      const TYPE type{tag.GetMediaType()};
      // A version is also listed by its file
      return !VIDEO::IsVideoAssetFile(item) &&
             !(type == TYPE::MOVIE && tag.m_iDbId > 0 && !tag.IsDefaultVideoVersion()) &&
             (type == TYPE::NONE || (IsMedia(type) && type != TYPE::VIDEO_VERSION)) &&
             CVideoDatabase::HasFolderScraper(item);
    }
    case Capability::USER_RATING:
    {
      // A song is rated by its path
      if (item.HasVideoInfoTag() || !item.HasMusicInfoTag())
        return false;
      const TYPE type{item.GetMusicInfoTag()->GetMediaType()};
      return !item.IsPlugin() && (type == TYPE::SONG || (type == TYPE::NONE && !item.IsFolder()));
    }
    default:
      return false;
  }
}

} // namespace KODI::MEDIA

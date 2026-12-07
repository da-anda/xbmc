/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "DatabaseBackend.h"

#include "FileItem.h"
#include "FileItemList.h"
#include "ServiceBroker.h"
#include "library/MediaPath.h"
#include "media/LibraryItemReference.h"
#include "music/Album.h"
#include "music/MusicDatabase.h"
#include "music/MusicDbPaths.h"
#include "resources/LocalizeStrings.h"
#include "resources/ResourcesComponent.h"
#include "utils/StringUtils.h"
#include "video/VideoDatabase.h"

#include <memory>
#include <vector>

namespace KODI::LIBRARIES
{
namespace
{
} // namespace

CDatabaseBackend::CDatabaseBackend(Database database)
  : m_database(database),
    m_id(database == Database::MUSIC ? MEDIA::LOCAL_MUSIC_LIBRARY : MEDIA::LOCAL_VIDEO_LIBRARY)
{
}

const std::string& CDatabaseBackend::GetId() const
{
  return m_id;
}

bool CDatabaseBackend::Keeps(MEDIA::TYPE type) const
{
  return MEDIA::LocalLibraryOf(type) == m_id;
}

std::string CDatabaseBackend::GetName() const
{
  return CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(
      m_database == Database::MUSIC ? 14237 : 14236);
}

std::vector<std::string> CDatabaseBackend::GetContentTypes() const
{
  std::vector<std::string> types;
  for (const std::string_view type : CMediaPath::Sections())
  {
    if ((type == "music") == (m_database == Database::MUSIC))
      types.emplace_back(type);
  }
  return types;
}

bool CDatabaseBackend::List(const ListRequest& request, CFileItemList& items)
{
  if (!Keeps(request.of != MEDIA::TYPE::NONE ? request.of : request.kind.type))
    return false;

  // Its items are reached by their own paths
  if (!request.ids.empty())
    return false;

  using enum MEDIA::TYPE;

  // The items added last are the only listing asked of the databases so far
  const SortDescription& sorting{request.sorting};
  if (sorting.sortBy != SortBy::DATE_ADDED || sorting.sortOrder != SortOrder::DESCENDING ||
      sorting.limitStart != 0)
    return false;

  const unsigned int count{sorting.limitEnd > 0 ? static_cast<unsigned int>(sorting.limitEnd) : 0};
  switch (request.kind.type)
  {
    case MOVIE:
    case EPISODE:
    case MUSIC_VIDEO:
    {
      CVideoDatabase db;
      return db.Open() && db.GetRecentlyAdded(request.kind.type, items, count);
    }
    case SONG:
    {
      CMusicDatabase db;
      return db.Open() && db.GetRecentlyAddedAlbumSongs(MUSIC::DB_PATH::SONGS, items, count);
    }
    case ALBUM:
    {
      CMusicDatabase db;
      std::vector<CAlbum> albums;
      if (!db.Open() || !db.GetRecentlyAddedAlbums(albums, count))
        return false;
      for (const CAlbum& album : albums)
      {
        items.Add(std::make_shared<CFileItem>(
            StringUtils::Format("{}{}/", MUSIC::DB_PATH::ALBUMS, album.idAlbum), album));
      }
      return true;
    }
    default:
      return false;
  }
}

std::shared_ptr<CFileItem> CDatabaseBackend::GetItem(const MEDIA::ItemReference& reference,
                                                     const std::set<Detail>& details)
{
  return nullptr;
}

std::optional<bool> CDatabaseBackend::HasContent(Content content)
{
  const bool video{content == Content::MOVIES || content == Content::MOVIE_SETS ||
                   content == Content::TV_SHOWS || content == Content::MUSIC_VIDEOS};
  if (video != (m_database == Database::VIDEO))
    return std::nullopt;

  switch (content)
  {
    case Content::MOVIES:
    case Content::MOVIE_SETS:
    case Content::TV_SHOWS:
    case Content::MUSIC_VIDEOS:
    {
      CVideoDatabase db;
      if (!db.Open())
        return std::nullopt;
      switch (content)
      {
        case Content::MOVIES:
          return db.HasContent(VideoDbContentType::MOVIES);
        case Content::MOVIE_SETS:
          return db.HasSets();
        case Content::TV_SHOWS:
          return db.HasContent(VideoDbContentType::TVSHOWS);
        default:
          return db.HasContent(VideoDbContentType::MUSICVIDEOS);
      }
    }
    default:
      break;
  }

  CMusicDatabase db;
  if (!db.Open())
    return std::nullopt;
  switch (content)
  {
    case Content::SONGS:
      return db.GetSongsCount() > 0;
    case Content::SINGLES:
      return db.GetSinglesCount() > 0;
    case Content::COMPILATIONS:
      return db.GetCompilationAlbumsCount() > 0;
    case Content::BOXSETS:
      return db.GetBoxsetsCount() > 0;
    default:
      return std::nullopt;
  }
}

std::optional<int> CDatabaseBackend::CountArtistsInRole(const std::string& role)
{
  if (m_database != Database::MUSIC)
    return std::nullopt;
  CMusicDatabase db;
  if (!db.Open())
    return std::nullopt;
  return db.GetArtistCountForRole(role);
}

} // namespace KODI::LIBRARIES

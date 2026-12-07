/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "DatabaseBackend.h"

#include "DbUrl.h"
#include "FileItem.h"
#include "FileItemList.h"
#include "ServiceBroker.h"
#include "library/MediaPath.h"
#include "media/LibraryItemReference.h"
#include "media/LibraryQuery.h"
#include "media/LibraryQueryDatabase.h"
#include "music/Album.h"
#include "music/MusicDatabase.h"
#include "music/MusicDbPaths.h"
#include "resources/LocalizeStrings.h"
#include "resources/ResourcesComponent.h"
#include "utils/StringUtils.h"
#include "video/VideoDatabase.h"
#include "video/VideoInfoTag.h"

#include <memory>
#include <vector>

namespace KODI::LIBRARIES
{
namespace
{
//! The group a listing of a kind of item is, or NONE for the items themselves
std::optional<MEDIA::LIBRARY_QUERY::GROUP> GroupOf(const Kind& kind, MEDIA::TYPE of)
{
  using MEDIA::LIBRARY_QUERY::GROUP;
  using enum MEDIA::TYPE;
  switch (kind.facet)
  {
    case Facet::YEAR:
      return GROUP::YEAR;
    case Facet::PERSON:
      if (kind.role == ROLE::DIRECTOR)
        return GROUP::DIRECTOR;
      if (kind.role == ROLE::WRITER)
        return GROUP::WRITER;
      if (kind.role == ROLE::ACTOR || kind.role == ROLE::ARTIST)
        return GROUP::PERFORMER;
      return std::nullopt;
    default:
      break;
  }
  if (kind.type == of)
    return GROUP::NONE;
  switch (kind.type)
  {
    case GENRE:
      return GROUP::GENRE;
    case STUDIO:
      return GROUP::STUDIO;
    case COUNTRY:
      return GROUP::COUNTRY;
    case TAG:
      return GROUP::TAG;
    case VIDEO_COLLECTION:
      return GROUP::SET;
    case ALBUM:
      return GROUP::ALBUM;
    default:
      return std::nullopt;
  }
}

/*!
 * The items added last, listed by the databases' own queries.
 * \return nullopt for a request that isn't for them
 */
std::optional<bool> ListAddedLast(const ListRequest& request, CFileItemList& items)
{
  using enum MEDIA::TYPE;

  const SortDescription& sorting{request.sorting};
  if (sorting.sortBy != SortBy::DATE_ADDED || sorting.sortOrder != SortOrder::DESCENDING ||
      sorting.limitStart != 0 || request.parent || request.query ||
      request.kind.facet != Facet::NONE)
    return std::nullopt;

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
      return std::nullopt;
  }
}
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

std::optional<std::string> CDatabaseBackend::PathOf(const ListRequest& request)
{
  // The children of a local item are reached by its own path
  if (request.parent)
    return std::nullopt;

  const std::optional<MEDIA::LIBRARY_QUERY::GROUP> group{GroupOf(request.kind, request.of)};
  const std::optional<MEDIA::LIBRARY_QUERY::TYPE> type{MEDIA::LIBRARY_QUERY::TypeOf(request.of)};
  if (!group || !type)
    return std::nullopt;
  const MEDIA::LIBRARY_QUERY::Source source{MEDIA::LIBRARY_QUERY::SourcesOf(*type).front()};
  const std::optional<std::string_view> listing{MEDIA::LIBRARY_QUERY::ListingPath(source, *group)};
  if (!listing)
    return std::nullopt;

  const std::unique_ptr<CDbUrl> url{MEDIA::LIBRARY_QUERY::UrlOf(source.section)};
  if (!url || !url->FromString(std::string{*listing}))
    return std::nullopt;
  if (request.query && !request.query->IsEmpty(false))
  {
    std::string json;
    if (!request.query->SaveAsJson(json, true))
      return std::nullopt;
    url->AddOption("xsp", json);
  }
  return url->ToString();
}

bool CDatabaseBackend::List(const ListRequest& request, CFileItemList& items)
{
  if (!Keeps(request.of != MEDIA::TYPE::NONE ? request.of : request.kind.type))
    return false;

  // Its items are reached by their own paths
  if (!request.ids.empty())
    return false;

  if (const std::optional<bool> listed{ListAddedLast(request, items)})
    return *listed;

  const std::optional<std::string> path{PathOf(request)};
  if (!path)
    return false;
  const MEDIA::LIBRARY_QUERY::Source source{
      MEDIA::LIBRARY_QUERY::SourcesOf(*MEDIA::LIBRARY_QUERY::TypeOf(request.of)).front()};
  return MEDIA::LIBRARY_QUERY::ListItems(source, *path, request.sorting, items);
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

std::optional<std::string> CDatabaseBackend::ChildrenPathOf(const CFileItem& item)
{
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  const std::optional<int> id{reference ? reference->LocalId() : std::nullopt};
  if (!id)
    return std::nullopt;

  switch (reference->type)
  {
    using enum MEDIA::TYPE;
    case TV_SHOW:
      return StringUtils::Format("videodb://tvshows/titles/{}/", *id);
    case SEASON:
    {
      const CVideoInfoTag& tag{*item.GetVideoInfoTag()};
      if (tag.m_iIdShow <= 0)
        return std::nullopt;
      return StringUtils::Format("videodb://tvshows/titles/{}/{}/", tag.m_iIdShow, tag.m_iSeason);
    }
    case VIDEO_COLLECTION:
      return StringUtils::Format("videodb://movies/sets/{}/", *id);
    case ARTIST:
      return StringUtils::Format("musicdb://artists/{}/", *id);
    case ALBUM:
      return StringUtils::Format("musicdb://albums/{}/", *id);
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

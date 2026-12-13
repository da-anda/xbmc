/*
 *  Copyright (C) 2016-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "GUIViewStateVideo.h"

#include "FileItem.h"
#include "FileItemList.h"
#include "ServiceBroker.h"
#include "VideoDatabase.h"
#include "filesystem/Directory.h"
#include "filesystem/LibraryPaths.h"
#include "filesystem/VideoDatabaseDirectory.h"
#include "filesystem/VideoDatabaseDirectory/DirectoryNode.h"
#include "filesystem/VideoDatabaseDirectory/QueryParams.h"
#include "guilib/WindowIDs.h"
#include "library/LibrarySortOptions.h"
#include "media/MediaSection.h"
#include "media/MediaType.h"
#include "playlists/PlayListFileItemClassify.h"
#include "playlists/PlayListTypes.h"
#include "settings/MediaSettings.h"
#include "settings/MediaSourceSettings.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "utils/ArtTypes.h"
#include "utils/FileExtensionProvider.h"
#include "utils/SortUtils.h"
#include "video/VideoFileItemClassify.h"
#include "view/ViewStateNames.h"
#include "view/ViewStateSettings.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>

using namespace KODI;
using namespace XFILE;
using namespace VIDEODATABASEDIRECTORY;
using KODI::LIBRARIES::CLibrarySortOptions;
using KODI::LIBRARIES::LibraryListing;
using KODI::LIBRARIES::ListingOrigin;
using KODI::MEDIA::TYPE;

namespace
{
std::optional<LibraryListing> VideoListing(std::string_view kind,
                                           ListingOrigin origin = ListingOrigin::NODE,
                                           TYPE parent = TYPE::NONE)
{
  return CLibrarySortOptions::Get(
      {KODI::MEDIA::MediaSection::VIDEO, std::string{kind}, KODI::MEDIA::NameOf(parent), origin});
}

std::optional<LibraryListing> VideoListing(TYPE kind,
                                           ListingOrigin origin = ListingOrigin::NODE,
                                           TYPE parent = TYPE::NONE)
{
  return VideoListing(KODI::MEDIA::NameOf(kind), origin, parent);
}

//! The library listing of a video database node; nullopt for the overviews and movie assets
std::optional<LibraryListing> ListingOf(NodeType nodeType, const CQueryParams& params)
{
  switch (nodeType)
  {
    case NodeType::ACTOR:
      return VideoListing(TYPE::ACTOR);
    case NodeType::DIRECTOR:
      return VideoListing(TYPE::DIRECTOR);
    case NodeType::YEAR:
      return VideoListing(KODI::LIBRARIES::LISTING_KIND::YEAR);
    case NodeType::GENRE:
      return VideoListing(TYPE::GENRE);
    case NodeType::COUNTRY:
      return VideoListing(TYPE::COUNTRY);
    case NodeType::STUDIO:
      return VideoListing(TYPE::STUDIO);
    case NodeType::MUSICVIDEOS_ALBUM:
      return VideoListing(TYPE::ALBUM);
    case NodeType::SETS:
      return VideoListing(TYPE::VIDEO_COLLECTION);
    case NodeType::TAGS:
      return VideoListing(TYPE::TAG);
    case NodeType::VIDEOVERSIONS:
      return VideoListing(TYPE::VIDEO_VERSION);
    case NodeType::TITLE_MOVIES:
      return VideoListing(TYPE::MOVIE, ListingOrigin::NODE,
                          params.GetSetId() > -1 ? TYPE::VIDEO_COLLECTION : TYPE::NONE);
    case NodeType::RECENTLY_ADDED_MOVIES:
      return VideoListing(TYPE::MOVIE, ListingOrigin::ADDED_LAST);
    case NodeType::TITLE_TVSHOWS:
      return VideoListing(TYPE::TV_SHOW);
    case NodeType::INPROGRESS_TVSHOWS:
      return VideoListing(TYPE::TV_SHOW, ListingOrigin::IN_PROGRESS);
    case NodeType::SEASONS:
      return VideoListing(TYPE::SEASON, ListingOrigin::NODE, TYPE::TV_SHOW);
    case NodeType::EPISODES:
      return VideoListing(TYPE::EPISODE, ListingOrigin::NODE,
                          params.GetSeason() > -1 ? TYPE::SEASON : TYPE::TV_SHOW);
    case NodeType::RECENTLY_ADDED_EPISODES:
      return VideoListing(TYPE::EPISODE, ListingOrigin::ADDED_LAST);
    case NodeType::TITLE_MUSICVIDEOS:
      return VideoListing(TYPE::MUSIC_VIDEO);
    case NodeType::RECENTLY_ADDED_MUSICVIDEOS:
      return VideoListing(TYPE::MUSIC_VIDEO, ListingOrigin::ADDED_LAST);
    default:
      return std::nullopt;
  }
}
} // namespace

std::optional<KODI::MEDIA::MediaSection> CGUIViewStateWindowVideo::GetLockType()
{
  return KODI::MEDIA::MediaSection::VIDEO;
}

std::string CGUIViewStateWindowVideo::GetExtensions()
{
  return CServiceBroker::GetFileExtensionProvider().GetVideoExtensions();
}

PLAYLIST::Id CGUIViewStateWindowVideo::GetPlaylist() const
{
  return PLAYLIST::Id::TYPE_VIDEO;
}

std::vector<CMediaSource>& CGUIViewStateWindowVideo::GetSources()
{
  AddLiveTVSources();
  return CGUIViewState::GetSources();
}

bool CGUIViewStateWindowVideo::AutoPlayNextItem()
{
  return AutoPlayNextVideoItem();
}

/***************************/

CGUIViewStateWindowVideoNav::CGUIViewStateWindowVideoNav(const CFileItemList& items) : CGUIViewStateWindowVideo(items)
{
  SortAttribute sortAttributes = SortAttributeNone;
  if (CServiceBroker::GetSettingsComponent()->GetSettings()->GetBool(CSettings::SETTING_FILELISTS_IGNORETHEWHENSORTING))
    sortAttributes = SortAttributeIgnoreArticle;

  if (items.IsVirtualDirectoryRoot())
  {
    AddSortMethod(SortBy::NONE, 551,
                  LABEL_MASKS("%F", "%I", "%L", "")); // Filename, Size | Label, empty
    SetSortMethod(SortBy::NONE);

    SetViewAsControl(DEFAULT_VIEW_LIST);

    SetSortOrder(SortOrder::NONE);
  }
  else if (VIDEO::IsVideoDb(items))
  {
    NodeType nodeType = CVideoDatabaseDirectory::GetDirectoryChildType(items.GetPath());
    CQueryParams params;
    CVideoDatabaseDirectory::GetQueryParams(items.GetPath(),params);

    if (const auto listing{ListingOf(nodeType, params)})
    {
      AddSortMethods(*listing);
      SetLibrarySortMethod(*listing);
      SetLibraryViewMode(*listing);
    }

    switch (nodeType)
    {
      case NodeType::MOVIES_OVERVIEW:
      case NodeType::TVSHOWS_OVERVIEW:
      case NodeType::MUSICVIDEOS_OVERVIEW:
      case NodeType::OVERVIEW:
      {
        AddSortMethod(SortBy::NONE, 551,
                      LABEL_MASKS("%F", "%I", "%L", "")); // Filename, Size | Label, empty

        SetSortMethod(SortBy::NONE);

        SetViewAsControl(DEFAULT_VIEW_LIST);

        SetSortOrder(SortOrder::NONE);
      }
      break;
      case NodeType::MOVIE_ASSETS:
      case NodeType::MOVIE_ASSETS_VERSIONS:
      {
        AddSortMethod(SortBy::LABEL, sortAttributes, 551,
                      LABEL_MASKS("%L", "", "%L", "")); // Label, empty | Label, empty
        AddSortMethod(SortBy::TIME, 180,
                      LABEL_MASKS("%L", "%D", "%L", "")); // Label, Duration | Label, empty
        AddSortMethod(SortBy::VIDEO_RESOLUTION, 21443,
                      LABEL_MASKS("%L", "", "%L", "")); // Label, empty | Label, empty
        AddSortMethod(SortBy::VIDEO_CODEC, 21445,
                      LABEL_MASKS("%L", "", "%L", "")); // Label, empty | Label, empty
        AddSortMethod(SortBy::AUDIO_CODEC, 21446,
                      LABEL_MASKS("%L", "", "%L", "")); // Label, empty | Label, empty
        AddSortMethod(SortBy::DATE_ADDED, 570,
                      LABEL_MASKS("%L", "%a", "%L", "")); // Label, DateAdded | Label, empty
        AddSortMethod(SortBy::LAST_PLAYED, SortAttributeForceConsiderFolders, 568,
                      LABEL_MASKS("%L", "%p", "%L", "")); // Label, #Last played | Label, empty
        AddSortMethod(SortBy::PLAYCOUNT, SortAttributeForceConsiderFolders, 567,
                      LABEL_MASKS("%L", "%V", "%L", "")); // Label, Playcount | Label, empty

        const CViewState* viewState = CViewStateSettings::GetInstance().Get(
            nodeType == NodeType::MOVIE_ASSETS ? "videonavassets" : "videonavversions");
        SetSortMethod(viewState->m_sortDescription);
        SetSortOrder(viewState->m_sortDescription.sortOrder);
        SetViewAsControl(viewState->m_viewMode);
      }
      break;
      case NodeType::MOVIE_ASSETS_EXTRAS:
      {
        AddSortMethod(SortBy::LABEL, sortAttributes, 551,
                      LABEL_MASKS("%L", "", "%L", "")); // Label, empty | Label, empty
        AddSortMethod(SortBy::TIME, 180,
                      LABEL_MASKS("%L", "%D", "%L", "")); // Label, Duration | Label, empty
        AddSortMethod(SortBy::DATE_ADDED, 570,
                      LABEL_MASKS("%L", "%a", "%L", "")); // Label, DateAdded | Label, empty
        AddSortMethod(SortBy::LAST_PLAYED, SortAttributeForceConsiderFolders, 568,
                      LABEL_MASKS("%L", "%p", "%L", "")); // Label, #Last played | Label, empty
        AddSortMethod(SortBy::PLAYCOUNT, SortAttributeForceConsiderFolders, 567,
                      LABEL_MASKS("%L", "%V", "%L", "")); // Label, Playcount | Label, empty

        const CViewState* viewState =
            CViewStateSettings::GetInstance().Get(VIEW::STATE::VIDEO_NAV_EXTRAS);
        SetSortMethod(viewState->m_sortDescription);
        SetSortOrder(viewState->m_sortDescription.sortOrder);
        SetViewAsControl(viewState->m_viewMode);
      }
      break;

      default:
        break;
    }
  }
  else
  {
    AddSortMethod(SortBy::LABEL, sortAttributes, 551,
                  LABEL_MASKS("%L", "%I", "%L", "")); // Label, Size | Label, empty
    AddSortMethod(SortBy::SIZE, 553,
                  LABEL_MASKS("%L", "%I", "%L", "%I")); // Label, Size | Label, Size
    AddSortMethod(SortBy::DATE, 552,
                  LABEL_MASKS("%L", "%J", "%L", "%J")); // Label, Date | Label, Date
    AddSortMethod(SortBy::FILE, 561,
                  LABEL_MASKS("%L", "%I", "%L", "")); // Label, Size | Label, empty

    const CViewState* viewState = CViewStateSettings::GetInstance().Get(VIEW::STATE::VIDEO_FILES);
    SetSortMethod(viewState->m_sortDescription);
    SetViewAsControl(viewState->m_viewMode);
    SetSortOrder(viewState->m_sortDescription.sortOrder);
  }

  AddRandomPlaylistOrder(items, LABEL_MASKS("%L", "", "%L", "")); // Label, empty | Label, empty
  LoadViewState(items.GetPath(), WINDOW_VIDEO_NAV);
}

void CGUIViewStateWindowVideoNav::SaveViewState()
{
  if (VIDEO::IsVideoDb(m_items))
  {
    NodeType nodeType = CVideoDatabaseDirectory::GetDirectoryChildType(m_items.GetPath());
    CQueryParams params;
    CVideoDatabaseDirectory::GetQueryParams(m_items.GetPath(),params);
    if (const auto listing{ListingOf(nodeType, params)})
    {
      SaveViewToDb(m_items.GetPath(), WINDOW_VIDEO_NAV, GlobalViewStateOf(listing));
      return;
    }

    switch (nodeType)
    {
      case NodeType::MOVIE_ASSETS:
        SaveViewToDb(m_items.GetPath(), WINDOW_VIDEO_NAV,
                     CViewStateSettings::GetInstance().Get(VIEW::STATE::VIDEO_NAV_ASSETS));
        break;
      case NodeType::MOVIE_ASSETS_VERSIONS:
        SaveViewToDb(m_items.GetPath(), WINDOW_VIDEO_NAV,
                     CViewStateSettings::GetInstance().Get(VIEW::STATE::VIDEO_NAV_VERSIONS));
        break;
      case NodeType::MOVIE_ASSETS_EXTRAS:
        SaveViewToDb(m_items.GetPath(), WINDOW_VIDEO_NAV,
                     CViewStateSettings::GetInstance().Get(VIEW::STATE::VIDEO_NAV_EXTRAS));
        break;
      default:
        SaveViewToDb(m_items.GetPath(), WINDOW_VIDEO_NAV);
        break;
    }
  }
  else
  {
    SaveViewToDb(m_items.GetPath(), WINDOW_VIDEO_NAV,
                 CViewStateSettings::GetInstance().Get(VIEW::STATE::VIDEO_FILES));
  }
}

std::vector<CMediaSource>& CGUIViewStateWindowVideoNav::GetSources()
{
  //  Setup shares we want to have
  m_sources.clear();
  CFileItemList items;
  if (CServiceBroker::GetSettingsComponent()->GetSettings()->GetBool(CSettings::SETTING_MYVIDEOS_FLATTEN))
    CDirectory::GetDirectory(MEDIA::LIBRARY_PATH::VIDEO_FLAT, items, "", DIR_FLAG_DEFAULTS);
  else
    CDirectory::GetDirectory(MEDIA::LIBRARY_PATH::VIDEO, items, "", DIR_FLAG_DEFAULTS);
  for (int i=0; i<items.Size(); ++i)
  {
    CFileItemPtr item=items[i];
    CMediaSource share;
    share.strName=item->GetLabel();
    share.strPath = item->GetPath();
    share.m_strThumbnailImage = item->GetArt(ART::TYPE::ICON);
    share.m_iDriveType = SourceType::LOCAL;
    m_sources.push_back(share);
  }
  return CGUIViewStateWindowVideo::GetSources();
}

bool CGUIViewStateWindowVideoNav::AutoPlayNextItem()
{
  CQueryParams params;
  CVideoDatabaseDirectory::GetQueryParams(m_items.GetPath(),params);
  if (static_cast<VideoDbContentType>(params.GetContentType()) == VideoDbContentType::MUSICVIDEOS)
    return CServiceBroker::GetSettingsComponent()->GetSettings()->GetBool(CSettings::SETTING_MUSICPLAYER_AUTOPLAYNEXTITEM);

  return CGUIViewStateWindowVideo::AutoPlayNextItem();
}

CGUIViewStateWindowVideoPlaylist::CGUIViewStateWindowVideoPlaylist(const CFileItemList& items) : CGUIViewStateWindowVideo(items)
{
  AddSortMethod(SortBy::NONE, 551, LABEL_MASKS("%L", "", "%L", "")); // Label, empty | Label, empty
  SetSortMethod(SortBy::NONE);

  SetViewAsControl(DEFAULT_VIEW_LIST);

  SetSortOrder(SortOrder::NONE);

  LoadViewState(items.GetPath(), WINDOW_VIDEO_PLAYLIST);
}

void CGUIViewStateWindowVideoPlaylist::SaveViewState()
{
  SaveViewToDb(m_items.GetPath(), WINDOW_VIDEO_PLAYLIST);
}

bool CGUIViewStateWindowVideoPlaylist::HideExtensions()
{
  return true;
}

bool CGUIViewStateWindowVideoPlaylist::HideParentDirItems()
{
  return true;
}

std::vector<CMediaSource>& CGUIViewStateWindowVideoPlaylist::GetSources()
{
  m_sources.clear();
  //  Playlist share
  CMediaSource share;
  share.strPath= "playlistvideo://";
  share.m_iDriveType = SourceType::LOCAL;
  m_sources.push_back(share);

  // no plugins in playlist window
  return m_sources;
}

CGUIViewStateVideoMovies::CGUIViewStateVideoMovies(const CFileItemList& items) : CGUIViewStateWindowVideo(items)
{
  if (const auto listing{VideoListing(TYPE::MOVIE, ListingOrigin::CONTENT)})
    SetUpContentListing(*listing);

  LoadViewState(items.GetPath(), WINDOW_VIDEO_NAV);
}

void CGUIViewStateVideoMovies::SaveViewState()
{
  SaveViewToDb(m_items.GetPath(), WINDOW_VIDEO_NAV,
               GlobalViewStateOf(VideoListing(TYPE::MOVIE, ListingOrigin::CONTENT)));
}

CGUIViewStateVideoMusicVideos::CGUIViewStateVideoMusicVideos(const CFileItemList& items) : CGUIViewStateWindowVideo(items)
{
  if (const auto listing{VideoListing(TYPE::MUSIC_VIDEO, ListingOrigin::CONTENT)})
    SetUpContentListing(*listing);

  LoadViewState(items.GetPath(), WINDOW_VIDEO_NAV);
}

void CGUIViewStateVideoMusicVideos::SaveViewState()
{
  SaveViewToDb(m_items.GetPath(), WINDOW_VIDEO_NAV,
               GlobalViewStateOf(VideoListing(TYPE::MUSIC_VIDEO, ListingOrigin::CONTENT)));
}

CGUIViewStateVideoTVShows::CGUIViewStateVideoTVShows(const CFileItemList& items) : CGUIViewStateWindowVideo(items)
{
  if (const auto listing{VideoListing(TYPE::TV_SHOW, ListingOrigin::CONTENT)})
    SetUpContentListing(*listing);

  LoadViewState(items.GetPath(), WINDOW_VIDEO_NAV);
}

void CGUIViewStateVideoTVShows::SaveViewState()
{
  SaveViewToDb(m_items.GetPath(), WINDOW_VIDEO_NAV,
               GlobalViewStateOf(VideoListing(TYPE::TV_SHOW, ListingOrigin::CONTENT)));
}

CGUIViewStateVideoEpisodes::CGUIViewStateVideoEpisodes(const CFileItemList& items) : CGUIViewStateWindowVideo(items)
{
  if (const auto listing{VideoListing(TYPE::EPISODE, ListingOrigin::CONTENT)})
    SetUpContentListing(*listing);

  LoadViewState(items.GetPath(), WINDOW_VIDEO_NAV);
}

void CGUIViewStateVideoEpisodes::SaveViewState()
{
  SaveViewToDb(m_items.GetPath(), WINDOW_VIDEO_NAV,
               GlobalViewStateOf(VideoListing(TYPE::EPISODE, ListingOrigin::CONTENT)));
}

CGUIViewStateVideoLibrary::CGUIViewStateVideoLibrary(const CFileItemList& items,
                                                     LibraryListing listing)
  : CGUIViewStateWindowVideo(items),
    m_listing(std::move(listing))
{
  AddSortMethods(m_listing);
  SetLibrarySortMethod(m_listing);
  SetLibraryViewMode(m_listing);

  LoadViewState(items.GetPath(), WINDOW_VIDEO_NAV);
}

void CGUIViewStateVideoLibrary::SaveViewState()
{
  SaveViewToDb(m_items.GetPath(), WINDOW_VIDEO_NAV, GlobalViewStateOf(m_listing));
}

CGUIViewStateVideoPlaylist::CGUIViewStateVideoPlaylist(const CFileItemList& items)
  : CGUIViewStateWindowVideo(items)
{
  SortAttribute sortAttributes = SortAttributeNone;
  if (CServiceBroker::GetSettingsComponent()->GetSettings()->GetBool(
          CSettings::SETTING_FILELISTS_IGNORETHEWHENSORTING))
    sortAttributes = SortAttributeIgnoreArticle;

  AddSortMethod(SortBy::PLAYLIST_ORDER, 559, LABEL_MASKS("%L", "")); // Label, empty
  AddSortMethod(SortBy::LABEL, sortAttributes, 551,
                LABEL_MASKS("%L", "%I", "%L", "")); // Label, Size | Label, empty
  AddSortMethod(SortBy::SIZE, 553,
                LABEL_MASKS("%L", "%I", "%L", "%I")); // Label, Size | Label, Size
  AddSortMethod(SortBy::DATE, 552,
                LABEL_MASKS("%L", "%J", "%L", "%J")); // Label, Date | Label, Date
  AddSortMethod(SortBy::FILE, 561, LABEL_MASKS("%L", "%I", "%L", "")); // Label, Size | Label, empty

  SetSortMethod(SortBy::PLAYLIST_ORDER);

  const CViewState* viewState = CViewStateSettings::GetInstance().Get(VIEW::STATE::VIDEO_FILES);
  SetViewAsControl(viewState->m_viewMode);
  SetSortOrder(viewState->m_sortDescription.sortOrder);

  LoadViewState(items.GetPath(), WINDOW_VIDEO_NAV);
}

void CGUIViewStateVideoPlaylist::SaveViewState()
{
  SaveViewToDb(m_items.GetPath(), WINDOW_VIDEO_NAV);
}

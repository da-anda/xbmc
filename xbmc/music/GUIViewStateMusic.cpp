/*
 *  Copyright (C) 2005-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "GUIViewStateMusic.h"

#include "FileItem.h"
#include "FileItemList.h"
#include "ServiceBroker.h"
#include "Util.h"
#include "filesystem/Directory.h"
#include "filesystem/LibraryPaths.h"
#include "filesystem/MusicDatabaseDirectory.h"
#include "filesystem/MusicDatabaseDirectory/DirectoryNode.h"
#include "filesystem/VideoDatabaseDirectory.h"
#include "filesystem/VideoDatabaseDirectory/QueryParams.h"
#include "guilib/WindowIDs.h"
#include "library/LibrarySortOptions.h"
#include "media/MediaType.h"
#include "playlists/PlayListFileItemClassify.h"
#include "playlists/PlayListTypes.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "utils/ArtTypes.h"
#include "utils/ContentNames.h"
#include "utils/FileExtensionProvider.h"
#include "utils/SortUtils.h"
#include "utils/log.h"
#include "video/VideoFileItemClassify.h"
#include "view/ViewStateNames.h"
#include "view/ViewStateSettings.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>

using namespace KODI;
using namespace XFILE;
using namespace MUSICDATABASEDIRECTORY;
using KODI::LIBRARIES::CLibrarySortOptions;
using KODI::LIBRARIES::LibraryListing;
using KODI::LIBRARIES::ListingOrigin;
using KODI::MEDIA::MediaSection;
using KODI::MEDIA::TYPE;

namespace
{
//! The attributes the user's settings ask music lists to sort with
SortAttribute MusicSortAttributes(const CSettings& settings)
{
  int attributes{SortAttributeNone};
  if (settings.GetBool(CSettings::SETTING_FILELISTS_IGNORETHEWHENSORTING))
    attributes |= SortAttributeIgnoreArticle;
  if (settings.GetBool(CSettings::SETTING_MUSICLIBRARY_USEARTISTSORTNAME))
    attributes |= SortAttributeUseArtistSortName;
  return static_cast<SortAttribute>(attributes);
}

//! The label format of a library song, the files one unless the library has its own
std::string LibraryTrackFormat(const CSettings& settings)
{
  std::string format{settings.GetString(CSettings::SETTING_MUSICFILES_LIBRARYTRACKFORMAT)};
  if (format.empty())
    format = settings.GetString(CSettings::SETTING_MUSICFILES_TRACKFORMAT);
  return format;
}

std::optional<LibraryListing> MusicListing(std::string_view kind,
                                           ListingOrigin origin = ListingOrigin::NODE,
                                           TYPE parent = TYPE::NONE)
{
  return CLibrarySortOptions::Get(
      {MediaSection::MUSIC, std::string{kind}, KODI::MEDIA::NameOf(parent), origin});
}

std::optional<LibraryListing> MusicListing(TYPE kind,
                                           ListingOrigin origin = ListingOrigin::NODE,
                                           TYPE parent = TYPE::NONE)
{
  return MusicListing(KODI::MEDIA::NameOf(kind), origin, parent);
}

//! The library listing of a music database node; nullopt for the overviews and discs
std::optional<LibraryListing> ListingOf(NodeType nodeType)
{
  switch (nodeType)
  {
    case NodeType::GENRE:
      return MusicListing(TYPE::GENRE);
    case NodeType::ROLE:
      return MusicListing(KODI::LIBRARIES::LISTING_KIND::ROLE);
    case NodeType::YEAR:
      return MusicListing(KODI::LIBRARIES::LISTING_KIND::YEAR);
    case NodeType::ARTIST:
      return MusicListing(TYPE::ARTIST);
    case NodeType::ALBUM:
      return MusicListing(TYPE::ALBUM);
    case NodeType::ALBUM_RECENTLY_ADDED:
      return MusicListing(TYPE::ALBUM, ListingOrigin::ADDED_LAST);
    case NodeType::ALBUM_RECENTLY_ADDED_SONGS:
      return MusicListing(TYPE::SONG, ListingOrigin::ADDED_LAST, TYPE::ALBUM);
    case NodeType::ALBUM_RECENTLY_PLAYED:
      return MusicListing(TYPE::ALBUM, ListingOrigin::PLAYED_LAST);
    case NodeType::ALBUM_RECENTLY_PLAYED_SONGS:
      return MusicListing(TYPE::SONG, ListingOrigin::PLAYED_LAST, TYPE::ALBUM);
    case NodeType::ALBUM_TOP100:
      return MusicListing(TYPE::ALBUM, ListingOrigin::PLAYED_MOST);
    case NodeType::ALBUM_TOP100_SONGS:
      return MusicListing(TYPE::SONG, ListingOrigin::PLAYED_MOST, TYPE::ALBUM);
    case NodeType::SONG:
      return MusicListing(TYPE::SONG);
    case NodeType::SINGLES:
      return MusicListing(TYPE::SONG, ListingOrigin::SINGLES);
    case NodeType::SONG_TOP100:
      return MusicListing(TYPE::SONG, ListingOrigin::PLAYED_MOST);
    default:
      return std::nullopt;
  }
}

//! The library listing of a smart playlist or other listing known by its content
std::optional<LibraryListing> ContentListing(const std::string& content)
{
  if (content == MEDIA::CONTENT::SONGS || content == MEDIA::CONTENT::MIXED)
    return MusicListing(TYPE::SONG, ListingOrigin::CONTENT);
  if (content == MEDIA::CONTENT::ALBUMS)
    return MusicListing(TYPE::ALBUM, ListingOrigin::CONTENT);
  if (content == MEDIA::CONTENT::ARTISTS)
    return MusicListing(TYPE::ARTIST, ListingOrigin::CONTENT);
  return std::nullopt;
}
} // namespace

PLAYLIST::Id CGUIViewStateWindowMusic::GetPlaylist() const
{
  return PLAYLIST::Id::TYPE_MUSIC;
}

bool CGUIViewStateWindowMusic::AutoPlayNextItem()
{
  const std::shared_ptr<CSettings> settings = CServiceBroker::GetSettingsComponent()->GetSettings();
  return settings->GetBool(CSettings::SETTING_MUSICPLAYER_AUTOPLAYNEXTITEM) &&
         !settings->GetBool(CSettings::SETTING_MUSICPLAYER_QUEUEBYDEFAULT);
}

std::optional<KODI::MEDIA::MediaSection> CGUIViewStateWindowMusic::GetLockType()
{
  return KODI::MEDIA::MediaSection::MUSIC;
}

std::string CGUIViewStateWindowMusic::GetExtensions()
{
  return CServiceBroker::GetFileExtensionProvider().GetMusicExtensions();
}

std::vector<CMediaSource>& CGUIViewStateWindowMusic::GetSources()
{
  return CGUIViewState::GetSources();
}

CGUIViewStateMusicSearch::CGUIViewStateMusicSearch(const CFileItemList& items) : CGUIViewStateWindowMusic(items)
{
  SortAttribute sortAttribute = SortAttributeNone;
  if (CServiceBroker::GetSettingsComponent()->GetSettings()->GetBool(CSettings::SETTING_FILELISTS_IGNORETHEWHENSORTING))
    sortAttribute = SortAttributeIgnoreArticle;

  AddSortMethod(
      SortBy::TITLE, sortAttribute, 556,
      LABEL_MASKS("%T - %A", "%D", "%L", "%A")); // Title - Artist, Duration | Label, Artist
  SetSortMethod(SortBy::TITLE);

  const CViewState* viewState = CViewStateSettings::GetInstance().Get(VIEW::STATE::MUSIC_NAV_SONGS);
  SetViewAsControl(viewState->m_viewMode);
  SetSortOrder(viewState->m_sortDescription.sortOrder);

  LoadViewState(items.GetPath(), WINDOW_MUSIC_NAV);
}

void CGUIViewStateMusicSearch::SaveViewState()
{
  SaveViewToDb(m_items.GetPath(), WINDOW_MUSIC_NAV,
               CViewStateSettings::GetInstance().Get(VIEW::STATE::MUSIC_NAV_SONGS));
}

CGUIViewStateMusicDatabase::CGUIViewStateMusicDatabase(const CFileItemList& items) : CGUIViewStateWindowMusic(items)
{
  CMusicDatabaseDirectory dir;
  NodeType nodeType = dir.GetDirectoryChildType(items.GetPath());

  // The songs of "All albums" are those of an artist's albums
  if (const auto listing{nodeType == NodeType::SONG && dir.IsAllItem(items.GetPath())
                             ? MusicListing(TYPE::SONG, ListingOrigin::NODE, TYPE::ARTIST)
                             : ListingOf(nodeType)})
  {
    AddSortMethods(*listing);
    SetLibrarySortMethod(*listing);
    SetLibraryViewMode(*listing);
  }

  switch (nodeType)
  {
    case NodeType::OVERVIEW:
    case NodeType::TOP100:
    {
      AddSortMethod(SortBy::NONE, 551,
                    LABEL_MASKS("%F", "", "%L", "")); // Filename, empty | Foldername, empty
      SetSortMethod(SortBy::NONE);

      SetViewAsControl(DEFAULT_VIEW_LIST);

      SetSortOrder(SortOrder::NONE);
    }
    break;
    case NodeType::DISC:
    {
      AddSortMethod(SortBy::NONE, 427, LABEL_MASKS("%L")); // Use the existing label
      SetSortMethod(SortBy::NONE);
    }
    break;
  default:
    break;
  }

  LoadViewState(items.GetPath(), WINDOW_MUSIC_NAV);
}

void CGUIViewStateMusicDatabase::SaveViewState()
{
  CMusicDatabaseDirectory dir;
  NodeType nodeType = dir.GetDirectoryChildType(m_items.GetPath());

  SaveViewToDb(m_items.GetPath(), WINDOW_MUSIC_NAV, GlobalViewStateOf(ListingOf(nodeType)));
}

CGUIViewStateMusicSmartPlaylist::CGUIViewStateMusicSmartPlaylist(const CFileItemList& items) : CGUIViewStateWindowMusic(items)
{
  const std::optional<LibraryListing> listing{ContentListing(items.GetContent())};
  if (!listing)
  {
    CLog::Log(LOGERROR, "Music Smart Playlist must be one of songs, mixed, albums or artists");
  }
  else if (items.GetContent() == MEDIA::CONTENT::ARTISTS)
  {
    AddSortMethods(*listing);

    // The artists are listed alphabetically unless the playlist defines an order of its own that
    // applies to artists, e.g. a random one. Otherwise that order is lost when sorting the list.
    const SortBy playlistOrder = GetPlaylistSortBy(items);
    if ((PLAYLIST::IsSmartPlayList(items) || items.IsLibraryFolder()) &&
        (playlistOrder == SortBy::ARTIST || playlistOrder == SortBy::DATE_ADDED ||
         playlistOrder == SortBy::RANDOM))
      AddPlaylistOrder(items, listing->playlistMasks);
    else
      SetLibrarySortMethod(*listing);

    SetLibraryViewMode(*listing);
  }
  else
  {
    SetUpContentListing(*listing);
  }

  LoadViewState(items.GetPath(), WINDOW_MUSIC_NAV);
}

void CGUIViewStateMusicSmartPlaylist::SaveViewState()
{
  // The view state of an artist playlist is only saved for the playlist. As the global state
  // of the artists node it would also change the view and the sort order of Library > Artists.
  SaveViewToDb(m_items.GetPath(), WINDOW_MUSIC_NAV,
               GlobalViewStateOf(ContentListing(m_items.GetContent())));
}

CGUIViewStateMusicLibrary::CGUIViewStateMusicLibrary(const CFileItemList& items,
                                                     LibraryListing listing)
  : CGUIViewStateWindowMusic(items),
    m_listing(std::move(listing))
{
  AddSortMethods(m_listing);
  SetLibrarySortMethod(m_listing);
  SetLibraryViewMode(m_listing);

  LoadViewState(items.GetPath(), WINDOW_MUSIC_NAV);
}

void CGUIViewStateMusicLibrary::SaveViewState()
{
  SaveViewToDb(m_items.GetPath(), WINDOW_MUSIC_NAV, GlobalViewStateOf(m_listing));
}

CGUIViewStateMusicPlaylist::CGUIViewStateMusicPlaylist(const CFileItemList& items) : CGUIViewStateWindowMusic(items)
{
  const std::shared_ptr<CSettings> settings = CServiceBroker::GetSettingsComponent()->GetSettings();
  const SortAttribute sortAttribute{MusicSortAttributes(*settings)};

  std::string strTrack = settings->GetString(CSettings::SETTING_MUSICFILES_TRACKFORMAT);
  AddSortMethod(SortBy::PLAYLIST_ORDER, 559, LABEL_MASKS(strTrack, "%D"));
  AddSortMethod(SortBy::TRACK_NUMBER, 554,
                LABEL_MASKS(strTrack, "%D")); // Userdefined, Duration| empty, empty
  AddSortMethod(SortBy::TITLE, sortAttribute, 556,
                LABEL_MASKS("%T - %A", "%D")); // Title, Artist, Duration| empty, empty
  AddSortMethod(SortBy::ALBUM, sortAttribute, 558,
                LABEL_MASKS("%B - %T - %A", "%D")); // Album, Title, Artist, Duration| empty, empty
  AddSortMethod(SortBy::ARTIST, sortAttribute, 557,
                LABEL_MASKS("%A - %T", "%D")); // Artist, Title, Duration| empty, empty
  AddSortMethod(SortBy::ARTIST_THEN_YEAR, sortAttribute, 578,
                LABEL_MASKS("%A - %T", "%Y")); // Artist, Title, Year| empty, empty
  AddSortMethod(SortBy::LABEL, sortAttribute, 551, LABEL_MASKS(strTrack, "%D"));
  AddSortMethod(SortBy::TIME, 180,
                LABEL_MASKS("%T - %A", "%D")); // Title - Artist, Duration| empty, empty
  AddSortMethod(SortBy::RATING, 563,
                LABEL_MASKS("%T - %A", "%R")); // Title - Artist, Rating| empty, empty
  AddSortMethod(SortBy::USER_RATING, 38018,
                LABEL_MASKS("%T - %A", "%r")); // Title - Artist, UserRating
  SetSortMethod(SortBy::PLAYLIST_ORDER);
  const CViewState* viewState = CViewStateSettings::GetInstance().Get(VIEW::STATE::MUSIC_FILES);
  SetViewAsControl(viewState->m_viewMode);
  SetSortOrder(viewState->m_sortDescription.sortOrder);

  LoadViewState(items.GetPath(), WINDOW_MUSIC_NAV);
}

void CGUIViewStateMusicPlaylist::SaveViewState()
{
  SaveViewToDb(m_items.GetPath(), WINDOW_MUSIC_NAV);
}

CGUIViewStateWindowMusicNav::CGUIViewStateWindowMusicNav(const CFileItemList& items) : CGUIViewStateWindowMusic(items)
{
  const std::shared_ptr<CSettings> settings = CServiceBroker::GetSettingsComponent()->GetSettings();
  const SortAttribute sortAttribute{MusicSortAttributes(*settings)};

  if (items.IsVirtualDirectoryRoot())
  {
    AddSortMethod(SortBy::NONE, 551,
                  LABEL_MASKS("%F", "%I", "%L", "")); // Filename, Size | Foldername, empty
    SetSortMethod(SortBy::NONE);

    SetViewAsControl(DEFAULT_VIEW_LIST);

    SetSortOrder(SortOrder::NONE);
  }
  else if (items.GetPath() == CUtil::PlaylistsPathOf(MediaSection::MUSIC))
  { // playlists list sorts by label only, ignoring folders
    AddSortMethod(SortBy::LABEL, SortAttributeIgnoreFolders, 551,
                  LABEL_MASKS("%F", "%D", "%L", "")); // Filename, Duration | Foldername, empty
    SetSortMethod(SortBy::LABEL);
  }
  else
  {
    // the first item after the parent folder, if one is shown
    const int firstItem{settings->GetBool(CSettings::SETTING_FILELISTS_SHOWPARENTDIRITEMS) ? 1 : 0};
    if (VIDEO::IsVideoDb(items) && items.Size() > firstItem)
    {
      XFILE::VIDEODATABASEDIRECTORY::CQueryParams params;
      XFILE::CVideoDatabaseDirectory::GetQueryParams(items[firstItem]->GetPath(), params);
      if (params.GetMVideoId() != -1)
      {
        if (const auto listing{MusicListing(TYPE::MUSIC_VIDEO)})
        {
          AddSortMethods(*listing);
          SetLibrarySortMethod(*listing);
        }
      }
      else
      {
        AddSortMethod(SortBy::LABEL, 551,
                      LABEL_MASKS("%F", "%D", "%L", "")); // Filename, Duration | Foldername, empty
        SetSortMethod(SortBy::LABEL);
      }
    }
    else
    {
      //In navigation of music files tag data is scanned whenever present and can be used as sort criteria
      //hence sort methods available are similar to song node (not the same as only tag data)
      //Unfortunately anything here appears at all levels of file navigation even if no song files there.
      const std::string strTrack{LibraryTrackFormat(*settings)};
      AddSortMethod(
          SortBy::LABEL, 551,
          LABEL_MASKS(strTrack, "%D", "%L", ""), // Userdefined, Duration | FolderName, empty
          settings->GetBool(CSettings::SETTING_FILELISTS_IGNORETHEWHENSORTING)
              ? SortAttributeIgnoreArticle
              : SortAttributeNone);
      AddSortMethod(SortBy::SIZE, 553,
                    LABEL_MASKS("%F", "%I", "%L", "%I")); // Filename, Size | Foldername, Size
      AddSortMethod(SortBy::DATE, 552,
                    LABEL_MASKS("%F", "%J", "%L", "%J")); // Filename, Date | Foldername, Date
      AddSortMethod(SortBy::FILE, 561,
                    LABEL_MASKS("%F", "%I", "%L", "")); // Filename, Size | Label, empty
      AddSortMethod(SortBy::TRACK_NUMBER, 554,
                    LABEL_MASKS(strTrack, "%D")); // Userdefined, Duration| empty, empty
      AddSortMethod(SortBy::TITLE, sortAttribute, 556,
                    LABEL_MASKS("%T - %A", "%D")); // Title, Artist, Duration| empty, empty
      AddSortMethod(
          SortBy::ALBUM, sortAttribute, 558,
          LABEL_MASKS("%B - %T - %A", "%D")); // Album, Title, Artist, Duration| empty, empty
      AddSortMethod(SortBy::ARTIST, sortAttribute, 557,
                    LABEL_MASKS("%A - %T", "%D")); // Artist, Title, Duration| empty, empty
      AddSortMethod(SortBy::ARTIST_THEN_YEAR, sortAttribute, 578,
                    LABEL_MASKS("%A - %T", "%Y")); // Artist(year), Title, Year| empty, empty
      AddSortMethod(SortBy::TIME, 180,
                    LABEL_MASKS("%T - %A", "%D")); // Title, Artist, Duration| empty, empty
      AddSortMethod(SortBy::YEAR, 562, LABEL_MASKS("%T - %A", "%Y")); // Title, Artist, Year

      SetSortMethod(SortBy::LABEL);
    }
    SetViewAsControl(
        CViewStateSettings::GetInstance().Get(VIEW::STATE::MUSIC_NAV_SONGS)->m_viewMode);

    SetSortOrder(SortOrder::ASCENDING);
  }

  AddRandomPlaylistOrder(items, LABEL_MASKS("%F", "", "%L", "")); // Filename, empty | Label, empty
  LoadViewState(items.GetPath(), WINDOW_MUSIC_NAV);
}

void CGUIViewStateWindowMusicNav::SaveViewState()
{
  SaveViewToDb(m_items.GetPath(), WINDOW_MUSIC_NAV);
}

std::vector<CMediaSource>& CGUIViewStateWindowMusicNav::GetSources()
{
  //  Setup shares we want to have
  m_sources.clear();
  CFileItemList items;

  CDirectory::GetDirectory(MEDIA::LIBRARY_PATH::MUSIC, items, "", DIR_FLAG_DEFAULTS);
  for (int i=0; i<items.Size(); ++i)
  {
    CFileItemPtr item=items[i];
    CMediaSource share;
    share.strName = item->GetLabel();
    share.strPath = item->GetPath();
    share.m_strThumbnailImage = item->GetArt(ART::TYPE::ICON);
    share.m_iDriveType = SourceType::LOCAL;
    m_sources.push_back(share);
  }

  return CGUIViewStateWindowMusic::GetSources();
}

CGUIViewStateWindowMusicPlaylist::CGUIViewStateWindowMusicPlaylist(const CFileItemList& items) : CGUIViewStateWindowMusic(items)
{
  const std::shared_ptr<CSettings> settings = CServiceBroker::GetSettingsComponent()->GetSettings();
  std::string strTrack = settings->GetString(CSettings::SETTING_MUSICFILES_NOWPLAYINGTRACKFORMAT);
  if (strTrack.empty())
    strTrack = settings->GetString(CSettings::SETTING_MUSICFILES_TRACKFORMAT);

  AddSortMethod(SortBy::NONE, 551,
                LABEL_MASKS(strTrack, "%D", "%L", "")); // Userdefined, Duration | FolderName, empty
  SetSortMethod(SortBy::NONE);

  SetViewAsControl(DEFAULT_VIEW_LIST);

  SetSortOrder(SortOrder::NONE);

  LoadViewState(items.GetPath(), WINDOW_MUSIC_PLAYLIST);
}

void CGUIViewStateWindowMusicPlaylist::SaveViewState()
{
  SaveViewToDb(m_items.GetPath(), WINDOW_MUSIC_PLAYLIST);
}

PLAYLIST::Id CGUIViewStateWindowMusicPlaylist::GetPlaylist() const
{
  return PLAYLIST::Id::TYPE_MUSIC;
}

bool CGUIViewStateWindowMusicPlaylist::AutoPlayNextItem()
{
  return false;
}

bool CGUIViewStateWindowMusicPlaylist::HideParentDirItems()
{
  return true;
}

std::vector<CMediaSource>& CGUIViewStateWindowMusicPlaylist::GetSources()
{
  m_sources.clear();
  //  Playlist share
  CMediaSource share;
  share.strPath = "playlistmusic://";
  share.m_iDriveType = SourceType::LOCAL;
  m_sources.push_back(share);

  // CGUIViewState::GetSources would add music plugins
  return m_sources;
}

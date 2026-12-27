/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "MusicItemArtworkHandler.h"

#include "FileItem.h"
#include "FileItemList.h"
#include "MediaSource.h"
#include "ServiceBroker.h"
#include "TextureCache.h"
#include "URL.h"
#include "filesystem/Directory.h"
#include "imagefiles/ImageFileURL.h"
#include "media/MediaType.h"
#include "music/Album.h"
#include "music/Artist.h"
#include "music/MusicDatabase.h"
#include "music/MusicFileItemClassify.h"
#include "music/MusicUtils.h"
#include "music/tags/MusicInfoTag.h"
#include "resources/LocalizeStrings.h"
#include "resources/ResourcesComponent.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "utils/ArtTypes.h"
#include "utils/Artwork.h"
#include "utils/DefaultArt.h"
#include "utils/FileExtensionProvider.h"
#include "utils/FileUtils.h"
#include "utils/StringUtils.h"
#include "utils/URIUtils.h"

#include <algorithm>

using namespace XFILE;

namespace KODI::MUSIC
{
namespace
{
void AddArtType(std::vector<std::string>& artTypes, const std::string& artType)
{
  if (std::ranges::find(artTypes, artType) == artTypes.end())
    artTypes.push_back(artType);
}

//! Adds a folder to browse for images, if it exists
void AddFolder(std::vector<CMediaSource>& sources, const std::string& path, const std::string& name)
{
  if (path.empty() || !CDirectory::Exists(path))
    return;
  CMediaSource& source{sources.emplace_back()};
  source.strName = name;
  source.strPath = path;
}
} // namespace

CMusicItemArtworkHandler::CMusicItemArtworkHandler(const CFileItem& item,
                                                   const std::string& artType)
  : m_item(std::make_shared<CFileItem>(item)),
    m_artType(artType)
{
}

std::vector<std::string> CMusicItemArtworkHandler::GetArtTypes(const MUSIC_INFO::CMusicInfoTag& tag)
{
  std::vector<std::string> artTypes;
  // Art types required in Kodi and configured by the user
  for (const auto& artType : MUSIC_UTILS::GetArtTypesToScan(tag.GetMediaType()))
    AddArtType(artTypes, artType);

  CMusicDatabase db;
  if (!db.Open())
    return artTypes;

  // Art types currently assigned to the item
  ART::Artwork currentArt;
  db.GetArtForItem(tag.GetDatabaseId(), tag.GetType(), currentArt);
  for (const auto& [artType, url] : currentArt)
  {
    if (!url.empty())
      AddArtType(artTypes, artType);
  }

  // Art types that exist for other items of the same type
  std::vector<std::string> dbArtTypes;
  db.GetArtTypes(tag.GetType(), dbArtTypes);
  for (const auto& artType : dbArtTypes)
    AddArtType(artTypes, artType);

  // Art types of available but unassigned artwork for the item
  for (const auto& artType :
       db.GetAvailableArtTypesForItem(tag.GetDatabaseId(), tag.GetMediaType()))
    AddArtType(artTypes, artType);

  return artTypes;
}

void CMusicItemArtworkHandler::GetChoices(CFileItemList& choices) const
{
  CFileItemList found;
  if (m_item->GetMusicInfoTag()->GetMediaType() == MEDIA::TYPE::SONG)
    AddSongChoices(found);
  else
    AddArtistOrAlbumChoices(found);

  // Read local images again, so that the user sees any recent changes to the files
  for (const auto& choice : found)
  {
    const std::string thumb{choice->GetArt(ART::TYPE::THUMB)};
    const CURL url{IMAGE_FILES::CImageFileURL(thumb).GetTargetFile()};
    if (!thumb.empty() && !url.IsProtocol("http") && !url.IsProtocol("https"))
      CServiceBroker::GetTextureCache()->ClearCachedImage(thumb);
  }
  choices.Append(found);
}

CMusicItemArtworkHandler::ArtistPaths CMusicItemArtworkHandler::GetArtistPaths() const
{
  ArtistPaths paths;
  const int id{m_item->GetMusicInfoTag()->GetDatabaseId()};
  CMusicDatabase db;
  CArtist artist;
  if (!db.Open() || !db.GetArtist(id, artist))
    return paths;
  // The artist's folder inside the artist information folder (may not exist); empty if no
  // artist information folder is set
  db.GetArtistPath(artist, paths.path);
  // The folder with only this artist's music; empty if there is none
  db.GetOldArtistPath(id, paths.oldPath);
  return paths;
}

std::string CMusicItemArtworkHandler::GetAlbumPath(int idAlbum)
{
  CMusicDatabase db;
  std::string path;
  if (idAlbum > 0 && db.Open())
    db.GetAlbumPath(idAlbum, path);
  return path;
}

void CMusicItemArtworkHandler::AddArtistOrAlbumChoices(CFileItemList& choices) const
{
  const auto& strings{CServiceBroker::GetResourcesComponent().GetLocalizeStrings()};
  const int id{m_item->GetMusicInfoTag()->GetDatabaseId()};
  const bool isArtist{m_item->GetMusicInfoTag()->GetMediaType() == MEDIA::TYPE::ARTIST};

  // The images of this art type scraped from the web. Art types are encoded in the scraper XML as
  // the optional "aspect" field; "thumb" returns the URLs of every type of art, including those
  // without aspect, which are returned for every other art type too.
  std::vector<std::string> remoteThumbs;
  std::vector<std::string> paths;
  CMusicDatabase db;
  if (!db.Open())
    return;
  if (isArtist)
  {
    CArtist artist;
    if (!db.GetArtist(id, artist))
      return;
    artist.thumbURL.GetThumbUrls(remoteThumbs, m_artType);
    const ArtistPaths artistPaths{GetArtistPaths()};
    // Look in the artist information folder first, then in the folder with the artist's music
    paths = {artistPaths.path, artistPaths.oldPath};
  }
  else
  {
    CAlbum album;
    if (!db.GetAlbum(id, album))
      return;
    album.thumbURL.GetThumbUrls(remoteThumbs, m_artType);
    // The album's folder, when it has one of its own
    paths = {GetAlbumPath(id)};
  }

  for (const std::string& url : remoteThumbs)
  {
    const auto choice{std::make_shared<CFileItem>(url, false)};
    choice->SetArt(ART::TYPE::THUMB, url);
    choice->SetArt(ART::TYPE::ICON, ART::DEFAULT::PICTURE);
    choice->SetLabel(strings.Get(13513));
    choices.Add(choice);
  }

  std::string localArt;
  for (const auto& path : paths)
  {
    if (!localArt.empty() && CFileUtils::Exists(localArt))
      break;
    if (path.empty())
      continue;
    const CFileItem folder(path, true);
    if (m_artType == ART::TYPE::THUMB)
    {
      // Local music thumbnail images named by <musicthumbs>
      localArt = folder.GetUserMusicThumb(true);
      continue;
    }
    // Local images named after the art type, such as <arttype>.jpg, in any case and extension
    CFileItemList images;
    CDirectory::GetDirectory(path, images,
                             CServiceBroker::GetFileExtensionProvider().GetPictureExtensions(),
                             DIR_FLAG_NO_FILE_DIRS | DIR_FLAG_READ_CACHE | DIR_FLAG_NO_FILE_INFO);
    for (const auto& image : images)
    {
      std::string name{URIUtils::GetFileName(image->GetPath())};
      URIUtils::RemoveExtension(name);
      if (StringUtils::EqualsNoCase(name, m_artType))
      {
        localArt = image->GetPath();
        break;
      }
    }
  }
  if (!localArt.empty() && CFileUtils::Exists(localArt))
  {
    const auto choice{std::make_shared<CFileItem>(localArt, false)};
    choice->SetArt(ART::TYPE::THUMB, localArt);
    choice->SetLabel(strings.Get(13514));
    choices.Add(choice);
  }
}

void CMusicItemArtworkHandler::AddSongChoices(CFileItemList& choices) const
{
  const auto& strings{CServiceBroker::GetResourcesComponent().GetLocalizeStrings()};

  // For an art type the song has no art for, offer its own thumb
  const ART::Artwork& ownArt{m_item->GetArt()};
  if (!m_item->HasArt(m_artType) && ownArt.contains(ART::TYPE::THUMB) &&
      m_item->HasArt(ART::TYPE::THUMB))
  {
    const std::string thumb{m_item->GetArt(ART::TYPE::THUMB)};
    const auto choice{std::make_shared<CFileItem>(thumb, false)};
    choice->SetArt(ART::TYPE::THUMB, thumb);
    choice->SetArt(ART::TYPE::ICON, ART::DEFAULT::ALBUM_COVER);
    choice->SetLabel(strings.Get(21371));
    choices.Add(choice);
  }

  // The song's local thumb, a <filename>.tbn file
  if (m_artType != ART::TYPE::THUMB)
    return;
  std::string localThumb{m_item->GetUserMusicThumb(true)};
  if (MUSIC::IsMusicDb(*m_item))
    localThumb = CFileItem(m_item->GetMusicInfoTag()->GetURL(), false).GetUserMusicThumb(true);
  if (CFileUtils::Exists(localThumb))
  {
    const auto choice{std::make_shared<CFileItem>(localThumb, false)};
    choice->SetArt(ART::TYPE::THUMB, localThumb);
    choice->SetLabel(strings.Get(20017));
    choices.Add(choice);
  }
}

void CMusicItemArtworkHandler::AddItemFoldersToFileBrowserSources(
    std::vector<CMediaSource>& sources) const
{
  const std::string itemFolder{
      CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(36041)};
  const MEDIA::TYPE type{m_item->GetMusicInfoTag()->GetMediaType()};
  if (type == MEDIA::TYPE::SONG)
  {
    // The album's folder (which could be a disc set), else the song's
    std::string path{GetAlbumPath(m_item->GetMusicInfoTag()->GetAlbumId())};
    if (path.empty())
      path = URIUtils::GetParentPath(m_item->GetMusicInfoTag()->GetURL());
    AddFolder(sources, path, itemFolder);
    return;
  }
  if (type == MEDIA::TYPE::ALBUM)
  {
    AddFolder(sources, GetAlbumPath(m_item->GetMusicInfoTag()->GetDatabaseId()), itemFolder);
    return;
  }

  // Prefer the artist's folder in the artist information folder, then the folder with the
  // artist's music, then the artist information folder itself (added only once)
  const std::string artistsFolder{CServiceBroker::GetSettingsComponent()->GetSettings()->GetString(
      CSettings::SETTING_MUSICLIBRARY_ARTISTSFOLDER)};
  const ArtistPaths paths{GetArtistPaths()};
  std::string path{paths.path};
  if (!CDirectory::Exists(path))
    path = !paths.oldPath.empty() ? paths.oldPath : artistsFolder;
  if (artistsFolder.empty() || path != artistsFolder)
    AddFolder(sources, path, itemFolder);
  AddFolder(sources, artistsFolder,
            "* " + CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(20223));
}

bool CMusicItemArtworkHandler::PersistArt(const std::string& art) const
{
  const MUSIC_INFO::CMusicInfoTag& tag{*m_item->GetMusicInfoTag()};
  CMusicDatabase db;
  if (!db.Open())
    return false;
  if (art.empty())
    db.RemoveArtForItem(tag.GetDatabaseId(), tag.GetType(), m_artType);
  else if (!db.SetArtForItem(tag.GetDatabaseId(), tag.GetType(), m_artType, art))
    return false;
  // Mark the item as changed; the database announces that
  db.SetItemUpdated(tag.GetDatabaseId(), tag.GetMediaType());
  return true;
}
} // namespace KODI::MUSIC

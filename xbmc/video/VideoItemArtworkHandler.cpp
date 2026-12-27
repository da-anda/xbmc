/*
 *  Copyright (C) 2005-2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "VideoItemArtworkHandler.h"

#include "FileItem.h"
#include "FileItemList.h"
#include "MediaSource.h"
#include "ServiceBroker.h"
#include "Util.h"
#include "filesystem/Directory.h"
#include "imagefiles/ImageFileURL.h"
#include "resources/LocalizeStrings.h"
#include "resources/ResourcesComponent.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "utils/ArtTypes.h"
#include "utils/ArtUtils.h"
#include "utils/DefaultArt.h"
#include "utils/FileExtensionProvider.h"
#include "utils/ItemProperties.h"
#include "utils/StringUtils.h"
#include "utils/URIUtils.h"
#include "utils/Variant.h"
#include "utils/log.h"
#include "video/VideoDatabase.h"
#include "video/VideoDbPaths.h"
#include "video/VideoFileItemClassify.h"
#include "video/VideoInfoScanner.h"
#include "video/VideoInfoTag.h"
#include "video/VideoLibrary.h"
#include "video/VideoThumbLoader.h"
#include "video/tags/VideoTagExtractionHelper.h"

#include <optional>

using namespace XFILE;
using KODI::MEDIA::NameOf;

namespace KODI::VIDEO
{

namespace
{
//! Scraped image URLs as choices without separate previews
std::vector<IVideoItemArtworkHandler::RemoteArt> ImagesOf(const std::vector<std::string>& urls)
{
  std::vector<IVideoItemArtworkHandler::RemoteArt> images;
  for (const std::string& url : urls)
    images.push_back({url, ""});
  return images;
}

//! The art of a version (playlist) of a bluray, or of an episode of several in one file, named for
//! it as a scan looks for it (index-00800-poster.jpg, Show-S01E01-thumb.jpg), or for a disc folder
//! rip by its playlist or episode alone (00800-poster.jpg, S01E01-thumb.jpg)
std::string GetOwnLocalArt(const CFileItem& item, const std::string& artType)
{
  if (!item.HasVideoInfoTag() || item.SkipLocalArt())
    return {};

  // A library item's path is the database's, and its file is its dynamic path
  CFileItem fileItem{item, item.GetDynPath()};

  const CVideoInfoTag& tag{*item.GetVideoInfoTag()};
  ART::AdditionalIdentifiers identifiers;
  std::string ownName;
  if (tag.GetMediaType() == MEDIA::TYPE::EPISODE && tag.m_iSeason > -1 && tag.m_iEpisode > -1)
  {
    identifiers = ART::AdditionalIdentifiers::SEASON_AND_EPISODE;
    ownName = StringUtils::Format("S{:02}E{:02}", tag.m_iSeason, tag.m_iEpisode);
  }
  else if (const int playlist{URIUtils::GetBlurayPlaylistFromPath(item.GetDynPath())};
           playlist > -1 &&
           (tag.GetMediaType() == MEDIA::TYPE::VIDEO_VERSION || tag.HasVideoVersions()))
  {
    fileItem.SetProperty(ITEM::PROPERTY::BLURAY_PLAYLIST, playlist);
    identifiers = ART::AdditionalIdentifiers::PLAYLIST;
    ownName = StringUtils::Format("{:05}", playlist);
  }
  else
    return {};

  bool useFolder{false};
  const std::string base{ART::GetLocalArtBaseFilename(fileItem, useFolder, identifiers)};
  if (useFolder)
    return {};

  // Matched as a scan matches them, the name by itself first so the prefixed one wins
  ART::Artwork art;
  if (URIUtils::HasExtension(base, ".bdmv|.ifo"))
    ART::AddLocalItemArtwork(art, {artType},
                             URIUtils::AddFileToFolder(URIUtils::GetDirectory(base),
                                                       ownName + URIUtils::GetExtension(base)),
                             false, true, false);
  ART::AddLocalItemArtwork(art, {artType}, base, false, true, false);

  const auto found{art.find(artType)};
  return found != art.end() ? found->second : std::string{};
}

//! Whether the plain art beside a video is another's, so a scan takes none of it for the video: that
//! of a disc an extra shares, such as a featurette on the movie's disc, or of a file or disc holding
//! several episodes, as the export tells them apart
bool IsPlainArtAnothers(const CFileItem& item)
{
  if (!item.HasVideoInfoTag())
    return false;

  const CVideoInfoTag& tag{*item.GetVideoInfoTag()};
  if (CUtil::IsDiscPlaylistExtra(item.GetDynPath(), &tag))
    return true;
  if (tag.GetMediaType() != MEDIA::TYPE::EPISODE || tag.m_iIdShow < 0)
    return false;

  EpisodeFileMap episodes;
  if (!LIBRARY::GetEpisodeMap(tag.m_iIdShow, episodes))
    return false;
  const std::string& file{item.GetDynPath()};
  return episodes.count(URIUtils::IsBlurayPath(file) ? URIUtils::GetDiscFile(file) : file) > 1;
}

//-------------------------------------------------------------------------------------------------
// CVideoItemArtworkHandler (Generic handler)
//-------------------------------------------------------------------------------------------------

class CVideoItemArtworkHandler : public IVideoItemArtworkHandler
{
public:
  explicit CVideoItemArtworkHandler(const std::shared_ptr<CFileItem>& item,
                                    const std::string& artType)
    : m_item(item), m_artType(artType)
  {
  }

  std::string GetCurrentArt() const override;
  std::string GetEmbeddedArt() const override;
  std::vector<RemoteArt> GetRemoteArt() const override;
  std::string GetLocalArt() const override;

  std::string GetDefaultIcon() const override;

  void AddItemPathToFileBrowserSources(std::vector<CMediaSource>& sources) override;

  void PersistArt(const std::string& art) override;

protected:
  void AddItemPathStringToFileBrowserSources(std::vector<CMediaSource>& sources,
                                             const std::string& itemDir,
                                             const std::string& label);

  const std::shared_ptr<CFileItem> m_item;
  const std::string m_artType;
};

std::string CVideoItemArtworkHandler::GetCurrentArt() const
{
  if (m_artType.empty())
  {
    CLog::LogF(LOGERROR, "Art type not set!");
    return {};
  }

  std::string currentArt;
  if (m_item->HasArt(m_artType))
    currentArt = m_item->GetArt(m_artType);
  else if (m_item->HasArt(ART::TYPE::THUMB) &&
           (m_artType == ART::TYPE::POSTER || m_artType == ART::TYPE::BANNER))
    currentArt = m_item->GetArt(ART::TYPE::THUMB);

  return currentArt;
}

std::string CVideoItemArtworkHandler::GetEmbeddedArt() const
{
  if (TAGS::CVideoTagExtractionHelper::IsExtractionSupportedFor(*m_item))
    return TAGS::CVideoTagExtractionHelper::ExtractEmbeddedArtFor(*m_item, m_artType);

  return {};
}

std::vector<IVideoItemArtworkHandler::RemoteArt> CVideoItemArtworkHandler::GetRemoteArt() const
{
  std::vector<std::string> remoteArt;
  CVideoInfoTag tag(*m_item->GetVideoInfoTag());
  tag.m_strPictureURL.Parse();
  tag.m_strPictureURL.GetThumbUrls(remoteArt, m_artType);
  return ImagesOf(remoteArt);
}

std::string CVideoItemArtworkHandler::GetLocalArt() const
{
  if (std::string art{GetOwnLocalArt(*m_item, m_artType)}; !art.empty())
    return art;

  // As a scan, the plain art is offered only where it's the video's own
  if (IsPlainArtAnothers(*m_item))
    return {};
  return CVideoThumbLoader::GetLocalArt(*m_item, m_artType);
}

std::string CVideoItemArtworkHandler::GetDefaultIcon() const
{
  return m_item->IsFolder() ? ART::DEFAULT::FOLDER : ART::DEFAULT::PICTURE;
}

void CVideoItemArtworkHandler::AddItemPathToFileBrowserSources(std::vector<CMediaSource>& sources)
{
  std::string itemDir = m_item->GetVideoInfoTag()->m_basePath;
  //season
  if (itemDir.empty())
    itemDir = m_item->GetVideoInfoTag()->GetPath();

  const CFileItem itemTmp(itemDir, false);
  if (IsVideo(itemTmp))
    itemDir = URIUtils::GetParentPath(itemDir);

  AddItemPathStringToFileBrowserSources(
      sources, itemDir,
      CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(36041) /* * Item folder */);
}

void CVideoItemArtworkHandler::PersistArt(const std::string& art)
{
  CVideoDatabase videodb;
  if (!videodb.Open())
  {
    CLog::LogF(LOGERROR, "Cannot open video database!");
    return;
  }

  const CVideoInfoTag* tag = m_item->GetVideoInfoTag();

  const bool isAssetArt{VIDEO::IsVideoAssetFile(*m_item)};
  const int mediaId = isAssetArt ? tag->m_iFileId : tag->m_iDbId;
  const std::string& mediaType = isAssetArt ? NameOf(MEDIA::TYPE::VIDEO_VERSION) : tag->m_type;

  videodb.SetArtForItem(mediaId, mediaType, m_artType, art);

  videodb.UpdateArtForItem(tag->m_iDbId, tag->m_type);
}

void CVideoItemArtworkHandler::AddItemPathStringToFileBrowserSources(
    std::vector<CMediaSource>& sources, const std::string& itemDir, const std::string& label)
{
  if (!itemDir.empty() && CDirectory::Exists(itemDir))
  {
    CMediaSource& itemSource = sources.emplace_back();
    itemSource.strName = label;
    itemSource.strPath = itemDir;
  }
}

//-------------------------------------------------------------------------------------------------
// CVideoItemArtworkActorHandler (Actor handler)
//-------------------------------------------------------------------------------------------------

class CVideoItemArtworkActorHandler : public CVideoItemArtworkHandler
{
public:
  explicit CVideoItemArtworkActorHandler(const std::shared_ptr<CFileItem>& item,
                                         const std::string& artType)
    : CVideoItemArtworkHandler(item, artType)
  {
  }

  std::string GetCurrentArt() const override;
  //! Actors have no local art
  std::string GetLocalArt() const override { return {}; }

  std::string GetDefaultIcon() const override { return ART::DEFAULT::ACTOR; }
};

std::string CVideoItemArtworkActorHandler::GetCurrentArt() const
{
  return LIBRARY::GetArtForItem(m_item->GetVideoInfoTag()->m_iDbId,
                                m_item->GetVideoInfoTag()->m_type, ART::TYPE::THUMB);
}


//-------------------------------------------------------------------------------------------------
// CVideoItemArtworkSeasonHandler (Season handler)
//-------------------------------------------------------------------------------------------------

class CVideoItemArtworkSeasonHandler : public CVideoItemArtworkHandler
{
public:
  explicit CVideoItemArtworkSeasonHandler(const std::shared_ptr<CFileItem>& item,
                                          const std::string& artType)
    : CVideoItemArtworkHandler(item, artType)
  {
  }

  std::vector<RemoteArt> GetRemoteArt() const override;
};

std::vector<IVideoItemArtworkHandler::RemoteArt> CVideoItemArtworkSeasonHandler::GetRemoteArt()
    const
{
  std::vector<std::string> remoteArt;
  CVideoInfoTag tag;
  LIBRARY::GetTvShowInfo("", tag, m_item->GetVideoInfoTag()->m_iIdShow);
  tag.m_strPictureURL.Parse();
  tag.m_strPictureURL.GetThumbUrls(remoteArt, m_artType, m_item->GetVideoInfoTag()->m_iSeason);
  return ImagesOf(remoteArt);
}

//-------------------------------------------------------------------------------------------------
// CVideoItemArtworkMovieSetHandler (Movie set handler)
//-------------------------------------------------------------------------------------------------

class CVideoItemArtworkMovieSetHandler : public CVideoItemArtworkHandler
{
public:
  explicit CVideoItemArtworkMovieSetHandler(const std::shared_ptr<CFileItem>& item,
                                            const std::string& artType)
    : CVideoItemArtworkHandler(item, artType)
  {
  }

  std::vector<RemoteArt> GetRemoteArt() const override;
  std::string GetLocalArt() const override;

  std::string GetDefaultIcon() const override { return ART::DEFAULT::VIDEO; }

  void AddItemPathToFileBrowserSources(std::vector<CMediaSource>& sources) override;
};

std::vector<IVideoItemArtworkHandler::RemoteArt> CVideoItemArtworkMovieSetHandler::GetRemoteArt()
    const
{
  std::vector<std::string> remoteArt;
  const std::string baseDir =
      StringUtils::Format("{}{}", KODI::VIDEO::DB_PATH::MOVIE_SETS, m_item->GetVideoInfoTag()->m_iDbId);
  CFileItemList items;
  if (LIBRARY::GetMoviesNav(baseDir, items))
  {
    for (const auto& item : items)
    {
      CVideoInfoTag* videotag = item->GetVideoInfoTag();
      videotag->m_strPictureURL.Parse();
      videotag->m_strPictureURL.GetThumbUrls(remoteArt, "set." + m_artType, -1, true);
    }
  }
  return ImagesOf(remoteArt);
}

std::string CVideoItemArtworkMovieSetHandler::GetLocalArt() const
{
  std::string localArt;
  const std::string infoFolder =
      VIDEO::CVideoInfoScanner::GetMovieSetInfoFolder(m_item->GetLabel());
  if (!infoFolder.empty())
  {
    CFileItemList availableArtFiles;
    CDirectory::GetDirectory(infoFolder, availableArtFiles,
                             CServiceBroker::GetFileExtensionProvider().GetPictureExtensions(),
                             DIR_FLAG_NO_FILE_DIRS | DIR_FLAG_READ_CACHE | DIR_FLAG_NO_FILE_INFO);
    for (const auto& artFile : availableArtFiles)
    {
      std::string candidate = URIUtils::GetFileName(artFile->GetDynPath());
      URIUtils::RemoveExtension(candidate);
      if (StringUtils::EqualsNoCase(candidate, m_artType))
      {
        localArt = artFile->GetDynPath();
        break;
      }
    }
  }
  return localArt;
}

void CVideoItemArtworkMovieSetHandler::AddItemPathToFileBrowserSources(
    std::vector<CMediaSource>& sources)
{
  AddItemPathStringToFileBrowserSources(
      sources, VIDEO::CVideoInfoScanner::GetMovieSetInfoFolder(m_item->GetLabel()),
      CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(36041) /* * Item folder */);
  AddItemPathStringToFileBrowserSources(
      sources,
      CServiceBroker::GetSettingsComponent()->GetSettings()->GetString(
          CSettings::SETTING_VIDEOLIBRARY_MOVIESETSFOLDER),
      "* " + CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(
                 20226) /* Movie set information folder */);
}

//-------------------------------------------------------------------------------------------------
// CVideoItemArtworkFanartHandler (Handler for all media types, to manage fanart art type)
//-------------------------------------------------------------------------------------------------

class CVideoItemArtworkFanartHandler : public CVideoItemArtworkHandler
{
public:
  explicit CVideoItemArtworkFanartHandler(const std::shared_ptr<CFileItem>& item,
                                          const std::string& artType)
    : CVideoItemArtworkHandler(item, artType)
  {
    // Ensure the fanart is unpacked
    m_item->GetVideoInfoTag()->m_fanart.Unpack();
  }

  std::string GetCurrentArt() const override;
  std::vector<RemoteArt> GetRemoteArt() const override;
  std::string GetLocalArt() const override;

  std::string GetDefaultIcon() const override { return ART::DEFAULT::PICTURE; }
  bool SupportsFlippedArt() const override { return true; }

  void PersistArt(const std::string& art) override;
};

std::string CVideoItemArtworkFanartHandler::GetCurrentArt() const
{
  return m_item->GetArt(ART::TYPE::FANART);
}

std::vector<IVideoItemArtworkHandler::RemoteArt> CVideoItemArtworkFanartHandler::GetRemoteArt()
    const
{
  std::vector<RemoteArt> remoteArt;
  const CVideoInfoTag* videoTag = m_item->GetVideoInfoTag();
  for (unsigned int i = 0; i < videoTag->m_fanart.GetNumFanarts(); ++i)
  {
    const std::string thumb = videoTag->m_fanart.GetPreviewURL(i);
    if (URIUtils::IsProtocol(thumb, "image"))
      continue;

    remoteArt.push_back({videoTag->m_fanart.GetImageURL(i), IMAGE_FILES::URLFromFile(thumb)});
  }
  return remoteArt;
}

std::string CVideoItemArtworkFanartHandler::GetLocalArt() const
{
  if (std::string art{GetOwnLocalArt(*m_item, ART::TYPE::FANART)}; !art.empty())
    return art;

  if (IsPlainArtAnothers(*m_item))
    return {};
  return ART::GetLocalFanart(*m_item);
}

void CVideoItemArtworkFanartHandler::PersistArt(const std::string& art)
{
  // If the chosen fanart is in the item's fanart list or is embedded, make it the primary one
  const IMAGE_FILES::CImageFileURL url{art};
  const std::string image{url.flipped ? url.GetTargetFile() : art};
  CVideoInfoTag* videoTag = m_item->GetVideoInfoTag();
  std::optional<unsigned int> chosen;
  for (unsigned int i = 0; i < videoTag->m_fanart.GetNumFanarts(); ++i)
  {
    const std::string listed{videoTag->m_fanart.GetImageURL(i)};
    if (listed == image ||
        (URIUtils::IsProtocol(image, "image") && URIUtils::IsProtocol(listed, "image")))
      chosen = i;
  }
  if (!chosen && URIUtils::IsProtocol(image, "image"))
  {
    chosen = videoTag->m_fanart.GetNumFanarts();
    videoTag->m_fanart.AddFanart(image, "", "");
  }
  if (chosen)
    LIBRARY::WithDatabase(
        [this, videoTag, fanart = *chosen](CVideoDatabase& videodb)
        {
          videoTag->m_fanart.SetPrimaryFanart(fanart);
          videodb.UpdateFanart(*m_item, m_item->GetVideoContentType());
        });

  CVideoItemArtworkHandler::PersistArt(art);
}

} // unnamed namespace

void IVideoItemArtworkHandler::GetChoices(CFileItemList& choices) const
{
  const auto& strings{CServiceBroker::GetResourcesComponent().GetLocalizeStrings()};

  if (const std::string embedded{GetEmbeddedArt()}; !embedded.empty())
  {
    const auto choice{std::make_shared<CFileItem>(embedded, false)};
    choice->SetArt(ART::TYPE::THUMB, embedded);
    choice->SetLabel(strings.Get(13519));
    choices.Add(choice);
  }

  for (const RemoteArt& remote : GetRemoteArt())
  {
    const auto choice{std::make_shared<CFileItem>(remote.image, false)};
    choice->SetArt(ART::TYPE::THUMB, remote.preview.empty() ? remote.image : remote.preview);
    choice->SetArt(ART::TYPE::ICON, ART::DEFAULT::PICTURE);
    choice->SetLabel(strings.Get(13513));
    choices.Add(choice);
  }

  if (const std::string local{GetLocalArt()}; !local.empty())
  {
    const auto choice{std::make_shared<CFileItem>(local, false)};
    choice->SetArt(ART::TYPE::THUMB, local);
    choice->SetLabel(strings.Get(13514));
    choices.Add(choice);
  }
}

//-------------------------------------------------------------------------------------------------
// IVideoItemArtworkHandlerFactory
//-------------------------------------------------------------------------------------------------

std::unique_ptr<IVideoItemArtworkHandler> IVideoItemArtworkHandlerFactory::Create(
    const std::shared_ptr<CFileItem>& item,
    const std::string& mediaType,
    const std::string& artType)
{
  std::unique_ptr<IVideoItemArtworkHandler> artHandler;

  if (artType == ART::TYPE::FANART && mediaType != NameOf(MEDIA::TYPE::VIDEO_COLLECTION))
    artHandler = std::make_unique<CVideoItemArtworkFanartHandler>(item, artType);
  else if (MEDIA::MediaTypeOf(mediaType) == MEDIA::TYPE::ACTOR)
    artHandler = std::make_unique<CVideoItemArtworkActorHandler>(item, artType);
  else if (mediaType == NameOf(MEDIA::TYPE::SEASON))
    artHandler = std::make_unique<CVideoItemArtworkSeasonHandler>(item, artType);
  else if (mediaType == NameOf(MEDIA::TYPE::VIDEO_COLLECTION))
    artHandler = std::make_unique<CVideoItemArtworkMovieSetHandler>(item, artType);
  else
    artHandler = std::make_unique<CVideoItemArtworkHandler>(item, artType);

  return artHandler;
}

} // namespace KODI::VIDEO

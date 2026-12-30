/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "ServiceBroker.h"
#include "cores/VideoPlayer/DVDFileInfo.h"
#include "imagefiles/ImageFileURL.h"
#include "library/LibraryManager.h"
#include "library/test/FakeLibraryBackend.h"
#include "media/LibraryItemReference.h"
#include "video/VideoDatabase.h"
#include "video/VideoInfoTag.h"
#include "video/VideoThumbLoader.h"

#include <memory>

#include <gtest/gtest.h>

TEST(TestVideoThumbLoader, EmbeddedThumbUsesDynamicPath)
{
  const std::string mediaPath{"smb://server/Videos/Movie.mkv"};
  CFileItem item{"smb://server/Displayed source/Movie.mkv", false};
  item.SetDynPath(mediaPath);

  EXPECT_EQ(CVideoThumbLoader::GetEmbeddedThumbURL(item),
            IMAGE_FILES::URLFromFile(mediaPath, "video"));
}

TEST(TestVideoThumbLoader, EmbeddedThumbIsNotExtractedFromAStackOfDiscPlaylists)
{
  const CFileItem files{"stack:///movies/Movie Part 1.mkv , /movies/Movie Part 2.mkv", false};
  EXPECT_TRUE(CVideoThumbLoader::CanExtractEmbeddedThumb(files));

  // Read for its details, but the thumb would be taken from a bluray:// playlist on its own
  const CFileItem playlists{
      "stack://bluray://%2fmovies%2fMovie%2fPart%201%2f/BDMV/PLAYLIST/00800.mpls"
      " , bluray://%2fmovies%2fMovie%2fPart%202%2f/BDMV/PLAYLIST/00800.mpls",
      false};
  EXPECT_TRUE(CDVDFileInfo::CanExtract(playlists));
  EXPECT_FALSE(CVideoThumbLoader::CanExtractEmbeddedThumb(playlists));
}

TEST(TestVideoThumbLoader, ABackendItemHasNoFileToReadArtOrDetailsFrom)
{
  const CFileItem item{"media://backends/provider/1/items/movie/m1", false};
  EXPECT_TRUE(item.SkipLocalArt());
  EXPECT_FALSE(CDVDFileInfo::CanExtract(item));
  EXPECT_FALSE(CVideoThumbLoader::CanExtractEmbeddedThumb(item));
}

TEST(TestVideoThumbLoader, ALibraryItemAsksItsBackendForOnlyTheDetailsItLacks)
{
  using namespace KODI;
  const std::string id{"library.backend.fake/thumbs"};
  const auto backend{std::make_shared<LIBRARIES::TEST::CFakeLibraryBackend>(id)};
  CServiceBroker::GetLibraryManager().Register(backend);

  CFileItem item{"media://backends/library.backend.fake/thumbs/items/movie/m1", false};
  MEDIA::SetReference(item, {id, MEDIA::TYPE::MOVIE, "m1"});
  CVideoInfoTag& tag{*item.GetVideoInfoTag()};
  tag.SetMediaType(MEDIA::TYPE::MOVIE);
  // It came with its ratings and external ids, but without its tags and streams
  tag.m_parsedDetails = VideoDbDetailsRating | VideoDbDetailsUniqueID;

  CVideoThumbLoader loader;
  loader.LoadItemCached(&item);
  EXPECT_TRUE(backend->requests.empty()) << "the quick pass asks no backend for a single item";
  loader.Prefetch({&item});
  CServiceBroker::GetLibraryManager().Unregister(id);

  ASSERT_EQ(1u, backend->requests.size());
  const LIBRARIES::ListRequest& request{backend->requests[0]};
  EXPECT_TRUE(request.detailsOnly);
  EXPECT_EQ(std::vector<std::string>{"m1"}, request.ids);
  EXPECT_EQ((std::set{LIBRARIES::Detail::TAGS, LIBRARIES::Detail::STREAM_DETAILS}),
            request.details);
}

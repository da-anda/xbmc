/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "ServiceBroker.h"
#include "library/DatabaseBackend.h"
#include "library/LibraryManager.h"
#include "library/test/FakeLibraryBackend.h"
#include "media/ItemCapabilities.h"
#include "media/LibraryItemReference.h"
#include "media/MediaType.h"
#include "music/tags/MusicInfoTag.h"
#include "video/VideoDatabase.h"
#include "video/VideoInfoTag.h"
#include "video/VideoManagerTypes.h"

#include <memory>
#include <set>
#include <string>

#include <gtest/gtest.h>

using namespace KODI::MEDIA;
using C = Capability;

namespace
{
constexpr Capability FIRST{C::PROGRESS};
constexpr Capability LAST{C::SCAN_NEW_CONTENT};

std::set<Capability> CapabilitiesOf(const CFileItem& item, bool userCanWrite = true)
{
  std::set<Capability> result;
  for (int c{static_cast<int>(FIRST)}; c <= static_cast<int>(LAST); ++c)
  {
    if (Can(item, static_cast<Capability>(c), userCanWrite))
      result.insert(static_cast<Capability>(c));
  }
  return result;
}

CFileItem VideoItem(const std::string& path, TYPE type, int dbId, bool folder = false)
{
  CFileItem item{path, folder};
  item.GetVideoInfoTag()->SetMediaType(type);
  item.GetVideoInfoTag()->m_iDbId = dbId;
  // A movie the database lists is its default version
  if (type == TYPE::MOVIE && dbId > 0)
    item.GetVideoInfoTag()->SetIsDefaultVideoVersion(true);
  // As the database names the items it lists or finds
  KODI::LIBRARIES::CDatabaseBackend::NameItem(item);
  return item;
}

CFileItem MusicItem(const std::string& path, TYPE type, int dbId, bool folder = false)
{
  CFileItem item{path, folder};
  item.GetMusicInfoTag()->SetDatabaseId(dbId, type);
  KODI::LIBRARIES::CDatabaseBackend::NameItem(item);
  return item;
}

const std::set<Capability> PLAY_AND_RESUME{C::PROGRESS, C::RESUME};
} // namespace

class TestItemCapabilities : public testing::Test
{
protected:
  void SetUp() override
  {
    for (const char* folder :
         {"videodb://movies/titles/", "videodb://tvshows/titles/1/",
          "videodb://tvshows/titles/1/1/", "videodb://musicvideos/titles/", "/movies/"})
      CVideoDatabase::RememberFolderScraper(folder, true);
    for (const char* folder :
         {"plugin://plugin.video.example/", "plugin://plugin.video.example/play/"})
      CVideoDatabase::RememberFolderScraper(folder, false);
  }

  void TearDown() override { CVideoDatabase::ForgetFolderScrapers(); }
};

TEST_F(TestItemCapabilities, LibraryMovie)
{
  const CFileItem item{VideoItem("videodb://movies/titles/1", TYPE::MOVIE, 1)};
  EXPECT_EQ(CapabilitiesOf(item),
            (std::set{C::PROGRESS, C::RESUME, C::USER_RATING, C::EDIT_DETAILS, C::CHOOSE_ART,
                      C::REFRESH, C::DELETE, C::SETS, C::VERSIONS_LIST, C::VERSIONS_MANAGE,
                      C::EXTRAS_MANAGE, C::LINK_TVSHOW}));
}

TEST_F(TestItemCapabilities, LibraryMovieWithExtras)
{
  CFileItem item{VideoItem("videodb://movies/titles/1", TYPE::MOVIE, 1)};
  item.GetVideoInfoTag()->SetHasVideoExtras(true);
  EXPECT_TRUE(Can(item, C::EXTRAS_LIST, true));
}

TEST_F(TestItemCapabilities, LibraryMovieOpenedFromItsFile)
{
  const CFileItem item{VideoItem("/movies/a.mkv", TYPE::MOVIE, 1)};
  EXPECT_EQ(CapabilitiesOf(item),
            CapabilitiesOf(VideoItem("videodb://movies/titles/1", TYPE::MOVIE, 1)));
}

TEST_F(TestItemCapabilities, LibraryMovieFromAPluginSource)
{
  CFileItem item{VideoItem("videodb://movies/titles/1", TYPE::MOVIE, 1)};
  item.SetDynPath("plugin://plugin.video.example/play/1");
  EXPECT_EQ(CapabilitiesOf(item),
            CapabilitiesOf(VideoItem("videodb://movies/titles/1", TYPE::MOVIE, 1)));
}

TEST_F(TestItemCapabilities, LibraryMovieOpenedByItsPluginFile)
{
  // As the video info dialog holds it after a refresh
  CFileItem item{VideoItem("plugin://plugin.video.example/?movie=1", TYPE::MOVIE, 1)};
  item.GetVideoInfoTag()->SetFileNameAndPath("plugin://plugin.video.example/?movie=1");
  item.GetVideoInfoTag()->m_strPath = "plugin://plugin.video.example/movies/";
  KODI::LIBRARIES::CDatabaseBackend::NameItem(item);
  CVideoDatabase::RememberFolderScraper("plugin://plugin.video.example/movies/", true);
  EXPECT_EQ(CapabilitiesOf(item),
            CapabilitiesOf(VideoItem("videodb://movies/titles/1", TYPE::MOVIE, 1)));
}

TEST_F(TestItemCapabilities, MovieVersionFile)
{
  const CFileItem item{VideoItem("videodb://movies/titles/1?videoversionid=2", TYPE::MOVIE, 1)};
  EXPECT_EQ(CapabilitiesOf(item),
            (std::set{C::PROGRESS, C::RESUME, C::USER_RATING, C::CHOOSE_ART, C::VERSIONS_LIST,
                      C::VERSIONS_MANAGE, C::EXTRAS_MANAGE}));
}

TEST_F(TestItemCapabilities, ExtraIsNotListedForItsExtras)
{
  CFileItem item{VideoItem("videodb://movies/titles/1?assetType=2", TYPE::MOVIE, 1)};
  item.GetVideoInfoTag()->SetHasVideoExtras(true);
  item.GetVideoInfoTag()->GetAssetInfo().SetType(VideoAssetType::EXTRA);
  KODI::LIBRARIES::CDatabaseBackend::NameItem(item);
  EXPECT_FALSE(Can(item, C::EXTRAS_LIST, true));
}

TEST_F(TestItemCapabilities, MovieSet)
{
  const CFileItem item{VideoItem("videodb://movies/sets/1/", TYPE::VIDEO_COLLECTION, 1, true)};
  EXPECT_EQ(CapabilitiesOf(item), (std::set{C::PROGRESS, C::EDIT_DETAILS, C::CHOOSE_ART, C::REFRESH,
                                            C::DELETE, C::SETS}));
}

TEST_F(TestItemCapabilities, TvShow)
{
  const CFileItem item{VideoItem("videodb://tvshows/titles/1/", TYPE::TV_SHOW, 1, true)};
  EXPECT_EQ(CapabilitiesOf(item),
            (std::set{C::PROGRESS, C::USER_RATING, C::EDIT_DETAILS, C::CHOOSE_ART, C::REFRESH,
                      C::DELETE, C::SCAN_NEW_CONTENT}));
}

TEST_F(TestItemCapabilities, Season)
{
  CFileItem item{VideoItem("videodb://tvshows/titles/1/1/", TYPE::SEASON, 1, true)};
  item.GetVideoInfoTag()->m_iSeason = 1;
  EXPECT_EQ(CapabilitiesOf(item),
            (std::set{C::PROGRESS, C::USER_RATING, C::EDIT_DETAILS, C::CHOOSE_ART, C::REFRESH}));
}

TEST_F(TestItemCapabilities, SpecialsAndAllSeasonsKeepTheirTitle)
{
  CFileItem item{VideoItem("videodb://tvshows/titles/1/0/", TYPE::SEASON, 1, true)};
  item.GetVideoInfoTag()->m_iSeason = 0;
  EXPECT_FALSE(Can(item, C::EDIT_DETAILS, true));
  item.GetVideoInfoTag()->m_iSeason = -1;
  EXPECT_FALSE(Can(item, C::EDIT_DETAILS, true));
}

TEST_F(TestItemCapabilities, Episode)
{
  const CFileItem item{VideoItem("videodb://tvshows/titles/1/1/1", TYPE::EPISODE, 1)};
  EXPECT_EQ(CapabilitiesOf(item), (std::set{C::PROGRESS, C::RESUME, C::USER_RATING, C::EDIT_DETAILS,
                                            C::CHOOSE_ART, C::REFRESH, C::DELETE}));
}

TEST_F(TestItemCapabilities, MusicVideo)
{
  const CFileItem item{VideoItem("videodb://musicvideos/titles/1", TYPE::MUSIC_VIDEO, 1)};
  EXPECT_EQ(CapabilitiesOf(item), (std::set{C::PROGRESS, C::RESUME, C::USER_RATING, C::EDIT_DETAILS,
                                            C::CHOOSE_ART, C::REFRESH, C::DELETE}));
}

TEST_F(TestItemCapabilities, Tag)
{
  const CFileItem item{VideoItem("videodb://movies/tags/1/", TYPE::TAG, 1, true)};
  EXPECT_EQ(CapabilitiesOf(item), (std::set{C::PROGRESS, C::DELETE, C::TAGS}));
}

TEST_F(TestItemCapabilities, Actor)
{
  const CFileItem item{VideoItem("videodb://movies/actors/1/", TYPE::ACTOR, 1, true)};
  EXPECT_EQ(CapabilitiesOf(item), (std::set{C::PROGRESS, C::CHOOSE_ART}));
}

TEST_F(TestItemCapabilities, Genre)
{
  const CFileItem item{VideoItem("videodb://movies/genres/1/", TYPE::GENRE, 1, true)};
  EXPECT_EQ(CapabilitiesOf(item), (std::set{C::PROGRESS}));
}

TEST_F(TestItemCapabilities, RefreshNeedsAScraperForTheFolderExceptForSets)
{
  CFileItem movie{VideoItem("videodb://movies/titles/1", TYPE::MOVIE, 1)};
  movie.GetVideoInfoTag()->m_strPath = "/unscraped/";
  CVideoDatabase::RememberFolderScraper("/unscraped/", false);
  EXPECT_FALSE(Can(movie, C::REFRESH, true));
  movie.GetVideoInfoTag()->m_strPath = "/movies/";
  EXPECT_TRUE(Can(movie, C::REFRESH, true));

  CFileItem set{VideoItem("videodb://movies/sets/1/", TYPE::VIDEO_COLLECTION, 1, true)};
  set.GetVideoInfoTag()->m_strPath = "/unscraped/";
  EXPECT_TRUE(Can(set, C::REFRESH, true));
}

TEST_F(TestItemCapabilities, AMoviesOtherVersionListedByItsFileCantBeRefreshed)
{
  CFileItem version{VideoItem("/movies/a Extended.mkv", TYPE::MOVIE, 1)};
  version.GetVideoInfoTag()->m_strPath = "/movies/";
  version.GetVideoInfoTag()->SetIsDefaultVideoVersion(false);
  EXPECT_FALSE(Can(version, C::REFRESH, true));
}

TEST_F(TestItemCapabilities, VideoFileOutsideTheLibrary)
{
  const CFileItem item{VideoItem("/movies/a.mkv", TYPE::NONE, -1)};
  EXPECT_EQ(CapabilitiesOf(item), (std::set{C::PROGRESS, C::RESUME, C::REFRESH}));
}

TEST_F(TestItemCapabilities, PluginVideo)
{
  const CFileItem item{VideoItem("plugin://plugin.video.example/1", TYPE::MOVIE, -1)};
  EXPECT_EQ(CapabilitiesOf(item), PLAY_AND_RESUME);
}

TEST_F(TestItemCapabilities, PluginVideoClaimingALibraryId)
{
  const CFileItem item{VideoItem("plugin://plugin.video.example/1", TYPE::MOVIE, 1)};
  EXPECT_EQ(CapabilitiesOf(item), PLAY_AND_RESUME);
}

TEST_F(TestItemCapabilities, PluginFolder)
{
  const CFileItem item{VideoItem("plugin://plugin.video.example/", TYPE::NONE, -1, true)};
  EXPECT_EQ(CapabilitiesOf(item), std::set<Capability>{});
}

TEST_F(TestItemCapabilities, ParentFolder)
{
  CFileItem item{VideoItem("videodb://movies/titles/", TYPE::NONE, -1, true)};
  item.SetLabel("..");
  EXPECT_TRUE(CapabilitiesOf(item).empty());
}

TEST_F(TestItemCapabilities, PlainFileWithoutTag)
{
  const CFileItem item{"/movies/a.mkv", false};
  EXPECT_EQ(CapabilitiesOf(item), PLAY_AND_RESUME);
}

TEST_F(TestItemCapabilities, LibrarySong)
{
  const CFileItem item{MusicItem("musicdb://songs/1.mp3", TYPE::SONG, 1)};
  EXPECT_EQ(CapabilitiesOf(item),
            (std::set{C::PROGRESS, C::RESUME, C::USER_RATING, C::CHOOSE_ART}));
}

TEST_F(TestItemCapabilities, SongOutsideTheLibrary)
{
  const CFileItem item{MusicItem("/music/a.mp3", TYPE::NONE, -1)};
  EXPECT_EQ(CapabilitiesOf(item), PLAY_AND_RESUME) << "keeps no rating, as a video of no library";
}

TEST_F(TestItemCapabilities, PluginSong)
{
  const CFileItem item{MusicItem("plugin://plugin.audio.example/1", TYPE::SONG, 1)};
  EXPECT_EQ(CapabilitiesOf(item), PLAY_AND_RESUME);
}

TEST_F(TestItemCapabilities, Album)
{
  const CFileItem item{MusicItem("musicdb://albums/1/", TYPE::ALBUM, 1, true)};
  EXPECT_EQ(CapabilitiesOf(item),
            (std::set{C::PROGRESS, C::USER_RATING, C::CHOOSE_ART, C::REFRESH}));
}

TEST_F(TestItemCapabilities, Artist)
{
  const CFileItem item{MusicItem("musicdb://artists/1/", TYPE::ARTIST, 1, true)};
  EXPECT_EQ(CapabilitiesOf(item),
            (std::set{C::PROGRESS, C::CHOOSE_ART, C::REFRESH, C::RELATED_LIST}));
}

TEST_F(TestItemCapabilities, EveryCapabilityHasAName)
{
  std::set<Capability> named;
  for (const char* name :
       {"Progress", "Resume", "UserRating", "EditDetails", "ChooseArt", "Refresh", "Delete", "Sets",
        "Tags", "VersionsList", "VersionsManage", "ExtrasList", "ExtrasManage", "RelatedList",
        "LinkTvShow", "ScanNewContent"})
  {
    const auto capability{CapabilityFromName(name)};
    ASSERT_TRUE(capability.has_value()) << name;
    named.insert(*capability);
  }
  for (int c{static_cast<int>(FIRST)}; c <= static_cast<int>(LAST); ++c)
    EXPECT_TRUE(named.contains(static_cast<Capability>(c))) << c;
}

TEST_F(TestItemCapabilities, NamesAreMatchedInAnyCase)
{
  EXPECT_EQ(CapabilityFromName("userrating"), C::USER_RATING);
  EXPECT_EQ(CapabilityFromName("USER_RATING"), std::nullopt);
  EXPECT_EQ(CapabilityFromName(""), std::nullopt);
}

TEST_F(TestItemCapabilities, ReadOnlyProfileOnlyLists)
{
  CFileItem item{VideoItem("videodb://movies/titles/1", TYPE::MOVIE, 1)};
  item.GetVideoInfoTag()->SetHasVideoExtras(true);
  EXPECT_EQ(CapabilitiesOf(item, false), (std::set{C::VERSIONS_LIST, C::EXTRAS_LIST}));
}

TEST_F(TestItemCapabilities, ABackendsItemIsAnsweredByItsBackend)
{
  const auto backend{
      std::make_shared<KODI::LIBRARIES::TEST::CFakeLibraryBackend>("library.backend.fake/srv1")};
  backend->capabilities = {C::PROGRESS, C::USER_RATING};
  auto& manager{CServiceBroker::GetLibraryManager()};
  manager.Register(backend);
  CFileItem item{
      VideoItem("media://backends/library.backend.fake/srv1/items/movie/m1/", TYPE::MOVIE, -1)};
  SetReference(item, {"library.backend.fake/srv1", TYPE::MOVIE, "m1"});
  const std::set<Capability> capabilities{CapabilitiesOf(item)};
  const std::set<Capability> readOnly{CapabilitiesOf(item, false)};
  manager.Unregister("library.backend.fake/srv1");

  EXPECT_EQ((std::set{C::PROGRESS, C::USER_RATING}), capabilities);
  EXPECT_EQ(std::set<Capability>{}, readOnly);
}

TEST_F(TestItemCapabilities, AnItemOfABackendThatIsGoneSupportsNothing)
{
  CFileItem item{
      VideoItem("media://backends/library.backend.fake/gone/items/movie/m1/", TYPE::MOVIE, -1)};
  SetReference(item, {"library.backend.fake/gone", TYPE::MOVIE, "m1"});
  EXPECT_EQ(std::set<Capability>{}, CapabilitiesOf(item));
}

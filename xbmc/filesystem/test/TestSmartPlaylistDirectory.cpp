/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "FileItemList.h"
#include "ServiceBroker.h"
#include "URL.h"
#include "filesystem/Directory.h"
#include "filesystem/LibraryDirectory.h"
#include "filesystem/SmartPlaylistDirectory.h"
#include "library/LibraryManager.h"
#include "library/LibraryNode.h"
#include "library/LibraryTotals.h"
#include "library/MediaPath.h"
#include "library/test/FakeLibraryBackend.h"
#include "media/LibraryItemReference.h"
#include "media/LibraryQuery.h"
#include "music/tags/MusicInfoTag.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "test/TestLibrary.h"
#include "test/TestUtils.h"
#include "utils/ContentNames.h"
#include "utils/ItemProperties.h"
#include "utils/SortUtils.h"
#include "utils/URIUtils.h"
#include "video/VideoInfoTag.h"

#include <algorithm>
#include <ostream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

using namespace KODI;

namespace
{
constexpr auto PLAYLISTS_FOLDER = "special://temp/test-smartplaylist-directory/";

//! Lists from a music and a video library that each hold two items of every kind.
class TestSmartPlaylistDirectory : public ::testing::Test
{
protected:
  void SetUp() override
  {
    ASSERT_GT(m_library.AddMovie("Movie one"), 0);
    ASSERT_GT(m_library.AddMovie("Movie two"), 0);
    for (const std::string show : {"Show one", "Show two"})
    {
      const int idShow{m_library.AddTvShow(show)};
      ASSERT_GT(idShow, 0);
      ASSERT_GT(m_library.AddEpisode(idShow, show, "Episode of " + show, 1), 0);
    }
    ASSERT_GT(m_library.AddMusicVideo("Clip one", "Band one"), 0);
    ASSERT_GT(m_library.AddMusicVideo("Clip two", "Band two"), 0);
    ASSERT_GT(m_library.AddSong("Song one", "Album one", "Artist one"), 0);
    ASSERT_GT(m_library.AddSong("Song two", "Album two", "Artist two"), 0);
  }

  static MEDIA::CLibraryQuery Playlist(const std::string& type, const std::string& rest = "")
  {
    MEDIA::CLibraryQuery playlist;
    EXPECT_TRUE(playlist.LoadFromJson("{\"type\":\"" + type + "\"" + rest + "}"));
    return playlist;
  }

  //! A rule matching the items whose title or name ends in "one"
  static std::string OneRule(const std::string& field)
  {
    return ",\"rules\":{\"and\":[{\"field\":\"" + field +
           "\",\"operator\":\"endswith\",\"value\":\"one\"}]}";
  }

  static std::vector<std::string> SortedLabels(const CFileItemList& items)
  {
    std::vector<std::string> labels;
    for (const auto& item : items)
    {
      labels.push_back(item->GetLabel());
    }
    std::ranges::sort(labels);
    return labels;
  }

  static std::string DbPath(const CFileItemList& items)
  {
    return items.GetProperty(ITEM::PROPERTY::PATH_DB).asString();
  }

  CTestLibrary m_library{"TestSmartPlaylistDirectory"};
};

struct TypeListing
{
  std::string type;
  std::string titleField;
  std::string dbPath;
  std::vector<std::string> labels;
  std::vector<std::string> labelsEndingOne;
};

void PrintTo(const TypeListing& listing, std::ostream* os)
{
  *os << listing.type;
}

class TestSmartPlaylistDirectoryTypes : public TestSmartPlaylistDirectory,
                                        public ::testing::WithParamInterface<TypeListing>
{
};
} // namespace

TEST_P(TestSmartPlaylistDirectoryTypes, APlaylistWithoutRulesListsEverythingOfItsType)
{
  CFileItemList items;
  ASSERT_TRUE(XFILE::CSmartPlaylistDirectory::GetDirectory(Playlist(GetParam().type), items));

  EXPECT_EQ(GetParam().labels, SortedLabels(items));
  EXPECT_EQ(GetParam().type, items.GetContent());
  EXPECT_EQ(GetParam().dbPath, CURL{DbPath(items)}.GetWithoutOptions());
}

TEST_P(TestSmartPlaylistDirectoryTypes, APlaylistListsWhatItsRulesMatch)
{
  CFileItemList items;
  ASSERT_TRUE(XFILE::CSmartPlaylistDirectory::GetDirectory(
      Playlist(GetParam().type, OneRule(GetParam().titleField)), items));

  EXPECT_EQ(GetParam().labelsEndingOne, SortedLabels(items));
  const CURL dbUrl{DbPath(items)};
  EXPECT_EQ(GetParam().dbPath, dbUrl.GetWithoutOptions());
  EXPECT_TRUE(dbUrl.HasOption("xsp"));
  EXPECT_FALSE(dbUrl.HasOption("filter"));
}

// clang-format off
INSTANTIATE_TEST_SUITE_P(
    Types,
    TestSmartPlaylistDirectoryTypes,
    ::testing::Values(
        TypeListing{"movies", "title", "videodb://movies/titles/",
                    {"Movie one", "Movie two"}, {"Movie one"}},
        TypeListing{"tvshows", "title", "videodb://tvshows/titles/",
                    {"Show one", "Show two"}, {"Show one"}},
        TypeListing{"episodes", "tvshow", "videodb://tvshows/titles/-1/-1/",
                    {"1x01. Episode of Show one", "1x01. Episode of Show two"},
                    {"1x01. Episode of Show one"}},
        TypeListing{"musicvideos", "title", "videodb://musicvideos/titles/",
                    {"Clip one", "Clip two"}, {"Clip one"}},
        TypeListing{"songs", "title", "musicdb://songs/",
                    {"Song one", "Song two"}, {"Song one"}},
        TypeListing{"albums", "album", "musicdb://albums/",
                    {"Album one", "Album two"}, {"Album one"}},
        TypeListing{"artists", "artist", "musicdb://artists/",
                    {"Artist one", "Artist two"}, {"Artist one"}},
        // The music videos' path is recorded over the songs'
        TypeListing{"mixed", "title", "videodb://musicvideos/titles/",
                    {"Clip one", "Clip two", "Song one", "Song two"}, {"Clip one", "Song one"}}));
// clang-format on

TEST_F(TestSmartPlaylistDirectory, AMixedPlaylistIsOrderedAcrossBothLibraries)
{
  CFileItemList items;
  ASSERT_TRUE(XFILE::CSmartPlaylistDirectory::GetDirectory(
      Playlist(MEDIA::CONTENT::MIXED, R"(,"order":{"method":"title","direction":"ascending"})"),
      items));

  std::vector<std::string> labels;
  for (const auto& item : items)
  {
    labels.push_back(item->GetLabel());
  }
  EXPECT_EQ((std::vector<std::string>{"Clip one", "Clip two", "Song one", "Song two"}), labels);
}

TEST_F(TestSmartPlaylistDirectory, AMixedPlaylistAsksEachLibraryForNoMoreThanItsLimit)
{
  CFileItemList items;
  ASSERT_TRUE(XFILE::CSmartPlaylistDirectory::GetDirectory(
      Playlist(MEDIA::CONTENT::MIXED,
               R"(,"limit":1,"order":{"method":"title","direction":"descending"})"),
      items));

  ASSERT_EQ(1, items.Size()) << "the merged list is cut to the limit";
  EXPECT_EQ("Song two", items[0]->GetLabel());
  const std::string xsp{CURL{DbPath(items)}.GetOption("xsp")};
  EXPECT_NE(std::string::npos, xsp.find(R"("limit":1)")) << xsp;
}

TEST_F(TestSmartPlaylistDirectory, AnUnorderedMixedPlaylistTakesItsLimitFromEachLibrary)
{
  CFileItemList items;
  ASSERT_TRUE(XFILE::CSmartPlaylistDirectory::GetDirectory(
      Playlist(MEDIA::CONTENT::MIXED, R"(,"limit":1)"), items));

  ASSERT_EQ(2, items.Size());
  EXPECT_TRUE(items[0]->HasMusicInfoTag());
  EXPECT_TRUE(items[1]->HasVideoInfoTag());
}

TEST_F(TestSmartPlaylistDirectory, AMusicVideoPlaylistGroupedByArtistListsArtists)
{
  CFileItemList items;
  ASSERT_TRUE(XFILE::CSmartPlaylistDirectory::GetDirectory(
      Playlist(MEDIA::CONTENT::MUSICVIDEOS, OneRule("title") + R"(,"group":{"type":"artists"})"),
      items));

  EXPECT_EQ(std::vector<std::string>{"Band one"}, SortedLabels(items));
  EXPECT_EQ("artists", items.GetContent());
  EXPECT_EQ("artists", items.GetProperty(ITEM::PROPERTY::GROUP_BY).asString());
  EXPECT_EQ("videodb://musicvideos/artists/", CURL{DbPath(items)}.GetWithoutOptions());
}

TEST_F(TestSmartPlaylistDirectory, AGroupTheLibraryHasNoListOfIsNotListed)
{
  CFileItemList items;
  EXPECT_FALSE(XFILE::CSmartPlaylistDirectory::GetDirectory(
      Playlist(MEDIA::CONTENT::MOVIES, R"(,"group":{"type":"writers"})"), items));
}

TEST_F(TestSmartPlaylistDirectory, AGroupedPlaylistListsTheGroupsOfWhatItMatches)
{
  CFileItemList items;
  ASSERT_TRUE(XFILE::CSmartPlaylistDirectory::GetDirectory(
      Playlist(MEDIA::CONTENT::ALBUMS, OneRule("album") + R"(,"group":{"type":"artists"})"),
      items));

  EXPECT_EQ(std::vector<std::string>{"Artist one"}, SortedLabels(items));
  EXPECT_EQ("artists", items.GetContent());
  EXPECT_EQ("artists", items.GetProperty(ITEM::PROPERTY::GROUP_BY).asString());
  EXPECT_FALSE(items.GetProperty(ITEM::PROPERTY::GROUP_MIXED).asBoolean());
  EXPECT_EQ("musicdb://artists/", CURL{DbPath(items)}.GetWithoutOptions());
}

TEST_F(TestSmartPlaylistDirectory, AGroupThatMixesOrIsNoneListsTheItems)
{
  for (const std::string group :
       {R"(,"group":{"type":"sets","mixed":true})", R"(,"group":{"type":"none"})"})
  {
    CFileItemList items;
    ASSERT_TRUE(XFILE::CSmartPlaylistDirectory::GetDirectory(
        Playlist(MEDIA::CONTENT::MOVIES, group), items))
        << group;

    EXPECT_EQ((std::vector<std::string>{"Movie one", "Movie two"}), SortedLabels(items)) << group;
    EXPECT_EQ("movies", items.GetContent()) << group;
    EXPECT_EQ("videodb://movies/titles/", CURL{DbPath(items)}.GetWithoutOptions()) << group;
  }
}

TEST_F(TestSmartPlaylistDirectory, AFilterIsAppliedToTheListingItIsGiven)
{
  CFileItemList items;
  ASSERT_TRUE(XFILE::CSmartPlaylistDirectory::GetDirectory(
      Playlist(MEDIA::CONTENT::MOVIES, OneRule("title") + R"(,"limit":1)"), items,
      "videodb://movies/titles/", true));

  EXPECT_EQ(std::vector<std::string>{"Movie one"}, SortedLabels(items));
  const CURL dbUrl{DbPath(items)};
  EXPECT_FALSE(dbUrl.HasOption("xsp"));
  EXPECT_EQ(R"({"rules":{"and":[{"field":"title","operator":"endswith","value":["one"]}]},)"
            R"("type":"movies"})",
            dbUrl.GetOption("filter"));
}

TEST_F(TestSmartPlaylistDirectory, APlaylistsOrderLimitAndWatchedModeReachTheList)
{
  CFileItemList items;
  ASSERT_TRUE(XFILE::CSmartPlaylistDirectory::GetDirectory(
      Playlist(MEDIA::CONTENT::MOVIES,
               R"(,"limit":1,"order":{"method":"title","direction":"descending"},)"
               R"("watchedmode":1)"),
      items));

  EXPECT_EQ(std::vector<std::string>{"Movie two"}, SortedLabels(items));
  EXPECT_EQ(static_cast<int>(SortBy::TITLE),
            items.GetProperty(ITEM::PROPERTY::SORT_ORDER).asInteger());
  EXPECT_FALSE(items.GetProperty(ITEM::PROPERTY::SORT_ASCENDING).asBoolean());
  EXPECT_EQ(1, items.GetProperty(ITEM::PROPERTY::WATCHED_MODE).asInteger());
}

TEST_F(TestSmartPlaylistDirectory, AVirtualFolderRuleListsThatPlaylistAsAFolderFirst)
{
  const CScopedSetting playlistsPath{CSettings::SETTING_SYSTEM_PLAYLISTSPATH, PLAYLISTS_FOLDER};
  const std::string folder{URIUtils::AddFileToFolder(PLAYLISTS_FOLDER, "video")};
  ASSERT_TRUE(XFILE::CDirectory::Create(PLAYLISTS_FOLDER));
  ASSERT_TRUE(XFILE::CDirectory::Create(folder));
  const std::string other{URIUtils::AddFileToFolder(folder, "Other.xsp")};
  ASSERT_TRUE(WriteTextFile(
      other,
      "<smartplaylist type=\"movies\"><name>Other</name><match>all</match></smartplaylist>"));

  CFileItemList items;
  const bool listed{XFILE::CSmartPlaylistDirectory::GetDirectory(
      Playlist(MEDIA::CONTENT::MOVIES,
               R"(,"rules":{"and":[{"field":"virtualfolder","operator":"is","value":"Other"}]})"),
      items)};
  XFILE::CDirectory::RemoveRecursive(PLAYLISTS_FOLDER);

  ASSERT_TRUE(listed);
  ASSERT_EQ(3, items.Size());
  EXPECT_EQ(other, items[0]->GetPath());
  EXPECT_TRUE(items[0]->IsFolder());
}

TEST_F(TestSmartPlaylistDirectory, APlaylistNamingAMissingPlaylistIsNotListed)
{
  const CScopedSetting playlistsPath{CSettings::SETTING_SYSTEM_PLAYLISTSPATH, PLAYLISTS_FOLDER};

  for (const std::string field : {"playlist", "virtualfolder"})
  {
    CFileItemList items;
    EXPECT_FALSE(XFILE::CSmartPlaylistDirectory::GetDirectory(
        Playlist(MEDIA::CONTENT::MOVIES, R"(,"rules":{"and":[{"field":")" + field +
                                             R"(","operator":"is","value":"Gone"}]})"),
        items))
        << field;
    EXPECT_TRUE(items.IsEmpty()) << field;
  }
}

TEST_F(TestSmartPlaylistDirectory, APlaylistWithARuleOnAFieldItsTypeDoesNotHaveIsNotListed)
{
  for (const std::string type : {MEDIA::CONTENT::SONGS, MEDIA::CONTENT::MIXED})
  {
    CFileItemList items;
    EXPECT_FALSE(XFILE::CSmartPlaylistDirectory::GetDirectory(
        Playlist(type, R"(,"rules":{"and":[{"field":"videoresolution","operator":"is",)"
                       R"("value":"1080"}]})"),
        items))
        << type;
    EXPECT_EQ(0, items.GetObjectCount()) << type;
  }
}

namespace
{
//! A media server holding a movie, registered while a test runs
class TestSmartPlaylistDirectoryBackends : public TestSmartPlaylistDirectory
{
protected:
  void SetUp() override
  {
    TestSmartPlaylistDirectory::SetUp();
    m_remote->listed = {Remote(MEDIA::TYPE::MOVIE, "m1", "Remote movie")};
    CServiceBroker::GetLibraryManager().Register(m_remote);
  }
  void TearDown() override
  {
    CServiceBroker::GetLibraryManager().Unregister(REMOTE);
    TestSmartPlaylistDirectory::TearDown();
  }

  static std::shared_ptr<CFileItem> Remote(MEDIA::TYPE type,
                                           const std::string& id,
                                           const std::string& label)
  {
    // A path a backend sets is replaced
    auto item{std::make_shared<CFileItem>("http://server/" + id, type != MEDIA::TYPE::MOVIE)};
    item->SetLabel(label);
    MEDIA::SetReference(*item, {REMOTE, type, id});
    return item;
  }

  static std::shared_ptr<CFileItem> Labelled(const CFileItemList& items, const std::string& label)
  {
    const auto it{std::ranges::find_if(items, [&label](const auto& item)
                                       { return item->GetLabel() == label; })};
    return it != items.end() ? *it : nullptr;
  }

  static constexpr auto REMOTE = "library.backend.fake/srv";
  std::shared_ptr<LIBRARIES::TEST::CFakeLibraryBackend> m_remote{
      std::make_shared<LIBRARIES::TEST::CFakeLibraryBackend>(REMOTE)};
};
} // namespace

TEST_F(TestSmartPlaylistDirectoryBackends, APlaylistListsFromEveryBackend)
{
  CFileItemList items;
  ASSERT_TRUE(XFILE::CSmartPlaylistDirectory::GetDirectory(Playlist("movies"), items));
  EXPECT_EQ((std::vector<std::string>{"Movie one", "Movie two", "Remote movie"}),
            SortedLabels(items));
  ASSERT_EQ(1u, m_remote->requests.size());
  EXPECT_EQ(MEDIA::TYPE::MOVIE, m_remote->requests[0].kind.type);
  EXPECT_EQ(MEDIA::TYPE::MOVIE, m_remote->requests[0].of);
  EXPECT_EQ("media://backends/library.backend.fake/srv/items/movie/m1",
            Labelled(items, "Remote movie")->GetPath());
}

TEST_F(TestSmartPlaylistDirectoryBackends, AFlattenedPlaylistAsksForTheVariants)
{
  const auto settings{CServiceBroker::GetSettingsComponent()->GetSettings()};
  settings->SetBool(CSettings::SETTING_VIDEOLIBRARY_FLATTENVERSIONS, true);
  CFileItemList items;
  const bool listed{XFILE::CSmartPlaylistDirectory::GetDirectory(Playlist("movies"), items)};
  settings->SetBool(CSettings::SETTING_VIDEOLIBRARY_FLATTENVERSIONS, false);
  ASSERT_TRUE(listed);
  ASSERT_EQ(1u, m_remote->requests.size());
  EXPECT_TRUE(m_remote->requests[0].details.contains(LIBRARIES::Detail::VARIANTS));
}

TEST_F(TestSmartPlaylistDirectoryBackends, ALimitedPlaylistTellsTheTotalOfEveryLibrary)
{
  m_remote->total = 5;
  CFileItemList limited;
  ASSERT_TRUE(XFILE::CSmartPlaylistDirectory::GetDirectory(
      Playlist("movies", R"(,"order":{"method":"title","direction":"ascending"},"limit":1)"),
      limited));
  EXPECT_EQ(1, limited.Size());
  EXPECT_EQ(7, LIBRARIES::TotalOf(limited)) << "the database's two movies and the backend's five";

  CFileItemList all;
  ASSERT_TRUE(XFILE::CSmartPlaylistDirectory::GetDirectory(Playlist("movies"), all));
  EXPECT_EQ(3, LIBRARIES::TotalOf(all)) << "without a limit, what it lists";
}

TEST_F(TestSmartPlaylistDirectoryBackends, ABackendOfAnotherSectionIsNotAsked)
{
  CFileItemList items;
  ASSERT_TRUE(XFILE::CSmartPlaylistDirectory::GetDirectory(Playlist("songs"), items));
  EXPECT_TRUE(m_remote->requests.empty());
}

TEST_F(TestSmartPlaylistDirectoryBackends, APlaylistNamingABackendListsOnlyFromIt)
{
  CFileItemList items;
  ASSERT_TRUE(XFILE::CSmartPlaylistDirectory::GetDirectory(
      Playlist("movies", R"(,"backend":"library.backend.fake/srv")"), items));
  EXPECT_EQ((std::vector<std::string>{"Remote movie"}), SortedLabels(items));
  // The filter dialog narrows the local library's path, which isn't listed
  EXPECT_FALSE(items.HasProperty(ITEM::PROPERTY::PATH_DB));
}

TEST_F(TestSmartPlaylistDirectoryBackends, APlaylistNamingTheLocalLibraryListsOnlyFromIt)
{
  CFileItemList items;
  ASSERT_TRUE(XFILE::CSmartPlaylistDirectory::GetDirectory(
      Playlist("movies", R"(,"backend":"database/video")"), items));
  EXPECT_EQ((std::vector<std::string>{"Movie one", "Movie two"}), SortedLabels(items));
  EXPECT_TRUE(m_remote->requests.empty());
}

TEST_F(TestSmartPlaylistDirectoryBackends, AFilteredLibraryPathListsOnlyTheLocalLibrary)
{
  CFileItemList items;
  ASSERT_TRUE(XFILE::CSmartPlaylistDirectory::GetDirectory(Playlist("movies"), items,
                                                           "videodb://movies/titles/", true));
  EXPECT_TRUE(m_remote->requests.empty());
}

TEST_F(TestSmartPlaylistDirectoryBackends, GroupsAreMergedByNameAndLeadToTheirCombinedListing)
{
  CVideoInfoTag tag{TEST::VideoTag(m_library.Video(), "/videos/movies/Local drama.mkv", "Local")};
  tag.SetGenre({"Drama"});
  ASSERT_GT(m_library.Video().SetDetailsForMovie(tag, ART::Artwork{}), 0);
  m_remote->listed = {Remote(MEDIA::TYPE::GENRE, "g1", "Drama")};

  CFileItemList items;
  ASSERT_TRUE(XFILE::CSmartPlaylistDirectory::GetDirectory(
      Playlist("movies", R"(,"group":{"type":"genres"})"), items));
  EXPECT_EQ((std::vector<std::string>{"Drama"}), SortedLabels(items));
  EXPECT_EQ("media://movies/category/genre/Drama/", items[0]->GetPath());
  EXPECT_EQ((LIBRARIES::Kind{LIBRARIES::Facet::CATEGORY, "genre"}), m_remote->requests[0].kind);
}

TEST_F(TestSmartPlaylistDirectoryBackends, VersionsAreTheEditionsOfVariants)
{
  m_remote->listed = {Remote(MEDIA::TYPE::NONE, "Director's Cut", "Director's Cut")};

  CFileItemList items;
  ASSERT_TRUE(XFILE::CSmartPlaylistDirectory::GetDirectory(
      Playlist("movies", R"(,"group":{"type":"videoversions"})"), items));
  ASSERT_FALSE(m_remote->requests.empty());
  EXPECT_EQ((LIBRARIES::Kind{LIBRARIES::Facet::VARIANT, "edition"}),
            m_remote->requests.back().kind);
  const auto cut{Labelled(items, "Director's Cut")};
  ASSERT_TRUE(cut);
  EXPECT_EQ("media://movies/variant/edition/Director%27s%20Cut/", cut->GetPath());
  EXPECT_EQ(MEDIA::TYPE::VIDEO_VERSION, cut->GetVideoInfoTag()->GetMediaType())
      << "typed as the local library types its versions";
}

TEST(TestSmartPlaylistDirectoryPeople, AnArtistQueryAsksBackendsForPeopleShownAsArtists)
{
  const auto music{std::make_shared<LIBRARIES::TEST::CFakeLibraryBackend>(
      "library.backend.fake/music", std::vector<std::string>{"music"})};
  auto band{std::make_shared<CFileItem>("Band")};
  MEDIA::SetReference(*band, {"library.backend.fake/music", MEDIA::TYPE::PERSON, "a1"});
  band->GetVideoInfoTag()->SetMediaType(MEDIA::TYPE::PERSON);
  music->listed = {band};
  CServiceBroker::GetLibraryManager().Register(music);

  MEDIA::CLibraryQuery artists;
  ASSERT_TRUE(artists.LoadFromJson(
      R"({"type":"artists","rules":{"and":[{"field":"role","operator":"is","value":["AlbumArtist"]}]}})"));
  CFileItemList items;
  const bool listed{XFILE::CSmartPlaylistDirectory::GetDirectory(artists, items)};
  CServiceBroker::GetLibraryManager().Unregister("library.backend.fake/music");
  ASSERT_TRUE(listed);
  ASSERT_FALSE(music->requests.empty());
  EXPECT_EQ(LIBRARIES::Kind{LIBRARIES::Facet::PERSON}, music->requests.back().kind)
      << "people in the roles the query names";
  ASSERT_TRUE(music->queries.back());
  EXPECT_EQ(1u, music->queries.back()->GetRules().size());

  const auto it{
      std::ranges::find_if(items, [](const auto& item) { return item->GetLabel() == "Band"; })};
  ASSERT_NE(it, items.end());
  const CFileItem& artist{**it};
  EXPECT_EQ("media://backends/library.backend.fake/music/content/music/person/a1/",
            artist.GetPath())
      << "no artist rules below the person";
  EXPECT_EQ(MEDIA::TYPE::ARTIST, artist.GetMusicInfoTag()->GetMediaType()) << "shown as an artist";
  EXPECT_FALSE(artist.HasVideoInfoTag());
  EXPECT_EQ(MEDIA::TYPE::PERSON, MEDIA::ReferenceOf(artist)->type) << "still the person";
  EXPECT_EQ("DefaultArtist.png", artist.GetArt("icon")) << "as the music library's artists";
}

TEST(TestSmartPlaylistDirectoryPeople, TheActorsOfMoviesShowTheirAppearancesAndIcon)
{
  const auto movies{std::make_shared<LIBRARIES::TEST::CFakeLibraryBackend>(
      "library.backend.fake/movies", std::vector<std::string>{"movies"})};
  auto actor{std::make_shared<CFileItem>("Bob Actor")};
  MEDIA::SetReference(*actor, {"library.backend.fake/movies", MEDIA::TYPE::PERSON, "p1"});
  LIBRARIES::SetTotal(*actor, 3);
  movies->listed = {actor};
  CServiceBroker::GetLibraryManager().Register(movies);

  MEDIA::CLibraryQuery actors;
  ASSERT_TRUE(actors.LoadFromJson(R"({"type":"movies","group":{"type":"actors"}})"));
  CFileItemList items;
  const bool listed{XFILE::CSmartPlaylistDirectory::GetDirectory(actors, items)};
  CServiceBroker::GetLibraryManager().Unregister("library.backend.fake/movies");
  ASSERT_TRUE(listed);
  ASSERT_FALSE(movies->requests.empty());
  EXPECT_TRUE(movies->requests.back().details.contains(LIBRARIES::Detail::TOTAL));

  const auto it{
      std::ranges::find_if(items, [](const auto& item) { return item->GetLabel() == "Bob Actor"; })};
  ASSERT_NE(it, items.end());
  EXPECT_EQ(3, (*it)->GetVideoInfoTag()->m_relevance) << "its appearances";
  EXPECT_EQ("DefaultActor.png", (*it)->GetArt("icon")) << "as the video library's actors";
}

TEST_F(TestSmartPlaylistDirectoryBackends, AGroupKeepsThePlaylistsRules)
{
  m_remote->listed = {Remote(MEDIA::TYPE::GENRE, "g1", "Drama")};

  CFileItemList items;
  ASSERT_TRUE(XFILE::CSmartPlaylistDirectory::GetDirectory(
      Playlist("movies", R"(,"group":{"type":"genres"})" + OneRule("title")), items));
  const auto drama{Labelled(items, "Drama")};
  ASSERT_TRUE(drama);
  const std::optional<LIBRARIES::CMediaPath> path{LIBRARIES::CMediaPath::Parse(drama->GetPath())};
  ASSERT_TRUE(path);
  EXPECT_EQ("Drama", path->GetId());
  MEDIA::CLibraryQuery rules;
  ASSERT_TRUE(rules.LoadFromJson(path->GetFilter()));
  EXPECT_EQ(1u, rules.GetRules().size());
  EXPECT_FALSE(rules.IsGrouped());
}

TEST_F(TestSmartPlaylistDirectoryBackends, ABackendIsAskedForTheGroupWithoutItInTheQuery)
{
  m_remote->listed = {Remote(MEDIA::TYPE::ACTOR, "p1", "Bob Actor")};

  CFileItemList items;
  ASSERT_TRUE(XFILE::CSmartPlaylistDirectory::GetDirectory(
      Playlist("movies", R"(,"group":{"type":"actors"})"), items));
  ASSERT_FALSE(m_remote->requests.empty());
  EXPECT_EQ((LIBRARIES::Kind{LIBRARIES::Facet::PERSON, "actor"}), m_remote->requests.back().kind);
  EXPECT_FALSE(m_remote->queries.back());

  CFileItemList narrowed;
  ASSERT_TRUE(XFILE::CSmartPlaylistDirectory::GetDirectory(
      Playlist("movies", R"(,"group":{"type":"genres"})" + OneRule("title")), narrowed));
  const std::optional<MEDIA::CLibraryQuery>& query{m_remote->queries.back()};
  ASSERT_TRUE(query);
  EXPECT_FALSE(query->IsGrouped());
  EXPECT_EQ(1u, query->GetRules().size());
}

TEST_F(TestSmartPlaylistDirectoryBackends, PeopleLeadToTheirBackend)
{
  m_remote->listed = {Remote(MEDIA::TYPE::ACTOR, "p1", "Bob Actor")};

  CFileItemList items;
  ASSERT_TRUE(XFILE::CSmartPlaylistDirectory::GetDirectory(
      Playlist("movies", R"(,"group":{"type":"actors"})"), items));
  const auto bob{Labelled(items, "Bob Actor")};
  ASSERT_TRUE(bob);
  EXPECT_EQ("media://backends/library.backend.fake/srv/content/movies/person/p1/role/actor/",
            bob->GetPath());
}

TEST_F(TestSmartPlaylistDirectoryBackends, AFilterNodeKeepsItsPathWhileAnotherBackendServesIt)
{
  // As at startup: library:// looks for the profile's own nodes first
  const auto profileManager{CServiceBroker::GetSettingsComponent()->GetProfileManager()};
  ASSERT_TRUE(profileManager);
  XFILE::IDirectory::RegisterProfileManager(*profileManager);

  XFILE::CLibraryDirectory directory;
  CFileItemList combined;
  ASSERT_TRUE(directory.GetDirectory(CURL{"library://video/movies/titles.xml/"}, combined));
  // Not the local library's path: refreshing the listing lists from every backend again
  EXPECT_FALSE(combined.GetPath().starts_with("videodb://")) << combined.GetPath();
  EXPECT_EQ((std::vector<std::string>{"Movie one", "Movie two", "Remote movie"}),
            SortedLabels(combined));

  CServiceBroker::GetLibraryManager().Unregister(REMOTE);
  CFileItemList local;
  ASSERT_TRUE(directory.GetDirectory(CURL{"library://video/movies/titles.xml/"}, local));
  EXPECT_TRUE(local.GetPath().starts_with("videodb://movies/titles/")) << local.GetPath();
}

namespace
{
//! Album artists, a guest on a song of an album, and a composer
class TestSmartPlaylistDirectoryRoles : public TestSmartPlaylistDirectory
{
protected:
  void SetUp() override
  {
    TestSmartPlaylistDirectory::SetUp();
    const int song{m_library.AddSong("Song three", "Album one", "Guest")};
    ASSERT_GT(song, 0);
    ASSERT_GT(m_library.Music().AddSongContributor(song, "Composer", "Writer one", ""), 0);
  }

  std::vector<std::string> Artists(const std::string& roles)
  {
    CFileItemList items;
    EXPECT_TRUE(XFILE::CSmartPlaylistDirectory::GetDirectory(
        Playlist(MEDIA::CONTENT::ARTISTS,
                 roles.empty() ? ""
                               : R"(,"rules":{"and":[{"field":"role","operator":"is","value":[)" +
                                     roles + "]}]}"),
        items));
    return SortedLabels(items);
  }
};
} // namespace

TEST_F(TestSmartPlaylistDirectoryRoles, ARoleRuleNamesAlbumArtists)
{
  EXPECT_EQ((std::vector<std::string>{"Artist one", "Artist two"}), Artists(R"("AlbumArtist")"));
  EXPECT_EQ((std::vector<std::string>{"Artist one", "Artist two", "Guest"}),
            Artists(R"("Artist","AlbumArtist")"));
  EXPECT_EQ((std::vector<std::string>{"Writer one"}), Artists(R"("Composer")"));
}

TEST_F(TestSmartPlaylistDirectoryRoles, AnArtistQueryWithoutARoleRuleListsEveryRole)
{
  EXPECT_EQ((std::vector<std::string>{"Artist one", "Artist two", "Guest", "Writer one"}),
            Artists(""));

  CFileItemList items;
  ASSERT_TRUE(
      XFILE::CSmartPlaylistDirectory::GetDirectory(Playlist(MEDIA::CONTENT::ARTISTS), items));
  EXPECT_EQ("musicdb://artists/?albumartistsonly=false&role=all", DbPath(items));
}

TEST_F(TestSmartPlaylistDirectoryRoles, ArtistsGroupedByRoleListTheRoles)
{
  CFileItemList items;
  ASSERT_TRUE(XFILE::CSmartPlaylistDirectory::GetDirectory(
      Playlist(MEDIA::CONTENT::ARTISTS, R"(,"group":{"type":"roles"})"), items));
  EXPECT_EQ((std::vector<std::string>{"Artist", "Composer"}), SortedLabels(items));
  EXPECT_EQ(MEDIA::CONTENT::ROLES, items.GetContent());
}

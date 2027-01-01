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
#include "filesystem/File.h"
#include "filesystem/MediaDirectory.h"
#include "library/LibraryManager.h"
#include "library/LibraryRelated.h"
#include "library/LibraryVariants.h"
#include "library/MediaPath.h"
#include "library/PlaybackOption.h"
#include "library/test/FakeLibraryBackend.h"
#include "media/LibraryItemReference.h"
#include "media/LibraryItemSource.h"
#include "media/LibraryQuery.h"
#include "resources/LocalizeStrings.h"
#include "resources/ResourcesComponent.h"
#include "settings/AdvancedSettings.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "test/TestLibrary.h"
#include "test/TestUtils.h"
#include "utils/ItemProperties.h"
#include "utils/URIUtils.h"
#include "video/VideoDatabase.h"
#include "video/VideoInfoTag.h"

#include <algorithm>

#include <gtest/gtest.h>

using namespace KODI;
using KODI::LIBRARIES::CMediaPath;
using KODI::LIBRARIES::TEST::CFakeLibraryBackend;

namespace
{
constexpr auto BACKEND = "library.backend.fake/srv1";

class TestMediaDirectory : public ::testing::Test
{
protected:
  void SetUp() override { CServiceBroker::GetLibraryManager().Register(m_backend); }
  void TearDown() override { CServiceBroker::GetLibraryManager().Unregister(BACKEND); }

  static std::vector<std::string> Paths(const CFileItemList& items)
  {
    std::vector<std::string> paths;
    for (const auto& item : items)
      paths.push_back(item->GetPath());
    return paths;
  }

  std::shared_ptr<CFileItem> Listed(MEDIA::TYPE type, const std::string& id, std::string path = {})
  {
    auto item{std::make_shared<CFileItem>(path, false)};
    item->SetLabel(id);
    MEDIA::SetReference(*item, {BACKEND, type, id});
    m_backend->listed.push_back(item);
    return item;
  }

  static std::vector<std::string> Labels(const CFileItemList& items)
  {
    std::vector<std::string> labels;
    for (const auto& item : items)
      labels.push_back(item->GetLabel());
    return labels;
  }

  bool List(const std::string& path, CFileItemList& items)
  {
    XFILE::CMediaDirectory directory;
    return directory.GetDirectory(CURL{path}, items);
  }

  std::shared_ptr<CFakeLibraryBackend> m_backend{std::make_shared<CFakeLibraryBackend>(BACKEND)};
};
} // namespace

TEST_F(TestMediaDirectory, ListsTheBackends)
{
  CFileItemList items;
  ASSERT_TRUE(List("media://backends/", items));
  EXPECT_EQ((std::vector<std::string>{"media://backends/database/video/",
                                      "media://backends/database/music/",
                                      "media://backends/library.backend.fake/srv1/"}),
            Paths(items));
}

TEST_F(TestMediaDirectory, TheDatabasesItemsKeepTheirPaths)
{
  CTestLibrary library{"TestMediaDirectory"};
  const int idMovie{library.AddMovie("Movie one")};
  ASSERT_GT(idMovie, 0);

  CFileItemList items;
  ASSERT_TRUE(List("media://backends/database/video/content/movies/movie/", items));
  ASSERT_EQ(1, items.Size());
  EXPECT_EQ(idMovie, items[0]->GetVideoInfoTag()->m_iDbId);
  EXPECT_FALSE(items[0]->GetPath().starts_with("media://"));
}

TEST_F(TestMediaDirectory, TheVariantsOfALocalMovieAreListedByItsLibrary)
{
  CTestLibrary library{"TestMediaDirectoryVariants"};
  const int idMovie{library.AddMovie("Movie one")};
  const int cut{library.Video().AddVideoVersionType("Director's Cut", VideoAssetTypeOwner::USER,
                                                    VideoAssetType::VERSION)};
  CFileItem version{"/videos/movies/Movie one DC.mkv", false};
  ASSERT_TRUE(library.Video().AddVideoAsset(VideoDbContentType::MOVIES, idMovie, cut,
                                            VideoAssetType::VERSION, version));

  CFileItemList items;
  ASSERT_TRUE(List(
      CMediaPath::VariantsPath({"database/video", MEDIA::TYPE::MOVIE, std::to_string(idMovie)}),
      items));
  ASSERT_EQ(2, items.Size()) << "the movie's two versions, which play their own files";
  std::vector<std::string> files;
  for (const auto& item : items)
    files.push_back(item->GetDynPath());
  std::ranges::sort(files);
  EXPECT_EQ(
      (std::vector<std::string>{"/videos/movies/Movie one DC.mkv", "/videos/movies/Movie one.mkv"}),
      files);
}

TEST_F(TestMediaDirectory, ListsTheSectionsABackendServes)
{
  CFileItemList items;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/content/", items));
  EXPECT_EQ(
      (std::vector<std::string>{"media://backends/library.backend.fake/srv1/content/movies/",
                                "media://backends/library.backend.fake/srv1/content/tvshows/",
                                "media://backends/library.backend.fake/srv1/content/musicvideos/"}),
      Paths(items));
}

TEST_F(TestMediaDirectory, ASectionListsItsCategoryTypesAsEntries)
{
  CFileItemList items;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/content/movies/", items));
  const std::vector<std::string> paths{Paths(items)};
  const auto genres{std::ranges::find(
      paths, "media://backends/library.backend.fake/srv1/content/movies/category/genre/")};
  ASSERT_NE(paths.end(), genres);
  EXPECT_EQ(CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(135),
            items[genres - paths.begin()]->GetLabel());
  EXPECT_EQ(paths.end(),
            std::ranges::find(
                paths, "media://backends/library.backend.fake/srv1/content/movies/category/"))
      << "flattened: the types, not their node";

  CFileItemList types;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/content/movies/category/", types));
  EXPECT_EQ((std::vector<std::string>{
                "media://backends/library.backend.fake/srv1/content/movies/category/genre/",
                "media://backends/library.backend.fake/srv1/content/movies/category/studio/",
                "media://backends/library.backend.fake/srv1/content/movies/category/country/"}),
            Paths(types));
  EXPECT_EQ("category", types.GetProperty(LIBRARIES::LISTING_PROPERTY::KIND).asString());
  EXPECT_TRUE(m_backend->requests.empty()) << "the declaration, not the backend, names them";
}

TEST_F(TestMediaDirectory, ABackendListsOnlyTheContentTypesItServes)
{
  const auto movies{std::make_shared<CFakeLibraryBackend>("library.backend.fake/movies",
                                                          std::vector<std::string>{"movies"})};
  CServiceBroker::GetLibraryManager().Register(movies);
  CFileItemList items;
  const bool listed{List("media://backends/library.backend.fake/movies/content/", items)};
  CServiceBroker::GetLibraryManager().Unregister("library.backend.fake/movies");

  ASSERT_TRUE(listed);
  EXPECT_EQ(
      (std::vector<std::string>{"media://backends/library.backend.fake/movies/content/movies/"}),
      Paths(items));
}

TEST_F(TestMediaDirectory, ABackendLeavesOutTheContentTypesItHasNothingOf)
{
  const auto backend{std::make_shared<CFakeLibraryBackend>("library.backend.fake/some")};
  backend->hasContentOf[LIBRARIES::Content::MUSIC_VIDEOS] = false;
  backend->hasContentOf[LIBRARIES::Content::MOVIES] = true;
  CServiceBroker::GetLibraryManager().Register(backend);
  CFileItemList items;
  const bool listed{List("media://backends/library.backend.fake/some/content/", items)};
  CServiceBroker::GetLibraryManager().Unregister("library.backend.fake/some");

  ASSERT_TRUE(listed);
  // TV shows it can't tell about stay
  EXPECT_EQ(
      (std::vector<std::string>{"media://backends/library.backend.fake/some/content/movies/",
                                "media://backends/library.backend.fake/some/content/tvshows/"}),
      Paths(items));
}

TEST_F(TestMediaDirectory, NodesWithAnIdentityGetTheirIdentityPath)
{
  // A path a backend sets is replaced
  Listed(MEDIA::TYPE::TV_SHOW, "s1", "http://server/shows/s1?token=secret");

  CFileItemList items;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/content/tvshows/tvshow/", items));

  ASSERT_EQ(1u, m_backend->requests.size());
  EXPECT_EQ(MEDIA::TYPE::TV_SHOW, m_backend->requests[0].kind.type);
  EXPECT_FALSE(m_backend->requests[0].parent);
  EXPECT_EQ(
      (std::vector<std::string>{"media://backends/library.backend.fake/srv1/items/tvshow/s1/"}),
      Paths(items));
  EXPECT_TRUE(items[0]->IsFolder());
  EXPECT_EQ(items[0]->GetPath(), items[0]->GetDynPath());
  EXPECT_EQ("tvshows", items.GetContent());
}

TEST_F(TestMediaDirectory, DrillingIntoAnItemListsItsChildren)
{
  Listed(MEDIA::TYPE::SEASON, "se1");

  CFileItemList items;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/items/tvshow/s1/", items));
  ASSERT_EQ(1u, m_backend->requests.size());
  EXPECT_EQ(MEDIA::TYPE::SEASON, m_backend->requests[0].kind.type);
  EXPECT_EQ((MEDIA::ItemReference{BACKEND, MEDIA::TYPE::TV_SHOW, "s1"}),
            m_backend->requests[0].parent->reference);
  EXPECT_EQ(
      (std::vector<std::string>{"media://backends/library.backend.fake/srv1/items/season/se1/"}),
      Paths(items));
}

TEST_F(TestMediaDirectory, AnItemsExtrasLeadToTheirIdentityPaths)
{
  LIBRARIES::SetRelatedType(*Listed(MEDIA::TYPE::EXTRA, "x1"), "trailer", 1);
  LIBRARIES::SetRelatedType(*Listed(MEDIA::TYPE::EXTRA_FOLDER, "f1"), "extra", 0);
  Listed(MEDIA::TYPE::MOVIE, "m1")->SetLabel("Backend Movie");

  CFileItemList items;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/items/movie/m1/extra/", items));
  EXPECT_EQ("Backend Movie", items.GetLabel()) << "named after the item";
  EXPECT_EQ(
      (std::vector<std::string>{"media://backends/library.backend.fake/srv1/items/extrafolder/f1/",
                                "media://backends/library.backend.fake/srv1/items/extra/x1"}),
      Paths(items));
  EXPECT_TRUE(items[0]->IsFolder());
  EXPECT_FALSE(items[1]->IsFolder());
}

TEST_F(TestMediaDirectory, AnItemsRelationsAreItsHoldersThenItsRelatedItems)
{
  const auto episode{Listed(MEDIA::TYPE::EPISODE, "e1")};
  episode->SetLabel("Backend Episode");
  MEDIA::SetHolders(*episode,
                    {{BACKEND, MEDIA::TYPE::SEASON, "se1"}, {BACKEND, MEDIA::TYPE::TV_SHOW, "s1"}});
  LIBRARIES::SetHasRelated(*episode, true);
  Listed(MEDIA::TYPE::TV_SHOW, "s1");
  Listed(MEDIA::TYPE::SEASON, "se1");
  LIBRARIES::SetRelatedType(*Listed(MEDIA::TYPE::EPISODE, "e9"), "spinoff");
  LIBRARIES::SetRelatedType(*Listed(MEDIA::TYPE::EXTRA, "x1"), "trailer", 1);

  CFileItemList items;
  ASSERT_TRUE(
      List("media://backends/library.backend.fake/srv1/items/episode/e1/relations/", items));
  EXPECT_EQ("Backend Episode", items.GetLabel()) << "named after the item";
  EXPECT_EQ(
      (std::vector<std::string>{"media://backends/library.backend.fake/srv1/items/season/se1/",
                                "media://backends/library.backend.fake/srv1/items/tvshow/s1/",
                                "media://backends/library.backend.fake/srv1/items/episode/e9"}),
      Paths(items))
      << "the holders nearest first, then the related items; no extras";
  std::vector<std::string> relations;
  for (const auto& item : items)
    relations.push_back(LIBRARIES::RelationOf(*item).value_or(""));
  EXPECT_EQ((std::vector<std::string>{"season", "tvshow", "spinoff"}), relations);

  CFileItemList show;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/items/episode/e1/relations/"
                   "?relation=tvshow",
                   show));
  EXPECT_EQ(
      (std::vector<std::string>{"media://backends/library.backend.fake/srv1/items/tvshow/s1/"}),
      Paths(show));
}

TEST_F(TestMediaDirectory, AnItemWithoutRelationsListsNone)
{
  Listed(MEDIA::TYPE::MOVIE, "m1");

  CFileItemList items;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/items/movie/m1/relations/", items));
  EXPECT_TRUE(items.IsEmpty());
}

TEST_F(TestMediaDirectory, AnExtrasFolderListsItsExtrasAndFolders)
{
  Listed(MEDIA::TYPE::EXTRA, "x1");
  Listed(MEDIA::TYPE::EXTRA_FOLDER, "f2");
  Listed(MEDIA::TYPE::EXTRA_FOLDER, "f1")->SetLabel("Behind the Scenes");

  CFileItemList items;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/items/extrafolder/f1/", items));
  EXPECT_EQ("Behind the Scenes", items.GetLabel());
  EXPECT_EQ((MEDIA::ItemReference{BACKEND, MEDIA::TYPE::EXTRA_FOLDER, "f1"}),
            m_backend->requests.back().parent->reference);
  EXPECT_EQ((std::vector<std::string>{
                "media://backends/library.backend.fake/srv1/items/extra/x1",
                "media://backends/library.backend.fake/srv1/items/extrafolder/f2/",
                "media://backends/library.backend.fake/srv1/items/extrafolder/f1/"}),
            Paths(items));
}

TEST_F(TestMediaDirectory, AnItemsChildrenAreNamedAfterTheItem)
{
  Listed(MEDIA::TYPE::SEASON, "se1");
  Listed(MEDIA::TYPE::TV_SHOW, "s1")->SetLabel("Backend Show");

  CFileItemList items;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/items/tvshow/s1/", items));
  EXPECT_EQ("Backend Show", items.GetLabel());
  // The item alone, with nothing but what every listing gives
  ASSERT_EQ(1u, m_backend->itemsAsked.size());
  EXPECT_EQ((MEDIA::ItemReference{BACKEND, MEDIA::TYPE::TV_SHOW, "s1"}),
            m_backend->itemsAsked[0].first);
  EXPECT_TRUE(m_backend->itemsAsked[0].second.empty());
}

TEST_F(TestMediaDirectory, AnItemsChildrenHaveTheItemsArt)
{
  Listed(MEDIA::TYPE::SEASON, "se1");
  Listed(MEDIA::TYPE::TV_SHOW, "s1")
      ->SetArt({{"poster", "http://server/show.jpg"}, {"fanart", "http://server/fan.jpg"}});

  CFileItemList items;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/items/tvshow/s1/", items));
  EXPECT_EQ("http://server/show.jpg", items.GetArt("poster"));
  EXPECT_EQ("http://server/fan.jpg", items.GetArt("fanart"));
  EXPECT_EQ("http://server/show.jpg", items.GetArt("tvshow.poster"));
  EXPECT_EQ("http://server/fan.jpg", items.GetArt("tvshow.fanart"));
  EXPECT_EQ("http://server/show.jpg", items.GetArt("thumb"));
}

TEST_F(TestMediaDirectory, ATVShowsChildrenHaveTheShowsTitleAndPlot)
{
  Listed(MEDIA::TYPE::SEASON, "se1");
  const auto show{Listed(MEDIA::TYPE::TV_SHOW, "s1")};
  show->GetVideoInfoTag()->SetMediaType(MEDIA::TYPE::TV_SHOW);
  show->GetVideoInfoTag()->SetTitle("Backend Show");
  show->GetVideoInfoTag()->SetPlot("What happens");

  CFileItemList items;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/items/tvshow/s1/", items));
  EXPECT_EQ("Backend Show", items.GetProperty("showtitle").asString());
  EXPECT_EQ("What happens", items.GetProperty("showplot").asString());
}

TEST_F(TestMediaDirectory, ASeasonsChildrenHaveItsShowsTitleOtherNodesNone)
{
  Listed(MEDIA::TYPE::EPISODE, "e1");
  const auto season{Listed(MEDIA::TYPE::SEASON, "se1")};
  season->GetVideoInfoTag()->m_strShowTitle = "Backend Show";
  const auto set{Listed(MEDIA::TYPE::VIDEO_COLLECTION, "c1")};
  set->GetVideoInfoTag()->m_strShowTitle = "Not a show";

  CFileItemList items;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/items/season/se1/", items));
  EXPECT_EQ("Backend Show", items.GetProperty("showtitle").asString());

  CFileItemList movies;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/items/set/c1/", movies));
  EXPECT_FALSE(movies.HasProperty("showtitle")) << "a set is no show, nor held by one";
}

TEST_F(TestMediaDirectory, AnItemsChildrenLeadUpToItsHolder)
{
  Listed(MEDIA::TYPE::EPISODE, "e1");
  const auto season{Listed(MEDIA::TYPE::SEASON, "se1")};
  MEDIA::SetHolders(*season, {{"library.backend.fake/srv1", MEDIA::TYPE::TV_SHOW, "s1"}});
  Listed(MEDIA::TYPE::VIDEO_COLLECTION, "c1");

  CFileItemList episodes;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/items/season/se1/", episodes));
  EXPECT_EQ("media://backends/library.backend.fake/srv1/items/tvshow/s1/",
            episodes.GetProperty(ITEM::PROPERTY::PARENT_PATH).asString());

  CFileItemList movies;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/items/set/c1/", movies));
  EXPECT_FALSE(movies.HasProperty(ITEM::PROPERTY::PARENT_PATH))
      << "a set without a holder leads up as its path does";
}

TEST_F(TestMediaDirectory, AlbumsShowTheAlbumCoverAsTheMusicLibrarysDo)
{
  const auto music{std::make_shared<CFakeLibraryBackend>("library.backend.fake/music",
                                                         std::vector<std::string>{"music"})};
  auto album{std::make_shared<CFileItem>("Album")};
  MEDIA::SetReference(*album, {"library.backend.fake/music", MEDIA::TYPE::ALBUM, "al1"});
  music->listed = {album};
  CServiceBroker::GetLibraryManager().Register(music);
  CFileItemList items;
  const bool listed{
      List("media://backends/library.backend.fake/music/content/music/album/", items)};
  CServiceBroker::GetLibraryManager().Unregister("library.backend.fake/music");
  ASSERT_TRUE(listed);
  ASSERT_EQ(1, items.Size());
  EXPECT_EQ("DefaultAlbumCover.png", items[0]->GetArt("icon"));
}

TEST_F(TestMediaDirectory, PeopleOfVideosShowAsTheVideoLibrarysPeopleOfTheirRole)
{
  const auto person{Listed(MEDIA::TYPE::PERSON, "p1")};
  person->GetVideoInfoTag()->SetMediaType(MEDIA::TYPE::PERSON);

  CFileItemList directors;
  ASSERT_TRUE(
      List("media://backends/library.backend.fake/srv1/content/movies/role/director/", directors));
  ASSERT_EQ(1, directors.Size());
  EXPECT_EQ(MEDIA::TYPE::DIRECTOR, directors[0]->GetVideoInfoTag()->GetMediaType());
  EXPECT_EQ(MEDIA::TYPE::PERSON, MEDIA::ReferenceOf(*directors[0])->type) << "still the person";
  EXPECT_EQ("DefaultDirector.png", directors[0]->GetArt("icon")) << "not a folder's icon";

  CFileItemList everyone;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/content/movies/person/", everyone));
  ASSERT_EQ(1, everyone.Size());
  EXPECT_EQ(MEDIA::TYPE::ACTOR, everyone[0]->GetVideoInfoTag()->GetMediaType())
      << "any role, as the video library lists its cast";

  CFileItemList artists;
  ASSERT_TRUE(
      List("media://backends/library.backend.fake/srv1/content/musicvideos/role/artist/", artists));
  ASSERT_EQ(1, artists.Size());
  EXPECT_EQ(MEDIA::TYPE::ACTOR, artists[0]->GetVideoInfoTag()->GetMediaType())
      << "the actors of music videos, as the video library lists their artists";
  EXPECT_EQ("artist", artists[0]->GetProperty("musicvideomediatype").asString());
  EXPECT_EQ("DefaultArtist.png", artists[0]->GetArt("icon"));
}

TEST_F(TestMediaDirectory, AnItemTheBackendCantFindLeavesTheBackendsName)
{
  Listed(MEDIA::TYPE::SEASON, "se1");

  CFileItemList items;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/items/tvshow/s1/", items));
  EXPECT_EQ(std::string{"Fake "} + BACKEND, items.GetLabel());
}

TEST_F(TestMediaDirectory, AnItemKnownOnlyByItsPathLoadsItsDetailsFromItsBackend)
{
  const auto season{Listed(MEDIA::TYPE::SEASON, "se1")};
  season->GetVideoInfoTag()->SetMediaType(MEDIA::TYPE::SEASON);

  // As a favourite knows it
  CFileItem item{"media://backends/library.backend.fake/srv1/items/season/se1/", true};
  ASSERT_TRUE(item.LoadDetails());
  EXPECT_EQ("se1", item.GetLabel());
  EXPECT_EQ((MEDIA::ItemReference{BACKEND, MEDIA::TYPE::SEASON, "se1"}), MEDIA::ReferenceOf(item));
  EXPECT_EQ(MEDIA::TYPE::SEASON, item.GetVideoInfoTag()->GetMediaType());

  CFileItem unknown{"media://backends/library.backend.fake/srv1/items/season/se9/", true};
  EXPECT_FALSE(unknown.LoadDetails());
}

TEST_F(TestMediaDirectory, PlayableItemsAreFiles)
{
  Listed(MEDIA::TYPE::MOVIE, "m1");

  CFileItemList items;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/content/movies/movie/", items));
  EXPECT_EQ((std::vector<std::string>{"media://backends/library.backend.fake/srv1/items/movie/m1"}),
            Paths(items));
  EXPECT_FALSE(items[0]->IsFolder());
}

TEST_F(TestMediaDirectory, ValuesGetThePathBelowTheirNode)
{
  Listed(MEDIA::TYPE::GENRE, "g1");

  CFileItemList items;
  ASSERT_TRUE(
      List("media://backends/library.backend.fake/srv1/content/movies/category/genre/", items));
  EXPECT_EQ((std::vector<std::string>{
                "media://backends/library.backend.fake/srv1/content/movies/category/genre/g1/"}),
            Paths(items));
  EXPECT_TRUE(items[0]->IsFolder());
}

TEST_F(TestMediaDirectory, ItemsWithoutAReferenceAreLeftOut)
{
  m_backend->labels = {"No reference"};
  auto foreign{std::make_shared<CFileItem>("", false)};
  MEDIA::SetReference(*foreign, {"other/1", MEDIA::TYPE::MOVIE, "m1"});
  m_backend->listed.push_back(foreign);

  CFileItemList items;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/content/movies/movie/", items));
  EXPECT_EQ(0, items.Size());
}

TEST_F(TestMediaDirectory, PassesTheQuery)
{
  Listed(MEDIA::TYPE::MOVIE, "m1");

  CFileItemList items;
  ASSERT_TRUE(
      List("media://backends/library.backend.fake/srv1/content/movies/movie/"
           "?filter=%7B%22type%22%3A%22movies%22%2C%22rules%22%3A%7B%22and%22%3A%5B%7B%22field%22%"
           "3A%22title%22%2C%22operator%22%3A%22is%22%2C%22value%22%3A%22A%22%7D%5D%7D%7D",
           items));
  ASSERT_EQ(1u, m_backend->requests.size());
  ASSERT_TRUE(m_backend->queries[0]);
  EXPECT_EQ(1u, m_backend->queries[0]->GetRules().size());
}

TEST_F(TestMediaDirectory, PassesTheDetailsTheCallerWants)
{
  Listed(MEDIA::TYPE::MOVIE, "m1");

  CFileItemList items;
  items.SetProperty(ITEM::PROPERTY::SET_VIDEODB_DETAILS, VideoDbDetailsCast | VideoDbDetailsStream);
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/content/movies/movie/", items));
  ASSERT_EQ(1u, m_backend->requests.size());
  EXPECT_EQ((std::set{LIBRARIES::Detail::PEOPLE, LIBRARIES::Detail::STREAM_DETAILS}),
            m_backend->requests[0].details);

  // and in a combined listing
  CFileItemList combined;
  combined.SetProperty(ITEM::PROPERTY::SET_VIDEODB_DETAILS, VideoDbDetailsUniqueID);
  ASSERT_TRUE(List("media://movies/movie/", combined));
  ASSERT_EQ(2u, m_backend->requests.size());
  EXPECT_EQ((std::set{LIBRARIES::Detail::EXTERNAL_IDS}), m_backend->requests[1].details);
}

TEST_F(TestMediaDirectory, UnknownBackend)
{
  CFileItemList items;
  EXPECT_FALSE(List("media://backends/other/1/content/", items));
}

TEST_F(TestMediaDirectory, TheRootListsTheSectionsAndTheBackends)
{
  CFileItemList items;
  ASSERT_TRUE(List("media://", items));
  EXPECT_EQ((std::vector<std::string>{"media://movies/", "media://tvshows/", "media://musicvideos/",
                                      "media://music/", "media://backends/"}),
            Paths(items));
}

TEST_F(TestMediaDirectory, CombinedValuesAreKeyedByName)
{
  auto genre{Listed(MEDIA::TYPE::GENRE, "g1")};
  genre->SetLabel("Science Fiction");

  CFileItemList items;
  ASSERT_TRUE(List("media://movies/category/genre/", items));
  EXPECT_EQ((std::vector<std::string>{"media://movies/category/genre/Science%20Fiction/"}),
            Paths(items));
  EXPECT_TRUE(items[0]->IsFolder());
}

TEST_F(TestMediaDirectory, ACombinedPersonLeadsToTheirBackend)
{
  auto actor{Listed(MEDIA::TYPE::ACTOR, "p2")};
  actor->SetLabel("Bob Actor");

  CFileItemList items;
  ASSERT_TRUE(List("media://movies/role/actor/", items));
  EXPECT_EQ((std::vector<std::string>{
                "media://backends/library.backend.fake/srv1/content/movies/person/p2/role/actor/"}),
            Paths(items));
  EXPECT_TRUE(items[0]->IsFolder());

  // A filtered listing's person is narrowed the same way
  CMediaPath filtered{*CMediaPath::Parse("media://movies/role/actor/")};
  filtered.SetFilter(
      R"({"type":"movies","rules":{"and":[{"field":"year","operator":"is","value":"2002"}]}})");
  CFileItemList narrowed;
  ASSERT_TRUE(List(filtered.ToString(), narrowed));
  ASSERT_EQ(1, narrowed.Size());
  const std::optional<CMediaPath> path{CMediaPath::Parse(narrowed[0]->GetPath())};
  ASSERT_TRUE(path);
  EXPECT_EQ("library.backend.fake/srv1", path->GetBackend());
  EXPECT_EQ(filtered.GetFilter(), path->GetFilter());
}

TEST_F(TestMediaDirectory, CombinedItemsKeepTheirBackendsPaths)
{
  CTestLibrary library{"TestMediaDirectoryCombined"};
  const int idMovie{library.AddMovie("Local movie")};
  ASSERT_GT(idMovie, 0);
  Listed(MEDIA::TYPE::MOVIE, "m1");
  Listed(MEDIA::TYPE::TV_SHOW, "s1");

  CFileItemList items;
  ASSERT_TRUE(List("media://movies/movie/", items));
  ASSERT_EQ(3, items.Size());
  EXPECT_EQ(idMovie, items[0]->GetVideoInfoTag()->m_iDbId);
  EXPECT_FALSE(items[0]->GetPath().starts_with("media://"));
  EXPECT_EQ("media://backends/library.backend.fake/srv1/items/movie/m1", items[1]->GetPath());
  EXPECT_EQ("media://backends/library.backend.fake/srv1/items/tvshow/s1/", items[2]->GetPath());
}

TEST_F(TestMediaDirectory, ACombinedValueListsWhatEveryBackendHasOfIt)
{
  Listed(MEDIA::TYPE::MOVIE, "m1");

  CFileItemList items;
  ASSERT_TRUE(List("media://movies/category/genre/Drama/?id=tmdb%3a18", items));
  ASSERT_EQ(1u, m_backend->requests.size());
  ASSERT_TRUE(m_backend->requests[0].parent);
  EXPECT_EQ("Drama", m_backend->requests[0].parent->reference.id);
  EXPECT_EQ((MEDIA::ExternalIds{{"tmdb", "18"}}), m_backend->requests[0].parent->externalIds);
  EXPECT_EQ((std::vector<std::string>{"media://backends/library.backend.fake/srv1/items/movie/m1"}),
            Paths(items));
}

TEST_F(TestMediaDirectory, ACombinedCategoryValueNamesItsExternalId)
{
  const auto drama{Listed(MEDIA::TYPE::NONE, "g18")};
  drama->SetLabel("Drama");
  MEDIA::SetExternalIds(*drama, {{"tmdb", "18"}, {"imdb", "x"}});
  Listed(MEDIA::TYPE::NONE, "Comedy");

  CFileItemList items;
  ASSERT_TRUE(List("media://movies/category/genre/", items));
  EXPECT_EQ(
      (std::vector<std::string>{"media://movies/category/genre/Drama/?id=imdb%3ax&id=tmdb%3a18",
                                "media://movies/category/genre/Comedy/"}),
      Paths(items))
      << "with every external id; one without stays by its text";
}

TEST_F(TestMediaDirectory, AValueNamesItsListing)
{
  Listed(MEDIA::TYPE::MOVIE, "m1");

  CFileItemList combined;
  ASSERT_TRUE(List("media://movies/category/genre/Drama/", combined));
  EXPECT_EQ("Drama", combined.GetLabel());
  CFileItemList own;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/content/movies/year/1999/", own));
  EXPECT_EQ("1999", own.GetLabel());
  EXPECT_TRUE(m_backend->itemsAsked.empty());
}

TEST_F(TestMediaDirectory, WhatAPersonWasInIsNamedAfterThePerson)
{
  Listed(MEDIA::TYPE::MOVIE, "m1");
  Listed(MEDIA::TYPE::PERSON, "p1")->SetLabel("Anna Director");

  CFileItemList items;
  ASSERT_TRUE(List(
      "media://backends/library.backend.fake/srv1/content/movies/person/p1/role/director/", items));
  EXPECT_EQ("Anna Director", items.GetLabel());
  ASSERT_EQ(1u, m_backend->itemsAsked.size());
  EXPECT_EQ((MEDIA::ItemReference{BACKEND, MEDIA::TYPE::PERSON, "p1"}),
            m_backend->itemsAsked[0].first);
}

TEST_F(TestMediaDirectory, ListedPeopleLeadToWhatTheyWereIn)
{
  Listed(MEDIA::TYPE::PERSON, "p1");

  CFileItemList items;
  ASSERT_TRUE(
      List("media://backends/library.backend.fake/srv1/content/movies/role/director/", items));
  EXPECT_EQ(
      (std::vector<std::string>{
          "media://backends/library.backend.fake/srv1/content/movies/person/p1/role/director/"}),
      Paths(items));
}

TEST_F(TestMediaDirectory, ALocalOnlySectionIsTheLocalLibrarysListing)
{
  CTestLibrary library{"TestMediaDirectoryLocalOnly"};
  ASSERT_GT(library.AddMovie("Local movie"), 0);

  // The fake backend serves video only
  CFileItemList music;
  ASSERT_TRUE(List("media://music/song/", music));
  EXPECT_EQ("musicdb://songs/", music.GetPath());

  CServiceBroker::GetLibraryManager().Unregister(BACKEND);
  CFileItemList movies;
  const bool listed{List("media://movies/movie/", movies)};
  CServiceBroker::GetLibraryManager().Register(m_backend);
  ASSERT_TRUE(listed);
  EXPECT_EQ("videodb://movies/titles/", movies.GetPath());
  EXPECT_EQ((std::vector<std::string>{"Local movie"}), Labels(movies));
  EXPECT_TRUE(m_backend->requests.empty());
}

TEST_F(TestMediaDirectory, AnUnavailableBackendStaysListedMarkedUnavailable)
{
  Listed(MEDIA::TYPE::MOVIE, "m1");
  m_backend->available = false;

  CFileItemList backends;
  ASSERT_TRUE(List("media://backends/", backends));
  ASSERT_EQ(3, backends.Size());
  EXPECT_FALSE(backends[0]->HasProperty(KODI::MEDIA::PROPERTY_UNAVAILABLE));
  EXPECT_TRUE(backends[2]->GetProperty(KODI::MEDIA::PROPERTY_UNAVAILABLE).asBoolean());
  EXPECT_EQ("library.backend.fake/srv1",
            backends[2]->GetProperty(KODI::MEDIA::PROPERTY_BACKEND).asString());

  CFileItemList sections;
  EXPECT_TRUE(List("media://backends/library.backend.fake/srv1/content/", sections));
  EXPECT_FALSE(sections.IsEmpty());

  CFileItemList movies;
  EXPECT_FALSE(List("media://backends/library.backend.fake/srv1/content/movies/movie/", movies));
  EXPECT_TRUE(m_backend->requests.empty()) << "an unavailable backend isn't asked";
}

TEST_F(TestMediaDirectory, ArtChoicesAreAskedFromTheBackend)
{
  m_backend->artChoices = {"http://server/p1.jpg"};
  m_backend->artFolders = {"tmdb/2"};
  CFileItemList items;
  ASSERT_TRUE(
      List(CMediaPath::ArtChoicesPath({BACKEND, MEDIA::TYPE::MOVIE, "m1"}, "poster"), items));
  EXPECT_EQ((std::pair<std::string, std::string>{"poster", ""}), m_backend->artChoicesAsked.at(0));
  ASSERT_EQ(2, items.Size());
  EXPECT_EQ("http://server/p1.jpg", items[0]->GetPath());
  EXPECT_EQ("http://server/p1.jpg", items[0]->GetArt("thumb"));
  EXPECT_TRUE(items[1]->IsFolder());
  EXPECT_EQ(CMediaPath::ArtChoicesPath({BACKEND, MEDIA::TYPE::MOVIE, "m1"}, "poster", "tmdb/2"),
            items[1]->GetPath());

  const std::string folder{items[1]->GetPath()};
  items.Clear();
  ASSERT_TRUE(List(folder, items));
  EXPECT_EQ((std::pair<std::string, std::string>{"poster", "tmdb/2"}),
            m_backend->artChoicesAsked.at(1));
}

TEST_F(TestMediaDirectory, AnItemPlaysFromTheSourceItsBackendResolves)
{
  const auto movie{Listed(MEDIA::TYPE::MOVIE, "m1")};
  MEDIA::SetSource(*movie, {"src-m1", MEDIA::SourceKind::FILE, "video/x-matroska"});
  m_backend->resolved = {{"http://server/m1.mkv", {{"X-Token", "abc"}}}};

  CFileItemList items;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/content/movies/movie/", items));
  ASSERT_EQ(1, items.Size());
  CFileItem item{*items[0]};
  EXPECT_EQ("video/x-matroska", item.GetMimeType()) << "known before it is resolved";

  XFILE::CMediaDirectory directory;
  ASSERT_TRUE(directory.Resolve(item));
  EXPECT_EQ(
      (std::pair<MEDIA::ItemReference, std::string>{{BACKEND, MEDIA::TYPE::MOVIE, "m1"}, "src-m1"}),
      m_backend->sourcesResolved.at(0));
  EXPECT_EQ("http://server/m1.mkv|X-Token=abc", item.GetDynPath());
  EXPECT_EQ("media://backends/library.backend.fake/srv1/items/movie/m1", item.GetPath());
  EXPECT_EQ("directplay", item.GetProperty(LIBRARIES::PLAY_METHOD_PROPERTY).asString());
}

TEST_F(TestMediaDirectory, AnItemPlaysFromTheFirstOptionItsBackendGives)
{
  const auto movie{Listed(MEDIA::TYPE::MOVIE, "m1")};
  MEDIA::SetSource(*movie, {"src-m1", MEDIA::SourceKind::FILE, ""});
  m_backend->resolved = {{"http://server/m1/master.m3u8", {}, LIBRARIES::PlayMethod::TRANSCODE},
                         {"http://server/m1.mkv", {}, LIBRARIES::PlayMethod::DIRECT_PLAY}};

  CFileItem item{"media://backends/library.backend.fake/srv1/items/movie/m1", false};
  XFILE::CMediaDirectory directory;
  ASSERT_TRUE(directory.Resolve(item));
  EXPECT_EQ("http://server/m1/master.m3u8", item.GetDynPath());
  EXPECT_EQ("transcode", item.GetProperty(LIBRARIES::PLAY_METHOD_PROPERTY).asString());
}

namespace
{
//! Maps a path as a server sees it to a folder of Kodi's, while it lives
class CScopedPathSubstitution
{
public:
  CScopedPathSubstitution(const std::string& from, const std::string& to)
    : m_substitutions(
          CServiceBroker::GetSettingsComponent()->GetAdvancedSettings()->m_pathSubstitutions)
  {
    m_substitutions.emplace_back(from, to);
  }
  ~CScopedPathSubstitution() { m_substitutions.pop_back(); }

  CScopedPathSubstitution(const CScopedPathSubstitution&) = delete;
  CScopedPathSubstitution& operator=(const CScopedPathSubstitution&) = delete;

private:
  std::vector<std::pair<std::string, std::string>>& m_substitutions;
};
} // namespace

TEST_F(TestMediaDirectory, ADirectPathPlaysTheFileKodiReachesByPathSubstitution)
{
  XFILE::CFile* file{XBMC_CREATETEMPFILE(".mkv")};
  ASSERT_NE(nullptr, file);
  const std::string local{XBMC_TEMPFILEPATH(file)};
  const CScopedPathSubstitution substitution{"/srv/media/", URIUtils::GetDirectory(local)};
  const auto movie{Listed(MEDIA::TYPE::MOVIE, "m1")};
  MEDIA::SetSource(*movie, {"src-m1", MEDIA::SourceKind::FILE, ""});
  m_backend->resolved = {
      {"/srv/media/" + URIUtils::GetFileName(local), {}, LIBRARIES::PlayMethod::DIRECT_PATH},
      {"http://server/m1.mkv", {}, LIBRARIES::PlayMethod::DIRECT_PLAY}};

  CFileItem item{"media://backends/library.backend.fake/srv1/items/movie/m1", false};
  XFILE::CMediaDirectory directory;
  const bool resolved{directory.Resolve(item)};
  XBMC_DELETETEMPFILE(file);
  ASSERT_TRUE(resolved);
  EXPECT_EQ(local, item.GetDynPath());
  EXPECT_EQ("directpath", item.GetProperty(LIBRARIES::PLAY_METHOD_PROPERTY).asString());
}

TEST_F(TestMediaDirectory, ADirectPathKodiDoesntReachGivesWayToTheNextOption)
{
  const auto movie{Listed(MEDIA::TYPE::MOVIE, "m1")};
  MEDIA::SetSource(*movie, {"src-m1", MEDIA::SourceKind::FILE, ""});
  m_backend->resolved = {
      {"/srv/media/not-mounted/m1.mkv", {}, LIBRARIES::PlayMethod::DIRECT_PATH},
      {"http://server/m1.mkv", {{"X-Token", "abc"}}, LIBRARIES::PlayMethod::DIRECT_PLAY}};

  CFileItem item{"media://backends/library.backend.fake/srv1/items/movie/m1", false};
  XFILE::CMediaDirectory directory;
  ASSERT_TRUE(directory.Resolve(item));
  EXPECT_EQ("http://server/m1.mkv|X-Token=abc", item.GetDynPath());
  EXPECT_EQ("directplay", item.GetProperty(LIBRARIES::PLAY_METHOD_PROPERTY).asString());

  m_backend->resolved.pop_back();
  CFileItem only{"media://backends/library.backend.fake/srv1/items/movie/m1", false};
  EXPECT_FALSE(directory.Resolve(only)) << "no option left";
}

TEST_F(TestMediaDirectory, AnItemKnownOnlyByItsPathIsAskedForItsSource)
{
  const auto movie{Listed(MEDIA::TYPE::MOVIE, "m1")};
  movie->GetVideoInfoTag()->SetTitle("Movie 1");
  MEDIA::SetSource(*movie, {"src-m1", MEDIA::SourceKind::FILE, ""});
  m_backend->resolved = {{"stack://http://server/m1-1.mkv , http://server/m1-2.mkv", {}}};

  CFileItem favourite{"media://backends/library.backend.fake/srv1/items/movie/m1", false};
  XFILE::CMediaDirectory directory;
  ASSERT_TRUE(directory.Resolve(favourite));
  EXPECT_EQ("src-m1", m_backend->sourcesResolved.at(0).second);
  EXPECT_EQ("stack://http://server/m1-1.mkv , http://server/m1-2.mkv", favourite.GetDynPath())
      << "as given, without headers";
  EXPECT_EQ("Movie 1", favourite.GetVideoInfoTag()->GetTitle());
  EXPECT_EQ((MEDIA::ItemReference{BACKEND, MEDIA::TYPE::MOVIE, "m1"}),
            MEDIA::ReferenceOf(favourite));
}

TEST_F(TestMediaDirectory, AnItemWithoutASourceIsNotPlayable)
{
  Listed(MEDIA::TYPE::MOVIE, "m1");
  m_backend->resolved = {{"http://server/m1.mkv", {}}};

  CFileItem item{"media://backends/library.backend.fake/srv1/items/movie/m1", false};
  XFILE::CMediaDirectory directory;
  EXPECT_FALSE(directory.Resolve(item));
  EXPECT_TRUE(m_backend->sourcesResolved.empty());

  MEDIA::SetSource(item, {"src-m1", MEDIA::SourceKind::FILE, ""});
  m_backend->resolved.clear();
  EXPECT_FALSE(directory.Resolve(item)) << "the backend can't resolve it";
}

namespace
{
//! Lists every variant of a movie in place of the movie, while it lives
class CScopedFlattenedVersions
{
public:
  CScopedFlattenedVersions()
  {
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetBool(
        CSettings::SETTING_VIDEOLIBRARY_FLATTENVERSIONS, true);
  }
  ~CScopedFlattenedVersions()
  {
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetBool(
        CSettings::SETTING_VIDEOLIBRARY_FLATTENVERSIONS, false);
  }

  CScopedFlattenedVersions(const CScopedFlattenedVersions&) = delete;
  CScopedFlattenedVersions& operator=(const CScopedFlattenedVersions&) = delete;
};
} // namespace

class TestMediaDirectoryVariants : public TestMediaDirectory
{
protected:
  //! A movie with a theatrical cut, its default, and a director's cut
  void ListMovieWithVariants()
  {
    const auto movie{Listed(MEDIA::TYPE::MOVIE, "m1")};
    LIBRARIES::SetHasVariants(*movie, true);
    MEDIA::SetSource(*movie, {"src-m1", MEDIA::SourceKind::FILE, ""});
    LIBRARIES::SetDefaultVariant(AddVariant("m1-th", {{"edition", "Theatrical"}}), true);
    AddVariant("m1-dc", {{"edition", "Director's Cut"}, {"release", "Blu-ray Remux"}});
  }

  CFileItem& AddVariant(const std::string& id, const LIBRARIES::VariantLabels& labels)
  {
    const auto variant{Listed(MEDIA::TYPE::MOVIE, id)};
    variant->SetLabel({});
    LIBRARIES::SetVariantOf(*variant, "m1");
    MEDIA::SetSource(*variant, {"src-" + id, MEDIA::SourceKind::FILE, ""});
    LIBRARIES::SetLabels(*variant, labels);
    return *variant;
  }
};

TEST_F(TestMediaDirectoryVariants, AnItemWithVariantsIsAFolderOfThemThatPlaysItself)
{
  ListMovieWithVariants();

  CFileItemList items;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/content/movies/movie/", items));
  ASSERT_EQ(1, items.Size()) << "its variants aren't asked for";
  EXPECT_FALSE(m_backend->requests.back().details.contains(LIBRARIES::Detail::VARIANTS));
  const CFileItem& movie{*items[0]};
  EXPECT_TRUE(movie.IsFolder());
  EXPECT_TRUE(movie.GetProperty(ITEM::PROPERTY::IS_HYBRID_FOLDER).asBoolean());
  EXPECT_EQ("media://backends/library.backend.fake/srv1/items/movie/m1/variant/", movie.GetPath());
  EXPECT_EQ("media://backends/library.backend.fake/srv1/items/movie/m1", movie.GetDynPath())
      << "played, it plays its own source, its default variant's";
}

TEST_F(TestMediaDirectoryVariants, TheFolderListsTheVariantsByEdition)
{
  ListMovieWithVariants();

  CFileItemList items;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/items/movie/m1/variant/", items));
  const LIBRARIES::ListRequest& request{m_backend->requests.back()};
  EXPECT_EQ(std::vector<std::string>{"m1"}, request.ids);
  EXPECT_TRUE(request.details.contains(LIBRARIES::Detail::VARIANTS));
  EXPECT_EQ((std::vector<std::string>{
                "media://backends/library.backend.fake/srv1/items/movie/m1-th",
                "media://backends/library.backend.fake/srv1/items/movie/m1-dc"}),
            Paths(items));
  EXPECT_EQ((std::vector<std::string>{"Theatrical", "Director's Cut · Blu-ray Remux"}),
            Labels(items));
  EXPECT_FALSE(items[0]->IsFolder());
  EXPECT_EQ("videoversions", items.GetContent()) << "as the local library lists a movie's versions";
  EXPECT_EQ("m1", items.GetLabel()) << "named after the item";
  EXPECT_EQ((std::vector<bool>{true, false}),
            (std::vector<bool>{items[0]->IsSelected(), items[1]->IsSelected()}))
      << "the default marked, as the local library marks a movie's default version";
}

TEST_F(TestMediaDirectoryVariants, AFlattenedListingListsTheVariantsInPlaceOfTheirItem)
{
  ListMovieWithVariants();
  Listed(MEDIA::TYPE::MOVIE, "m2");
  const CScopedFlattenedVersions flattened;

  CFileItemList items;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/content/movies/movie/", items));
  EXPECT_TRUE(m_backend->requests.back().details.contains(LIBRARIES::Detail::VARIANTS));
  EXPECT_EQ((std::vector<std::string>{
                "media://backends/library.backend.fake/srv1/items/movie/m1-th",
                "media://backends/library.backend.fake/srv1/items/movie/m1-dc",
                "media://backends/library.backend.fake/srv1/items/movie/m2"}),
            Paths(items));
  EXPECT_EQ("m1", items[1]->GetLabel()) << "labelled as their item";
  EXPECT_EQ("Director's Cut · Blu-ray Remux",
            items[1]->GetVideoInfoTag()->GetAssetInfo().GetTitle());

  items.Clear();
  ASSERT_TRUE(
      List("media://backends/library.backend.fake/srv1/content/movies/category/genre/", items));
  EXPECT_FALSE(m_backend->requests.back().details.contains(LIBRARIES::Detail::VARIANTS))
      << "values have no variants";
}

TEST_F(TestMediaDirectoryVariants, AVariantKnownOnlyByItsPathIsAskedForByItsOwnId)
{
  ListMovieWithVariants();
  m_backend->resolved = {{"http://server/m1-dc.mkv", {}}};

  CFileItem favourite{"media://backends/library.backend.fake/srv1/items/movie/m1-dc", false};
  XFILE::CMediaDirectory directory;
  ASSERT_TRUE(directory.Resolve(favourite));
  EXPECT_EQ((MEDIA::ItemReference{BACKEND, MEDIA::TYPE::MOVIE, "m1-dc"}),
            m_backend->itemsAsked.at(0).first);
  EXPECT_EQ("src-m1-dc", m_backend->sourcesResolved.at(0).second);
  EXPECT_EQ("http://server/m1-dc.mkv", favourite.GetDynPath());
}

TEST_F(TestMediaDirectoryVariants, TheVariantNodeListsTheDeclaredLabelTypes)
{
  CFileItemList items;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/content/movies/variant/", items));
  EXPECT_EQ((std::vector<std::string>{
                "media://backends/library.backend.fake/srv1/content/movies/variant/edition/",
                "media://backends/library.backend.fake/srv1/content/movies/variant/release/"}),
            Paths(items));
  EXPECT_TRUE(m_backend->requests.empty()) << "the declaration, not the backend, names them";
}

TEST_F(TestMediaDirectoryVariants, ALabelListsTheVariantsWithItInPlaceOfTheirItem)
{
  ListMovieWithVariants();

  CFileItemList items;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/content/movies/variant/edition/"
                   "Director%27s%20Cut/",
                   items));
  const LIBRARIES::ListRequest& request{m_backend->requests.back()};
  EXPECT_EQ((LIBRARIES::Kind{LIBRARIES::Facet::VARIANT, "edition"}), request.parent->kind);
  EXPECT_EQ("Director's Cut", request.parent->reference.id);
  EXPECT_TRUE(request.details.contains(LIBRARIES::Detail::VARIANTS));
  EXPECT_EQ((std::vector<std::string>{
                "media://backends/library.backend.fake/srv1/items/movie/m1-dc"}),
            Paths(items))
      << "the other variants and the items are left out";
  EXPECT_EQ("movies", items.GetContent());
  EXPECT_EQ("Blu-ray Remux", LIBRARIES::ShownLabelsOf(*items[0]))
      << "without the edition, which every variant listed has";
  EXPECT_EQ("Blu-ray Remux", items[0]->GetVideoInfoTag()->GetAssetInfo().GetTitle());

  m_backend->listed.clear();
  Listed(MEDIA::TYPE::NONE, "Director's Cut");
  CFileItemList labels;
  ASSERT_TRUE(
      List("media://backends/library.backend.fake/srv1/content/movies/variant/edition/", labels));
  EXPECT_EQ("videoversions", labels.GetContent()) << "as the local library lists its versions";
  ASSERT_EQ(1, labels.Size());
  EXPECT_EQ(MEDIA::TYPE::VIDEO_VERSION, labels[0]->GetVideoInfoTag()->GetMediaType())
      << "typed as the local library types its versions";
}

TEST_F(TestMediaDirectoryVariants, ACombinedLabelListsTheVariantsWithIt)
{
  ListMovieWithVariants();

  CFileItemList items;
  ASSERT_TRUE(List("media://movies/variant/edition/Director%27s%20Cut/", items));
  EXPECT_TRUE(m_backend->requests.back().details.contains(LIBRARIES::Detail::VARIANTS))
      << "the path's detail, not only those its caller wants";
  EXPECT_EQ((std::vector<std::string>{
                "media://backends/library.backend.fake/srv1/items/movie/m1-dc"}),
            Paths(items));
}

TEST_F(TestMediaDirectoryVariants, AListingTellsWhatItIsInTheAbstractionsTerms)
{
  namespace PROPERTY = LIBRARIES::LISTING_PROPERTY;
  ListMovieWithVariants();
  const auto describe{
      [](const CFileItemList& items)
      {
        std::vector<std::string> values;
        for (const char* property :
             {PROPERTY::CONTENT_TYPE, PROPERTY::KIND, PROPERTY::KIND_SUBTYPE, PROPERTY::NODE_TYPE,
              PROPERTY::NODE_TITLE, PROPERTY::NODE_PATH, PROPERTY::BACKEND})
          values.push_back(items.GetProperty(property).asString());
        return values;
      }};

  CFileItemList variants;
  ASSERT_TRUE(List("media://backends/library.backend.fake/srv1/items/movie/m1/variant/", variants));
  EXPECT_EQ((std::vector<std::string>{"movies", "movie", "", "movie", "m1",
                                      "media://backends/library.backend.fake/srv1/items/movie/m1",
                                      BACKEND}),
            describe(variants))
      << "a movie's variants: of the movies, about the movie";

  CFileItemList editions;
  ASSERT_TRUE(
      List("media://backends/library.backend.fake/srv1/content/movies/variant/edition/", editions));
  EXPECT_EQ((std::vector<std::string>{"movies", "variant", "edition", "", "", "", BACKEND}),
            describe(editions));

  CFileItemList cuts;
  ASSERT_TRUE(List("media://movies/variant/edition/Director%27s%20Cut/", cuts));
  EXPECT_EQ((std::vector<std::string>{"movies", "movie", "", "variant", "Director's Cut", "", ""}),
            describe(cuts))
      << "combined: no backend; about a value, which has no identity path";
}

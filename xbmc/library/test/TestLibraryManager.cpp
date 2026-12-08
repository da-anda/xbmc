/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "library/LibraryManager.h"
#include "library/test/CachedListings.h"
#include "library/test/FakeLibraryBackend.h"
#include "media/LibraryItemReference.h"

#include <gtest/gtest.h>

using namespace KODI;
using namespace KODI::LIBRARIES;
using KODI::LIBRARIES::TEST::CCachedListings;
using KODI::LIBRARIES::TEST::CFakeLibraryBackend;

TEST(TestLibraryManager, AnItemWithAReferenceIsALibraryItem)
{
  CFileItem local{"videodb://movies/titles/1", false};
  MEDIA::SetReference(local, {std::string{MEDIA::LOCAL_VIDEO_LIBRARY}, MEDIA::TYPE::MOVIE, "1"});
  CFileItem backend{"media://movies/items/movie/m1/", false};
  MEDIA::SetReference(backend, {"library.backend.fake/srv1", MEDIA::TYPE::MOVIE, "m1"});

  EXPECT_TRUE(CLibraryManager::IsLibraryItem(local));
  EXPECT_TRUE(CLibraryManager::IsLibraryItem(backend)) << "whether or not its backend is there";
  EXPECT_FALSE(CLibraryManager::IsLibraryItem(CFileItem{"/movies/a.mkv", false}));
}

TEST(TestLibraryManager, RegisteringTheSameIdReplaces)
{
  CLibraryManager manager;
  manager.Register(std::make_shared<CFakeLibraryBackend>("provider/1"));
  const auto replacement{std::make_shared<CFakeLibraryBackend>("provider/1")};
  manager.Register(replacement);

  const auto backends{manager.GetBackends()};
  ASSERT_EQ(1u, backends.size());
  EXPECT_EQ(replacement, backends[0]);
}

TEST(TestLibraryManager, TellsWhenTheBackendsChange)
{
  CLibraryManager manager;
  int published{0};
  manager.Events().Subscribe(&published, [&published](const BackendsChanged&) { ++published; });
  const unsigned int before{manager.GetChangeCount()};

  manager.Register(std::make_shared<CFakeLibraryBackend>("provider/1"));
  manager.NotifyBackendChanged();
  manager.Unregister("provider/1");
  manager.Unregister("provider/1");
  manager.Events().Unsubscribe(&published);

  EXPECT_EQ(3, published);
  EXPECT_EQ(before + 3, manager.GetChangeCount());
}

TEST(TestLibraryManager, ABackendComingOrGoingClearsTheCachedListingsOfItsGroups)
{
  const CCachedListings cached;
  CLibraryManager manager;
  manager.Register(
      std::make_shared<CFakeLibraryBackend>("provider/1", std::vector<std::string>{"movies"}));
  EXPECT_FALSE(cached.HasVideo());
  EXPECT_TRUE(cached.HasAudio());

  cached.Write();
  manager.Unregister("provider/1");
  EXPECT_FALSE(cached.HasVideo());
  EXPECT_TRUE(cached.HasAudio());
}

TEST(TestLibraryManager, HasContentIfAnyBackendHas)
{
  CLibraryManager manager;
  EXPECT_FALSE(manager.HasContent(Content::MOVIES));

  const auto empty{std::make_shared<CFakeLibraryBackend>("database/video")};
  empty->hasContent = false;
  manager.Register(empty);
  EXPECT_EQ(false, manager.HasContent(Content::MOVIES));

  const auto full{std::make_shared<CFakeLibraryBackend>("provider/1")};
  full->hasContent = true;
  manager.Register(full);
  EXPECT_EQ(true, manager.HasContent(Content::MOVIES));
}

TEST(TestLibraryManager, CountsArtistsInRoleOverBackends)
{
  CLibraryManager manager;
  const auto noRoles{std::make_shared<CFakeLibraryBackend>("provider/1")};
  manager.Register(noRoles);
  EXPECT_FALSE(manager.CountArtistsInRole("Composer"));

  const auto database{std::make_shared<CFakeLibraryBackend>("database/video")};
  database->artists = 3;
  manager.Register(database);
  EXPECT_EQ(3, manager.CountArtistsInRole("Composer"));
}

TEST(TestLibraryManager, ListsFromEveryBackendThatAnswers)
{
  CLibraryManager manager;
  const auto database{std::make_shared<CFakeLibraryBackend>("database/video")};
  database->labels = {"Local"};
  const auto silent{std::make_shared<CFakeLibraryBackend>("provider/1")};
  manager.Register(database);
  manager.Register(silent);

  const ListRequest request{.kind = MEDIA::TYPE::MOVIE,
                            .sorting = {.sortBy = SortBy::DATE_ADDED,
                                        .sortOrder = SortOrder::DESCENDING,
                                        .limitEnd = 10}};
  CFileItemList items;
  ASSERT_TRUE(manager.List(request, items));
  ASSERT_EQ(1, items.Size());
  EXPECT_EQ("Local", items[0]->GetLabel());
  ASSERT_EQ(1u, silent->requests.size());
  EXPECT_EQ(MEDIA::TYPE::MOVIE, silent->requests[0].kind.type);
}

TEST(TestLibraryManager, MergesTheAnswersOfSeveralBackendsIntoOnePage)
{
  CLibraryManager manager;
  const auto first{std::make_shared<CFakeLibraryBackend>("database/video")};
  first->labels = {"b", "d"};
  const auto second{std::make_shared<CFakeLibraryBackend>("provider/1")};
  second->labels = {"a", "c"};
  manager.Register(first);
  manager.Register(second);

  const ListRequest request{
      .kind = MEDIA::TYPE::MOVIE,
      .sorting = {.sortBy = SortBy::LABEL, .sortOrder = SortOrder::ASCENDING, .limitEnd = 3}};
  CFileItemList items;
  ASSERT_TRUE(manager.List(request, items));
  ASSERT_EQ(3, items.Size());
  EXPECT_EQ("a", items[0]->GetLabel());
  EXPECT_EQ("b", items[1]->GetLabel());
  EXPECT_EQ("c", items[2]->GetLabel());
}

TEST(TestLibraryManager, ListsNothingIfNoBackendAnswers)
{
  CLibraryManager manager;
  manager.Register(std::make_shared<CFakeLibraryBackend>("database/video"));

  CFileItemList items;
  EXPECT_FALSE(manager.List({.kind = MEDIA::TYPE::MOVIE, .sorting = {}}, items));
  EXPECT_EQ(0, items.Size());
}

TEST(TestLibraryManager, PagesTheMergedListing)
{
  CLibraryManager manager;
  const auto first{std::make_shared<CFakeLibraryBackend>("database/video")};
  first->labels = {"b", "d"};
  const auto second{std::make_shared<CFakeLibraryBackend>("provider/1")};
  second->labels = {"a", "c"};
  manager.Register(first);
  manager.Register(second);

  const ListRequest request{.kind = MEDIA::TYPE::MOVIE,
                            .of = MEDIA::TYPE::MOVIE,
                            .sorting = {.sortBy = SortBy::LABEL,
                                        .sortOrder = SortOrder::ASCENDING,
                                        .limitStart = 1,
                                        .limitEnd = 3}};
  CFileItemList items;
  ASSERT_TRUE(manager.List(request, items));
  ASSERT_EQ(2, items.Size());
  EXPECT_EQ("b", items[0]->GetLabel());
  EXPECT_EQ("c", items[1]->GetLabel());
  // Each backend lists from the start, as the page is cut from the merge
  EXPECT_EQ(0, first->requests[0].sorting.limitStart);
  EXPECT_EQ(3, first->requests[0].sorting.limitEnd);
}

TEST(TestLibraryManager, GivesOneItemOfItsBackend)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CFakeLibraryBackend>("provider/1")};
  const auto movie{std::make_shared<CFileItem>("Movie")};
  MEDIA::SetReference(*movie, {"provider/1", MEDIA::TYPE::MOVIE, "m1"});
  backend->listed.push_back(movie);
  manager.Register(backend);

  const auto item{manager.GetItem({"provider/1", MEDIA::TYPE::MOVIE, "m1"}, {Detail::CAST})};
  ASSERT_TRUE(item);
  EXPECT_EQ("Movie", item->GetLabel());
  ASSERT_EQ(1u, backend->itemsAsked.size());
  EXPECT_EQ(std::set<Detail>{Detail::CAST}, backend->itemsAsked[0].second);

  EXPECT_FALSE(manager.GetItem({"provider/1", MEDIA::TYPE::MOVIE, "m2"}));
  EXPECT_FALSE(manager.GetItem({"provider/2", MEDIA::TYPE::MOVIE, "m1"}));
}

TEST(TestLibraryManager, MergesValuesByName)
{
  CLibraryManager manager;
  const auto first{std::make_shared<CFakeLibraryBackend>("database/video")};
  first->labels = {"Drama", "Comedy"};
  const auto second{std::make_shared<CFakeLibraryBackend>("provider/1")};
  second->labels = {"drama", "Action"};
  manager.Register(first);
  manager.Register(second);

  CFileItemList genres;
  ASSERT_TRUE(manager.List({.kind = MEDIA::TYPE::GENRE, .of = MEDIA::TYPE::MOVIE}, genres));
  EXPECT_EQ(3, genres.Size());

  // Nodes with an identity are not merged: two backends' movies of one title are two movies
  first->labels = {"Movie"};
  second->labels = {"Movie"};
  CFileItemList movies;
  ASSERT_TRUE(manager.List({.kind = MEDIA::TYPE::MOVIE, .of = MEDIA::TYPE::MOVIE}, movies));
  EXPECT_EQ(2, movies.Size());

  // Neither are people: two people can have one name
  first->labels = {"Bob Actor"};
  second->labels = {"Bob Actor"};
  CFileItemList actors;
  ASSERT_TRUE(manager.List(
      {.kind = Kind{Facet::PERSON, std::string{ROLE::ACTOR}}, .of = MEDIA::TYPE::MOVIE}, actors));
  EXPECT_EQ(2, actors.Size());
}

TEST(TestLibraryManager, AValueNarrowsEachBackendsListing)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CFakeLibraryBackend>("provider/1")};
  backend->labels = {"Movie"};
  manager.Register(backend);

  const ListRequest request{.kind = MEDIA::TYPE::MOVIE,
                            .of = MEDIA::TYPE::MOVIE,
                            .parent =
                                Node{{"", MEDIA::TYPE::GENRE, "Drama"}, Kind{MEDIA::TYPE::GENRE}}};
  CFileItemList items;
  ASSERT_TRUE(manager.List(request, items));
  ASSERT_EQ(1u, backend->requests.size());
  EXPECT_FALSE(backend->requests[0].parent);
  ASSERT_TRUE(backend->queries[0]);
  std::string json;
  ASSERT_TRUE(backend->queries[0]->SaveAsJson(json));
  EXPECT_NE(std::string::npos, json.find(R"("field":"genre")")) << json;
  EXPECT_NE(std::string::npos, json.find("Drama")) << json;
}

TEST(TestLibraryManager, AsksOnlyTheBackendsOfTheSection)
{
  CLibraryManager manager;
  const auto video{std::make_shared<CFakeLibraryBackend>("provider/1")};
  const auto music{
      std::make_shared<CFakeLibraryBackend>("provider/2", std::vector<std::string>{"music"})};
  manager.Register(video);
  manager.Register(music);

  CFileItemList items;
  manager.List({.kind = MEDIA::TYPE::MOVIE, .of = MEDIA::TYPE::MOVIE}, items);
  EXPECT_EQ(1u, video->requests.size());
  EXPECT_TRUE(music->requests.empty());
}

TEST(TestLibraryManager, AContentTypeIsLocalOnlyUntilAnotherBackendServesIt)
{
  CLibraryManager manager;
  manager.Register(std::make_shared<CFakeLibraryBackend>(
      std::string{MEDIA::LOCAL_VIDEO_LIBRARY}, std::vector<std::string>{"movies", "tvshows"}));
  EXPECT_TRUE(manager.IsLocalOnly("movies"));

  manager.Register(
      std::make_shared<CFakeLibraryBackend>("provider/1", std::vector<std::string>{"movies"}));
  EXPECT_FALSE(manager.IsLocalOnly("movies"));
  EXPECT_TRUE(manager.IsLocalOnly("tvshows"));
}

TEST(TestLibraryManager, AnUnavailableBackendIsntAskedToList)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CFakeLibraryBackend>("library.backend.fake/srv1")};
  backend->available = false;
  manager.Register(backend);

  CFileItemList items;
  EXPECT_FALSE(manager.ListFrom(*backend, ListRequest{}, items));
  EXPECT_TRUE(backend->requests.empty());
  EXPECT_FALSE(manager.GetItem({"library.backend.fake/srv1", MEDIA::TYPE::MOVIE, "m1"}));
  EXPECT_TRUE(backend->itemsAsked.empty());
}

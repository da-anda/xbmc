/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "FileItemList.h"
#include "library/DatabaseBackend.h"
#include "library/LibraryManager.h"
#include "library/LibraryPresentation.h"
#include "library/LibraryRelated.h"
#include "library/LibraryTotals.h"
#include "library/LibraryVariants.h"
#include "library/MediaPath.h"
#include "library/test/CachedListings.h"
#include "library/test/FakeLibraryBackend.h"
#include "media/LibraryItemReference.h"
#include "music/tags/MusicInfoTag.h"
#include "video/VideoInfoTag.h"

#include <gtest/gtest.h>

using namespace KODI;
using namespace KODI::LIBRARIES;
using KODI::LIBRARIES::TEST::CCachedListings;
using KODI::LIBRARIES::TEST::CFakeLibraryBackend;

namespace
{
//! What the user changes of the items of the tests' backends
const std::set<MEDIA::Capability> WRITES{
    MEDIA::Capability::PROGRESS,     MEDIA::Capability::USER_RATING, MEDIA::Capability::CHOOSE_ART,
    MEDIA::Capability::EDIT_DETAILS, MEDIA::Capability::REFRESH,     MEDIA::Capability::DELETE};
} // namespace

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

TEST(TestLibraryManager, AsksForThePeopleOfARoleByListingOne)
{
  CLibraryManager manager;
  EXPECT_FALSE(manager.HasPeopleInRole("Composer", MEDIA::TYPE::SONG));

  const auto backend{
      std::make_shared<CFakeLibraryBackend>("provider/1", std::vector<std::string>{"music"})};
  backend->labels = {"Clara Composer"};
  manager.Register(backend);
  EXPECT_EQ(true, manager.HasPeopleInRole("Composer", MEDIA::TYPE::SONG));
  ASSERT_EQ(1u, backend->requests.size());
  const ListRequest& request{backend->requests[0]};
  EXPECT_EQ((Kind{Facet::PERSON, "composer"}), request.kind) << "a role as Kodi names it";
  EXPECT_EQ(MEDIA::MediaType{MEDIA::TYPE::SONG}, request.of);
  EXPECT_FALSE(request.parent);
  EXPECT_EQ(1, request.sorting.limitEnd);
}

TEST(TestLibraryManager, ListsThePeopleOfAnItemShownAsItsSectionShowsThem)
{
  CLibraryManager manager;
  const auto backend{
      std::make_shared<CFakeLibraryBackend>("provider/1", std::vector<std::string>{"music"})};
  auto band{std::make_shared<CFileItem>("The Backends")};
  MEDIA::SetReference(*band, {"provider/1", MEDIA::TYPE::PERSON, "a1"});
  backend->listed = {band};
  const auto other{
      std::make_shared<CFakeLibraryBackend>("provider/2", std::vector<std::string>{"music"})};
  manager.Register(backend);
  manager.Register(other);

  CFileItemList people;
  ASSERT_TRUE(
      manager.ListPeopleOf({"provider/1", MEDIA::TYPE::ALBUM, "al1"}, "AlbumArtist", people));
  ASSERT_EQ(1u, backend->requests.size());
  EXPECT_TRUE(other->requests.empty()) << "only the item's backend is asked";
  const ListRequest& request{backend->requests[0]};
  EXPECT_EQ((Kind{Facet::PERSON, "albumartist"}), request.kind);
  EXPECT_EQ(MEDIA::MediaType{MEDIA::TYPE::ALBUM}, request.of);
  ASSERT_TRUE(request.parent);
  EXPECT_EQ((Node{{"provider/1", MEDIA::TYPE::ALBUM, "al1"}, Kind{MEDIA::TYPE::ALBUM}}),
            *request.parent);
  ASSERT_EQ(1, people.Size());
  EXPECT_TRUE(IsShownAsArtist(*people[0])) << "a person of music shows as an artist";
  EXPECT_TRUE(people[0]->IsFolder()) << "opened, it is the person, not a file";
  EXPECT_EQ(CMediaPath::IdentityPath({"provider/1", MEDIA::TYPE::PERSON, "a1"}, true),
            people[0]->GetPath());
}

TEST(TestLibraryManager, AsksForTheTotalsOfThePeopleOfVideosShownAsAppearances)
{
  CLibraryManager manager;
  const auto backend{
      std::make_shared<CFakeLibraryBackend>("provider/1", std::vector<std::string>{"movies"})};
  auto director{std::make_shared<CFileItem>("Ada Director")};
  MEDIA::SetReference(*director, {"provider/1", MEDIA::TYPE::PERSON, "p1"});
  SetTotal(*director, 9);
  backend->listed = {director};
  manager.Register(backend);

  ListRequest request;
  request.kind = Kind{Facet::PERSON, "director"};
  request.of = MEDIA::TYPE::MOVIE;
  CFileItemList people;
  ASSERT_TRUE(manager.List(request, people));
  ASSERT_EQ(1u, backend->requests.size());
  EXPECT_TRUE(backend->requests[0].details.contains(Detail::TOTAL));
  ASSERT_EQ(1, people.Size());
  EXPECT_EQ(9, people[0]->GetVideoInfoTag()->m_relevance) << "the video library's appearances";
  EXPECT_EQ(1, TotalOf(people)) << "a listing without a limit: what it lists";

  CFileItemList credited;
  ASSERT_TRUE(manager.ListPeopleOf({"provider/1", MEDIA::TYPE::MOVIE, "m1"}, "", credited));
  EXPECT_FALSE(backend->requests[1].details.contains(Detail::TOTAL))
      << "the people of an item lead to no listing";
}

TEST(TestLibraryManager, AddsTheTotalsOfBackends)
{
  CLibraryManager manager;
  std::vector<std::shared_ptr<CFakeLibraryBackend>> backends;
  for (const auto& [id, total] : {std::pair{"provider/1", 3}, std::pair{"provider/2", 4}})
  {
    auto backend{std::make_shared<CFakeLibraryBackend>(id, std::vector<std::string>{"movies"})};
    auto drama{std::make_shared<CFileItem>("Drama")};
    SetTotal(*drama, total);
    backend->listed = {drama};
    backend->total = total * 10;
    manager.Register(backend);
    backends.push_back(backend);
  }

  ListRequest genres;
  genres.kind = Kind{Facet::CATEGORY, "genre"};
  genres.of = MEDIA::TYPE::MOVIE;
  CFileItemList merged;
  ASSERT_TRUE(manager.List(genres, merged));
  ASSERT_EQ(1, merged.Size()) << "merged by name";
  EXPECT_EQ(7, TotalOf(*merged[0])) << "a value merged: its members' totals";
  EXPECT_EQ(1, TotalOf(merged)) << "values merged by name are counted once";

  ListRequest movies;
  movies.kind = Kind{MEDIA::TYPE::MOVIE};
  movies.of = MEDIA::TYPE::MOVIE;
  movies.sorting.limitEnd = 1;
  CFileItemList limited;
  ASSERT_TRUE(manager.List(movies, limited));
  EXPECT_EQ(1, limited.Size());
  EXPECT_EQ(70, TotalOf(limited)) << "the backends' totals of a limited listing";

  backends[1]->total.reset();
  CFileItemList unknown;
  ASSERT_TRUE(manager.List(movies, unknown));
  EXPECT_FALSE(TotalOf(unknown)) << "unknown once a backend doesn't know it";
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

  const auto item{manager.GetItem({"provider/1", MEDIA::TYPE::MOVIE, "m1"}, {Detail::PEOPLE})};
  ASSERT_TRUE(item);
  EXPECT_EQ("Movie", item->GetLabel());
  ASSERT_EQ(1u, backend->itemsAsked.size());
  EXPECT_EQ(std::set<Detail>{Detail::PEOPLE}, backend->itemsAsked[0].second);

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
  ASSERT_TRUE(
      manager.List({.kind = Kind{Facet::CATEGORY, "genre"}, .of = MEDIA::TYPE::MOVIE}, genres));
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

TEST(TestLibraryManager, ACombinedValueIsAskedOfEachBackendAsTheParent)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CFakeLibraryBackend>("provider/1")};
  backend->labels = {"Movie"};
  manager.Register(backend);

  const Node drama{
      {"", MEDIA::TYPE::NONE, "Drama"}, Kind{Facet::CATEGORY, "genre"}, {{"tmdb", "18"}}};
  const ListRequest request{.kind = MEDIA::TYPE::MOVIE, .of = MEDIA::TYPE::MOVIE, .parent = drama};
  CFileItemList items;
  ASSERT_TRUE(manager.List(request, items));
  ASSERT_EQ(1u, backend->requests.size());
  EXPECT_EQ(drama, backend->requests[0].parent) << "by its text and its external ids";
}

TEST(TestLibraryManager, CategoryValuesMergeByAnExternalIdBothHave)
{
  CLibraryManager manager;
  std::vector<std::shared_ptr<CFakeLibraryBackend>> backends;
  for (const char* id : {"provider/1", "provider/2", "provider/3"})
  {
    backends.push_back(std::make_shared<CFakeLibraryBackend>(id));
    manager.Register(backends.back());
  }
  const auto value{[](const char* backend, const char* label, MEDIA::ExternalIds ids)
                   {
                     auto item{std::make_shared<CFileItem>(label)};
                     MEDIA::SetReference(*item, {backend, MEDIA::TYPE::NONE, label});
                     MEDIA::SetExternalIds(*item, ids);
                     return item;
                   }};
  backends[0]->listed = {value("provider/1", "Science Fiction", {{"tmdb", "878"}})};
  backends[1]->listed = {value("provider/2", "Sci-Fi", {{"imdb", "in0000134"}, {"tmdb", "878"}})};
  backends[2]->listed = {value("provider/3", "SF", {{"imdb", "in0000134"}})};

  CFileItemList merged;
  ASSERT_TRUE(
      manager.List({.kind = Kind{Facet::CATEGORY, "genre"}, .of = MEDIA::TYPE::MOVIE}, merged));
  ASSERT_EQ(1, merged.Size()) << "by any external id two of them share";
  EXPECT_EQ("Science Fiction", merged[0]->GetLabel());
  EXPECT_EQ((MEDIA::ExternalIds{{"imdb", "in0000134"}, {"tmdb", "878"}}),
            MEDIA::ExternalIdsOf(*merged[0]))
      << "with the ids of every member";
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

TEST(TestLibraryManager, ALocalItemsChildrenAreAtItsDatabasePathUntilAnotherBackendServesIt)
{
  CLibraryManager manager;
  manager.Register(std::make_shared<CFakeLibraryBackend>(
      std::string{MEDIA::LOCAL_VIDEO_LIBRARY}, std::vector<std::string>{"movies", "tvshows"}));
  CFileItem show{"videodb://tvshows/titles/7/", true};
  show.GetVideoInfoTag()->SetMediaType(MEDIA::TYPE::TV_SHOW);
  show.GetVideoInfoTag()->m_iDbId = 7;
  CDatabaseBackend::NameItem(show);
  EXPECT_EQ("videodb://tvshows/titles/7/", manager.ChildrenPathOf(show));

  manager.Register(
      std::make_shared<CFakeLibraryBackend>("provider/1", std::vector<std::string>{"tvshows"}));
  EXPECT_EQ(CMediaPath::IdentityPath(*MEDIA::ReferenceOf(show), true), manager.ChildrenPathOf(show))
      << "the library's path, as for the section's listings";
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

TEST(TestLibraryManager, AChangeIsStoredByTheItemsBackend)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CFakeLibraryBackend>("library.backend.fake/srv1")};
  backend->stored = {MEDIA::Capability::PROGRESS};
  backend->capabilities = WRITES;
  manager.Register(backend);
  CFileItem item{"media://backends/library.backend.fake/srv1/items/movie/m1", false};
  MEDIA::SetReference(item, {"library.backend.fake/srv1", MEDIA::TYPE::MOVIE, "m1"});
  ItemChanges changes;
  changes.playCount = 1;

  EXPECT_TRUE(CLibraryManager::IsBackendItem(item));
  EXPECT_TRUE(manager.UpdateItem(item, changes));
  ASSERT_EQ(1u, backend->updates.size());
  EXPECT_EQ("m1", backend->updates[0].first.id);
  EXPECT_EQ(1, backend->updates[0].second.playCount);

  backend->storesChanges = false;
  EXPECT_FALSE(manager.UpdateItem(item, changes));
}

TEST(TestLibraryManager, LocalItemsAndFilesArentBackendItems)
{
  CLibraryManager manager;
  CFileItem local{"videodb://movies/titles/1", false};
  MEDIA::SetReference(local, {std::string{MEDIA::LOCAL_VIDEO_LIBRARY}, MEDIA::TYPE::MOVIE, "1"});
  const CFileItem file{"/movies/a.mkv", false};

  EXPECT_FALSE(CLibraryManager::IsBackendItem(local));
  EXPECT_FALSE(CLibraryManager::IsBackendItem(file));
  EXPECT_FALSE(manager.UpdateItem(file, {}));
}

TEST(TestLibraryManager, TheDatabaseBackendAnswersForLocalItems)
{
  CLibraryManager manager;
  const auto database{
      std::make_shared<CFakeLibraryBackend>(std::string{MEDIA::LOCAL_VIDEO_LIBRARY})};
  database->capabilities = {MEDIA::Capability::USER_RATING};
  manager.Register(database);
  CFileItem local{"videodb://movies/titles/1", false};
  MEDIA::SetReference(local, {std::string{MEDIA::LOCAL_VIDEO_LIBRARY}, MEDIA::TYPE::MOVIE, "1"});

  EXPECT_TRUE(manager.Can(local, MEDIA::Capability::USER_RATING, true));
  EXPECT_FALSE(manager.Can(local, MEDIA::Capability::EDIT_DETAILS, true));
  EXPECT_FALSE(manager.Can(local, MEDIA::Capability::USER_RATING, false));
}

namespace
{
constexpr std::string_view FAKE{"library.backend.fake/srv1"};

std::shared_ptr<CFileItem> Listed(MEDIA::TYPE type, const std::string& id, int playCount = 0)
{
  auto item{std::make_shared<CFileItem>(id)};
  if (type == MEDIA::TYPE::SONG)
    item->GetMusicInfoTag()->SetPlayCount(playCount);
  else
    item->GetVideoInfoTag()->SetPlayCount(playCount);
  MEDIA::SetReference(*item, {std::string{FAKE}, type, id});
  return item;
}

std::shared_ptr<CFileItem> ListedFrom(const CLibraryManager& manager,
                                      ILibraryBackend& backend,
                                      const std::string& id)
{
  CFileItemList items;
  EXPECT_TRUE(manager.ListFrom(backend, ListRequest{}, items));
  for (const auto& item : items)
  {
    if (item->GetLabel() == id)
      return item;
  }
  return {};
}
} // namespace

TEST(TestLibraryManager, ABackendThatDoesntStoreThePlayStateListsNone)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CFakeLibraryBackend>(std::string{FAKE})};
  manager.Register(backend);
  backend->listed = {Listed(MEDIA::TYPE::MOVIE, "m1", 5), Listed(MEDIA::TYPE::SONG, "t1", 2)};
  backend->listed[0]->GetVideoInfoTag()->SetResumePoint(60.0, 120.0, "");

  const auto m1{ListedFrom(manager, *backend, "m1")};
  ASSERT_TRUE(m1);
  EXPECT_FALSE(m1->GetVideoInfoTag()->IsPlayCountSet());
  EXPECT_FALSE(m1->GetVideoInfoTag()->GetResumePoint().IsSet());
  const auto t1{ListedFrom(manager, *backend, "t1")};
  ASSERT_TRUE(t1);
  EXPECT_EQ(0, t1->GetMusicInfoTag()->GetPlayCount());
  const auto one{manager.GetItem({std::string{FAKE}, MEDIA::TYPE::MOVIE, "m1"})};
  ASSERT_TRUE(one);
  EXPECT_FALSE(one->GetVideoInfoTag()->IsPlayCountSet());
}

TEST(TestLibraryManager, AVariantAskedForOnItsOwnShowsItsItemsValuesItLeavesOut)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CFakeLibraryBackend>(std::string{FAKE})};
  manager.Register(backend);
  const auto movie{Listed(MEDIA::TYPE::MOVIE, "m1")};
  movie->GetVideoInfoTag()->SetPlot("The Borg");
  const auto cut{Listed(MEDIA::TYPE::MOVIE, "m1-dc")};
  cut->SetLabel({});
  SetVariantOf(*cut, "m1");
  backend->listed = {movie, cut};

  const auto shown{manager.GetItem({std::string{FAKE}, MEDIA::TYPE::MOVIE, "m1-dc"})};
  ASSERT_TRUE(shown);
  EXPECT_EQ("m1-dc", MEDIA::ReferenceOf(*shown)->id);
  EXPECT_EQ("m1", shown->GetLabel());
  EXPECT_EQ("The Borg", shown->GetVideoInfoTag()->m_strPlot);
  EXPECT_EQ("m1", VariantOf(*shown)) << "the item is known for its other variants";
}

TEST(TestLibraryManager, AnItemWithVariantsShowsTheirProgress)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CFakeLibraryBackend>(std::string{FAKE})};
  backend->stored = {MEDIA::Capability::PROGRESS};
  manager.Register(backend);
  const auto movie{Listed(MEDIA::TYPE::MOVIE, "m1")};
  SetHasVariants(*movie, true);
  const auto theatrical{Listed(MEDIA::TYPE::MOVIE, "m1-th", 1)};
  SetVariantOf(*theatrical, "m1");
  SetLabels(*theatrical, {{"edition", "Theatrical"}});
  const auto cut{Listed(MEDIA::TYPE::MOVIE, "m1-dc")};
  SetVariantOf(*cut, "m1");
  SetLabels(*cut, {{"edition", "Director's Cut"}});
  backend->listed = {movie, theatrical, cut, Listed(MEDIA::TYPE::MOVIE, "m2", 3)};

  CFileItemList items;
  ASSERT_TRUE(manager.ListFrom(*backend, ListRequest{}, items));
  const auto listed{
      std::ranges::find_if(items, [](const auto& item) { return item->GetLabel() == "m1"; })};
  ASSERT_NE(items.end(), listed);
  EXPECT_EQ(1, (*listed)->GetProperty("watched").asInteger());
  EXPECT_EQ(2, (*listed)->GetProperty("total").asInteger()) << "two editions, one watched";
  const ListRequest& asked{backend->requests.back()};
  EXPECT_EQ(std::vector<std::string>{"m1"}, asked.ids) << "only the item with variants";
  EXPECT_TRUE(asked.details.contains(Detail::VARIANTS));

  const auto one{manager.GetItem({std::string{FAKE}, MEDIA::TYPE::MOVIE, "m1"})};
  ASSERT_TRUE(one);
  EXPECT_EQ(2, one->GetProperty("total").asInteger()) << "asked for on its own too";
}

TEST(TestLibraryManager, ABackendThatStoresThePlayStateListsItsOwn)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CFakeLibraryBackend>(std::string{FAKE})};
  backend->stored = {MEDIA::Capability::PROGRESS};
  manager.Register(backend);
  backend->listed = {Listed(MEDIA::TYPE::MOVIE, "m1", 4)};

  const auto m1{ListedFrom(manager, *backend, "m1")};
  ASSERT_TRUE(m1);
  EXPECT_EQ(4, m1->GetVideoInfoTag()->GetPlayCount());
  const auto one{manager.GetItem({std::string{FAKE}, MEDIA::TYPE::MOVIE, "m1"})};
  ASSERT_TRUE(one);
  EXPECT_EQ(4, one->GetVideoInfoTag()->GetPlayCount());
}

TEST(TestLibraryManager, AnItemWithoutArtShowsItsNearestHoldersArt)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CFakeLibraryBackend>(std::string{FAKE})};
  manager.Register(backend);
  const auto episode{Listed(MEDIA::TYPE::EPISODE, "e1")};
  episode->SetArt({{"tvshow.fanart", "http://server/show-fanart.jpg"},
                   {"season.fanart", "http://server/season-fanart.jpg"},
                   {"tvshow.poster", "http://server/show-poster.jpg"}});
  const auto song{Listed(MEDIA::TYPE::SONG, "t1")};
  song->SetArt({{"thumb", "http://server/song.jpg"},
                {"album.thumb", "http://server/album.jpg"},
                {"artist.fanart", "http://server/artist-fanart.jpg"}});
  const auto album{Listed(MEDIA::TYPE::ALBUM, "al1")};
  album->SetArt({{"artist.poster", "http://server/artist-poster.jpg"},
                 {"artist.fanart", "http://server/artist-fanart.jpg"}});
  backend->listed = {episode, song, album};

  const auto e1{ListedFrom(manager, *backend, "e1")};
  ASSERT_TRUE(e1);
  EXPECT_EQ("http://server/season-fanart.jpg", e1->GetArt("fanart"));
  EXPECT_FALSE(e1->HasArt("poster")) << "a show lends its episodes no poster";
  EXPECT_EQ("http://server/show-poster.jpg", e1->GetArt("tvshow.poster"));
  const auto t1{ListedFrom(manager, *backend, "t1")};
  ASSERT_TRUE(t1);
  EXPECT_EQ("http://server/song.jpg", t1->GetArt("thumb"));
  EXPECT_EQ("http://server/artist-fanart.jpg", t1->GetArt("fanart"));
  const auto al1{ListedFrom(manager, *backend, "al1")};
  ASSERT_TRUE(al1);
  EXPECT_FALSE(al1->HasArt("poster")) << "an artist's poster would look like the album's";
  EXPECT_EQ("http://server/artist-fanart.jpg", al1->GetArt("fanart"));
  const auto one{manager.GetItem({std::string{FAKE}, MEDIA::TYPE::EPISODE, "e1"})};
  ASSERT_TRUE(one);
  EXPECT_EQ("http://server/season-fanart.jpg", one->GetArt("fanart"));
}

TEST(TestLibraryManager, TVShowsAndEpisodesAreDatedAsInTheLocalLibrary)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CFakeLibraryBackend>(std::string{FAKE})};
  manager.Register(backend);
  const auto show{Listed(MEDIA::TYPE::TV_SHOW, "s1")};
  show->GetVideoInfoTag()->SetMediaType(MEDIA::TYPE::TV_SHOW);
  show->GetVideoInfoTag()->SetPremieredFromDBDate("2001-02-03");
  const auto episode{Listed(MEDIA::TYPE::EPISODE, "e1")};
  episode->GetVideoInfoTag()->SetMediaType(MEDIA::TYPE::EPISODE);
  episode->GetVideoInfoTag()->m_firstAired.SetFromDBDate("2004-05-06");
  const auto dated{Listed(MEDIA::TYPE::EPISODE, "e2")};
  dated->GetVideoInfoTag()->SetMediaType(MEDIA::TYPE::EPISODE);
  dated->GetVideoInfoTag()->m_firstAired.SetFromDBDate("2004-05-06");
  dated->SetDateTime(CDateTime{2010, 1, 1, 0, 0, 0});
  backend->listed = {show, episode, dated};

  const auto s1{ListedFrom(manager, *backend, "s1")};
  ASSERT_TRUE(s1);
  EXPECT_EQ("2001-02-03", s1->GetDateTime().GetAsDBDate());
  const auto e1{ListedFrom(manager, *backend, "e1")};
  ASSERT_TRUE(e1);
  EXPECT_EQ("2004-05-06", e1->GetDateTime().GetAsDBDate());
  const auto e2{ListedFrom(manager, *backend, "e2")};
  ASSERT_TRUE(e2);
  EXPECT_EQ("2010-01-01", e2->GetDateTime().GetAsDBDate());
  const auto one{manager.GetItem({std::string{FAKE}, MEDIA::TYPE::EPISODE, "e1"})};
  ASSERT_TRUE(one);
  EXPECT_EQ("2004-05-06", one->GetDateTime().GetAsDBDate());
}

namespace
{
//! Lists a TV show's seasons and a season's episodes, and refuses recursive requests
class CShowsBackend : public CFakeLibraryBackend
{
public:
  CShowsBackend() : CFakeLibraryBackend(std::string{FAKE}) {}

  bool List(const ListRequest& request, CFileItemList& items) override
  {
    requests.push_back(request);
    if (request.recursive || !request.parent)
      return false;
    const std::string& parent{request.parent->reference.id};
    if (request.kind == Kind{MEDIA::TYPE::SEASON} && parent == "s1")
    {
      items.Add(Listed(MEDIA::TYPE::SEASON, "s1-1"));
      items.Add(Listed(MEDIA::TYPE::SEASON, "s1-2"));
      return true;
    }
    if (request.kind != Kind{MEDIA::TYPE::EPISODE})
      return false;
    for (const char* label : {"b", "a"})
    {
      auto episode{Listed(MEDIA::TYPE::EPISODE, parent + label)};
      episode->SetLabel(parent + label);
      items.Add(episode);
    }
    return true;
  }
};
} // namespace

TEST(TestLibraryManager, ARecursiveRequestABackendRefusesIsListedLevelByLevel)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CShowsBackend>()};
  manager.Register(backend);

  ListRequest request;
  request.kind = Kind{MEDIA::TYPE::EPISODE};
  request.of = MEDIA::TYPE::EPISODE;
  request.parent =
      Node{{std::string{FAKE}, MEDIA::TYPE::TV_SHOW, "s1"}, Kind{MEDIA::TYPE::TV_SHOW}};
  request.recursive = true;
  request.sorting.sortBy = SortBy::LABEL;
  request.sorting.limitStart = 1;
  request.sorting.limitEnd = 3;
  CFileItemList items;
  ASSERT_TRUE(manager.ListFrom(*backend, request, items));

  ASSERT_EQ(2, items.Size());
  EXPECT_EQ("s1-1b", items[0]->GetLabel());
  EXPECT_EQ("s1-2a", items[1]->GetLabel());
  ASSERT_EQ(4u, backend->requests.size());
  EXPECT_TRUE(backend->requests[0].recursive);
  for (size_t i = 1; i < backend->requests.size(); ++i)
  {
    EXPECT_FALSE(backend->requests[i].recursive);
    EXPECT_EQ(-1, backend->requests[i].sorting.limitEnd);
  }
  EXPECT_EQ(Kind{MEDIA::TYPE::SEASON}, backend->requests[1].kind);
  EXPECT_EQ("s1-2", backend->requests[3].parent->reference.id);

  request.parent->reference.id = "unknown";
  CFileItemList none;
  EXPECT_FALSE(manager.ListFrom(*backend, request, none));
}

TEST(TestLibraryManager, AnUnavailableBackendIsntAskedToStoreAChange)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CFakeLibraryBackend>(std::string{FAKE})};
  backend->stored = {MEDIA::Capability::PROGRESS};
  backend->available = false;
  manager.Register(backend);
  ItemChanges changes;
  changes.playCount = 1;

  EXPECT_FALSE(manager.UpdateItem(*Listed(MEDIA::TYPE::MOVIE, "m1"), changes));
  EXPECT_TRUE(backend->updates.empty());
}

TEST(TestLibraryManager, TheBackendOffersAndStoresTheArtOfItsItems)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CFakeLibraryBackend>(std::string{FAKE})};
  backend->artTypes = {"poster", "clearlogo"};
  backend->artOptions.upload = true;
  backend->artChoices = {"http://server/poster1.jpg", "http://server/poster2.jpg"};
  backend->capabilities = WRITES;
  manager.Register(backend);
  const auto movie{Listed(MEDIA::TYPE::MOVIE, "m1")};
  const CFileItem file{"/movies/a.mkv", false};

  EXPECT_EQ(backend->artTypes, manager.GetArtTypes(*movie));
  EXPECT_TRUE(manager.GetArtOptions(*movie, "poster").upload);
  EXPECT_FALSE(manager.GetArtOptions(*movie, "").addArtType);
  CFileItemList choices;
  ASSERT_TRUE(manager.GetArtChoices(*MEDIA::ReferenceOf(*movie), "poster", "f1", choices));
  ASSERT_EQ(2, choices.Size());
  EXPECT_EQ("http://server/poster2.jpg", choices[1]->GetPath());
  EXPECT_EQ((std::pair<std::string, std::string>{"poster", "f1"}), backend->artChoicesAsked.at(0));
  EXPECT_TRUE(manager.GetArtTypes(file).empty());
  EXPECT_FALSE(manager.GetArtOptions(file, "poster").upload);

  ItemChanges changes;
  changes.art.emplace("poster", ItemChanges::Art{"http://server/poster2.jpg"});
  changes.art.emplace("clearlogo", ItemChanges::Art{"/pictures/logo.png", true});
  EXPECT_TRUE(manager.UpdateItem(*movie, changes));
  ASSERT_EQ(1u, backend->updates.size());
  EXPECT_EQ("http://server/poster2.jpg", backend->updates[0].second.art.at("poster").image);
  EXPECT_FALSE(backend->updates[0].second.art.at("poster").isFile);
  EXPECT_TRUE(backend->updates[0].second.art.at("clearlogo").isFile);
}

TEST(TestLibraryManager, TheBackendStoresTheTitlesOfItsItems)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CFakeLibraryBackend>(std::string{FAKE})};
  backend->capabilities = WRITES;
  manager.Register(backend);
  const auto movie{Listed(MEDIA::TYPE::MOVIE, "m1")};

  ItemChanges changes;
  changes.title = "New title";
  changes.sortTitle = "Title, New";
  EXPECT_TRUE(manager.UpdateItem(*movie, changes));
  ASSERT_EQ(1u, backend->updates.size());
  EXPECT_EQ("New title", backend->updates[0].second.title);
  EXPECT_EQ("Title, New", backend->updates[0].second.sortTitle);
}

TEST(TestLibraryManager, AnswersTheLibrarysRulesBeforeAskingTheBackend)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CFakeLibraryBackend>(std::string{FAKE})};
  backend->capabilities = {MEDIA::Capability::USER_RATING};
  manager.Register(backend);
  const auto movie{Listed(MEDIA::TYPE::MOVIE, "m1")};

  EXPECT_TRUE(manager.Can(*movie, MEDIA::Capability::USER_RATING, true));
  EXPECT_FALSE(manager.Can(*movie, MEDIA::Capability::USER_RATING, false))
      << "a locked profile changes nothing";
  EXPECT_FALSE(manager.Can(*movie, MEDIA::Capability::EDIT_DETAILS, true))
      << "what the backend doesn't support";

  EXPECT_FALSE(manager.Can(*movie, MEDIA::Capability::VERSIONS_LIST, true));
  SetHasVariants(*movie, true);
  EXPECT_TRUE(manager.Can(*movie, MEDIA::Capability::VERSIONS_LIST, false))
      << "an item with variants lists them, also for a locked profile";
  EXPECT_FALSE(manager.Can(*movie, MEDIA::Capability::VERSIONS_MANAGE, true))
      << "managing versions stays with the local library";

  CFileItem drama{"media://movies/category/genre/Drama/", true};
  MEDIA::SetReference(drama, {"", MEDIA::TYPE::GENRE, "Drama"});
  EXPECT_FALSE(manager.Can(drama, MEDIA::Capability::USER_RATING, true))
      << "a value merged by name has no backend to store a change";
}

TEST(TestLibraryManager, AnItemListsItsExtrasAndRelatedItemsByItsHints)
{
  CLibraryManager manager;
  manager.Register(std::make_shared<CFakeLibraryBackend>(std::string{FAKE}));
  const auto movie{Listed(MEDIA::TYPE::MOVIE, "m1")};

  EXPECT_FALSE(manager.Can(*movie, MEDIA::Capability::EXTRAS_LIST, true));
  EXPECT_FALSE(manager.Can(*movie, MEDIA::Capability::RELATED_LIST, true));
  SetHasExtras(*movie, true);
  SetHasRelated(*movie, true);
  EXPECT_TRUE(manager.Can(*movie, MEDIA::Capability::EXTRAS_LIST, false))
      << "also for a locked profile";
  EXPECT_TRUE(manager.Can(*movie, MEDIA::Capability::RELATED_LIST, false));
  EXPECT_FALSE(manager.Can(*movie, MEDIA::Capability::EXTRAS_MANAGE, true))
      << "managing extras stays with the local library";
}

TEST(TestLibraryManager, KeepsTheLinksOfTheRelationAskedFor)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CFakeLibraryBackend>(std::string{FAKE})};
  const auto related =
      [](MEDIA::TYPE type, const std::string& id, const std::string& relatedType, int position = -1)
  {
    auto item{Listed(type, id)};
    SetRelatedType(*item, relatedType, position);
    return item;
  };
  backend->listed = {
      related(MEDIA::TYPE::EXTRA, "making of", "extra"),
      related(MEDIA::TYPE::EXTRA, "trailer", "trailer", 2),
      related(MEDIA::TYPE::EXTRA_FOLDER, "behind the scenes", "extra", 1),
      related(MEDIA::TYPE::MOVIE, "insurrection", "sequel"),
      related(MEDIA::TYPE::MOVIE, "a movie as an extra", "extra"),
      related(MEDIA::TYPE::EXTRA, "an extra as a sequel", "sequel"),
      related(MEDIA::TYPE::EXTRA, "undeclared", "x-teaser"),
      Listed(MEDIA::TYPE::MOVIE, "m1"),
  };
  manager.Register(backend);
  const auto labels = [](const CFileItemList& items)
  {
    std::vector<std::string> result;
    for (const auto& item : items)
      result.push_back(item->GetLabel());
    return result;
  };
  ListRequest request;
  request.kind = Kind{MEDIA::TYPE::EXTRA};
  request.of = MEDIA::TYPE::EXTRA;
  request.parent = Node{{std::string{FAKE}, MEDIA::TYPE::MOVIE, "m1"}, Kind{MEDIA::TYPE::MOVIE}};

  request.relation = Relation{true};
  CFileItemList extras;
  ASSERT_TRUE(manager.ListFrom(*backend, request, extras));
  EXPECT_EQ((std::vector<std::string>{"behind the scenes", "trailer", "making of"}), labels(extras))
      << "the extras and extras folders by their position, those without one last";
  EXPECT_EQ(request.relation, backend->requests.back().relation)
      << "the backend is asked for the relation";

  request.relation = Relation{true, "trailer"};
  CFileItemList trailers;
  ASSERT_TRUE(manager.ListFrom(*backend, request, trailers));
  EXPECT_EQ(std::vector<std::string>{"trailer"}, labels(trailers));

  request.kind = Kind{};
  request.of = MEDIA::TYPE::NONE;
  request.relation = Relation{false};
  CFileItemList others;
  ASSERT_TRUE(manager.ListFrom(*backend, request, others));
  EXPECT_EQ(std::vector<std::string>{"insurrection"}, labels(others))
      << "an extra is no related item, and a related item no extra";
}

TEST(TestLibraryManager, KeepsARelatedItemNobodyResolvesOnlyMarkedUnavailable)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CFakeLibraryBackend>(std::string{FAKE})};
  const auto unresolved = [](const std::string& label, bool unavailable)
  {
    auto item{std::make_shared<CFileItem>(label)};
    SetRelatedType(*item, std::string{RELATED::DISCOGRAPHY});
    if (unavailable)
      item->SetProperty(MEDIA::PROPERTY_UNAVAILABLE, true);
    return item;
  };
  backend->listed = {unresolved("not in any library", true), unresolved("unmarked", false)};
  manager.Register(backend);
  ListRequest request;
  request.parent = Node{{std::string{FAKE}, MEDIA::TYPE::ARTIST, "a1"}, Kind{MEDIA::TYPE::ARTIST}};

  request.relation = Relation{false, std::string{RELATED::DISCOGRAPHY}};
  CFileItemList discography;
  ASSERT_TRUE(manager.ListFrom(*backend, request, discography));
  ASSERT_EQ(1, discography.Size());
  EXPECT_EQ("not in any library", discography[0]->GetLabel());

  request.relation = Relation{true};
  CFileItemList extras;
  ASSERT_TRUE(manager.ListFrom(*backend, request, extras));
  EXPECT_TRUE(extras.IsEmpty()) << "an extra is always an item of a library";
}

TEST(TestLibraryManager, AWriteItDoesntAllowNeverReachesTheBackend)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CFakeLibraryBackend>(std::string{FAKE})};
  backend->capabilities = {MEDIA::Capability::PROGRESS};
  manager.Register(backend);
  const auto movie{Listed(MEDIA::TYPE::MOVIE, "m1")};

  ItemChanges rating;
  rating.userRating = 7;
  EXPECT_FALSE(manager.UpdateItem(*movie, rating));
  EXPECT_FALSE(manager.RefreshItem(*movie));
  EXPECT_FALSE(manager.RemoveItem(*movie));
  EXPECT_TRUE(backend->updates.empty());
  EXPECT_TRUE(backend->refreshed.empty());
  EXPECT_TRUE(backend->removed.empty());

  ItemChanges watched;
  watched.playCount = 1;
  EXPECT_TRUE(manager.UpdateItem(*movie, watched));
  EXPECT_EQ(1u, backend->updates.size());
}

TEST(TestLibraryManager, AHolderIsHandledAsAWholeIfItsBackendDeclaresItsType)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CFakeLibraryBackend>(std::string{FAKE})};
  backend->holders = {MEDIA::TYPE::TV_SHOW, MEDIA::TYPE::MOVIE};
  manager.Register(backend);

  EXPECT_TRUE(
      manager.HandlesAsWhole(*Listed(MEDIA::TYPE::TV_SHOW, "s1"), MEDIA::Capability::PROGRESS));
  EXPECT_FALSE(
      manager.HandlesAsWhole(*Listed(MEDIA::TYPE::SEASON, "s1/1"), MEDIA::Capability::PROGRESS));
  EXPECT_FALSE(
      manager.HandlesAsWhole(*Listed(MEDIA::TYPE::TV_SHOW, "s1"), MEDIA::Capability::USER_RATING));
  EXPECT_FALSE(
      manager.HandlesAsWhole(*Listed(MEDIA::TYPE::MOVIE, "m1"), MEDIA::Capability::PROGRESS))
      << "a movie holds nothing";
  EXPECT_FALSE(
      manager.HandlesAsWhole(CFileItem{"/tvshows/Show/", true}, MEDIA::Capability::PROGRESS));
}

TEST(TestLibraryManager, TheBackendRefreshesAndRemovesItsItems)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CFakeLibraryBackend>(std::string{FAKE})};
  backend->capabilities = WRITES;
  manager.Register(backend);
  const auto movie{Listed(MEDIA::TYPE::MOVIE, "m1")};
  const CFileItem file{"/movies/a.mkv", false};

  EXPECT_TRUE(manager.RefreshItem(*movie));
  EXPECT_TRUE(manager.RemoveItem(*movie));
  EXPECT_FALSE(manager.RefreshItem(file));
  EXPECT_FALSE(manager.RemoveItem(file));
  EXPECT_EQ((std::vector<std::string>{"m1"}), backend->refreshed);
  EXPECT_EQ((std::vector<std::string>{"m1"}), backend->removed);

  backend->storesChanges = false;
  EXPECT_FALSE(manager.RemoveItem(*movie));
}

TEST(TestLibraryManager, AnItemIsUpdatingWhileItsChangeWaitsForTheBackend)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CFakeLibraryBackend>(std::string{FAKE})};
  backend->capabilities = WRITES;
  manager.Register(backend);
  const auto movie{Listed(MEDIA::TYPE::MOVIE, "m1")};
  ItemChanges changes;
  changes.userRating = 4;

  EXPECT_TRUE(manager.UpdateItem(*movie, changes));
  EXPECT_TRUE(manager.IsUpdating(*movie, MEDIA::Capability::USER_RATING));
  EXPECT_FALSE(manager.IsUpdating(*movie, MEDIA::Capability::EDIT_DETAILS));

  backend->storesChanges = false;
  EXPECT_FALSE(manager.RefreshItem(*movie));
  EXPECT_FALSE(manager.IsUpdating(*movie, MEDIA::Capability::REFRESH));
  EXPECT_TRUE(manager.IsUpdating(*movie, MEDIA::Capability::USER_RATING));
  EXPECT_FALSE(manager.UpdateItem(*movie, changes));
  EXPECT_FALSE(manager.IsUpdating(*movie, MEDIA::Capability::USER_RATING))
      << "a failed write ends the item's busy state";
}

TEST(TestLibraryManager, ArtRelativeToTheServerGetsAPathWithoutItsAccess)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CFakeLibraryBackend>(std::string{FAKE})};
  const auto movie{Listed(MEDIA::TYPE::MOVIE, "m1")};
  movie->SetArt({{"poster", "Items/m1/Images/Primary?tag=ab"},
                 {"fanart", "http://other/fanart.jpg"},
                 {"set.poster", "Items/c1/Images/Primary"}});
  SActorInfo actor;
  actor.strName = "Anna";
  actor.thumb = "People/a1/Images/Primary";
  movie->GetVideoInfoTag()->m_cast.push_back(actor);
  backend->listed = {movie};
  backend->artChoices = {"Items/m1/Images/Primary/1", "http://other/poster.jpg"};
  backend->capabilities = WRITES;
  manager.Register(backend);

  const std::shared_ptr<CFileItem> listed{ListedFrom(manager, *backend, "m1")};
  ASSERT_TRUE(listed);
  EXPECT_EQ(CMediaPath::ArtPath(FAKE, "Items/m1/Images/Primary?tag=ab"), listed->GetArt("poster"));
  EXPECT_EQ("http://other/fanart.jpg", listed->GetArt("fanart"));
  EXPECT_EQ(CMediaPath::ArtPath(FAKE, "Items/c1/Images/Primary"), listed->GetArt("set.poster"));
  EXPECT_EQ(listed->GetArt("poster"),
            manager.GetItem(*MEDIA::ReferenceOf(*movie))->GetArt("poster"));
  EXPECT_EQ(CMediaPath::ArtPath(FAKE, "People/a1/Images/Primary"),
            listed->GetVideoInfoTag()->m_cast.at(0).thumb);

  CFileItemList choices;
  ASSERT_TRUE(manager.GetArtChoices(*MEDIA::ReferenceOf(*movie), "poster", "", choices));
  EXPECT_EQ(CMediaPath::ArtPath(FAKE, "Items/m1/Images/Primary/1"), choices[0]->GetPath());
  EXPECT_EQ("http://other/poster.jpg", choices[1]->GetPath());

  // The backend is told the image it gave
  ItemChanges changes;
  changes.art.emplace("poster", ItemChanges::Art{choices[0]->GetPath()});
  EXPECT_TRUE(manager.UpdateItem(*movie, changes));
  EXPECT_EQ("Items/m1/Images/Primary/1", backend->updates.at(0).second.art.at("poster").image);
}

TEST(TestLibraryManager, TheAccessToAServerIsAskedOnceAndRenewedWhenRefused)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CFakeLibraryBackend>(std::string{FAKE})};
  backend->access = Access{"https://server/", {{"api_key", "k1"}}, {}};
  manager.Register(backend);

  EXPECT_EQ(backend->access, manager.GetAccess(FAKE));
  EXPECT_EQ(backend->access, manager.GetAccess(FAKE));
  EXPECT_EQ(1, backend->accessAsked);

  const Access refused{*backend->access};
  backend->access->query["api_key"] = "k2";
  EXPECT_EQ(backend->access, manager.RenewAccess(FAKE, refused));
  EXPECT_EQ(2, backend->accessAsked);
  // Refused again with what was renewed since: the renewed access is the answer
  EXPECT_EQ(backend->access, manager.RenewAccess(FAKE, refused));
  EXPECT_EQ(2, backend->accessAsked);

  manager.ForgetAccess(FAKE);
  manager.GetAccess(FAKE);
  EXPECT_EQ(3, backend->accessAsked);

  backend->available = false;
  manager.ForgetAccess(FAKE);
  EXPECT_FALSE(manager.GetAccess(FAKE));
  EXPECT_FALSE(manager.GetAccess("library.backend.fake/unknown"));
}

TEST(TestLibraryManager, TheURLOfArtOnTheServerHasTheQueryAndTheHeaders)
{
  EXPECT_EQ("https://server/Items/1/Images/Primary?tag=ab&api_key=k%201",
            CLibraryManager::ArtUrlOf(Access{"https://server", {{"api_key", "k 1"}}, {}},
                                      "Items/1/Images/Primary?tag=ab"));
  EXPECT_EQ("https://server/emby/Items/1|Authorization=Token%20abc",
            CLibraryManager::ArtUrlOf(
                Access{"https://server/emby/", {}, {{"Authorization", "Token abc"}}}, "/Items/1"));
}

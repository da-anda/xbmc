/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "FileItemList.h"
#include "addons/Repository.h"
#include "addons/addoninfo/AddonInfo.h"
#include "addons/addoninfo/AddonInfoBuilder.h"
#include "addons/addoninfo/AddonType.h"
#include "library/AddonBackend.h"
#include "library/AddonBackends.h"
#include "media/LibraryItemReference.h"
#include "utils/XBMCTinyXML2.h"

#include <memory>
#include <set>

#include <gtest/gtest.h>

using namespace KODI;
using namespace KODI::LIBRARIES;

namespace
{
//! The library backend extension of an add-on, with \p declarations inside it
ADDON::AddonInfoPtr Declaring(const std::string& declarations)
{
  CXBMCTinyXML2 doc;
  EXPECT_TRUE(doc.Parse(R"(<addon id="library.backend.test" name="Test" version="1.0.0">)"
                        R"(<extension point="kodi.library.backend" content="movies">)" +
                        declarations + "</extension></addon>"));
  const ADDON::AddonInfoPtr info{
      ADDON::CAddonInfoBuilder::Generate(doc.RootElement(), ADDON::RepositoryDirInfo{})};
  EXPECT_NE(nullptr, info);
  EXPECT_NE(nullptr, info ? info->Type(ADDON::AddonType::LIBRARY_BACKEND) : nullptr);
  return info;
}

//! What the library backend extension of an add-on declares, with \p declarations inside it
std::set<MEDIA::Capability> StoredOf(const std::string& declarations,
                                     std::vector<std::string>& ignored)
{
  const ADDON::AddonInfoPtr info{Declaring(declarations)};
  const ADDON::CAddonType* type{info ? info->Type(ADDON::AddonType::LIBRARY_BACKEND) : nullptr};
  return type ? CAddonBackends::StoredOf(*type, ignored) : std::set<MEDIA::Capability>{};
}

ArtOptions ArtOptionsOf(const std::string& declarations)
{
  const ADDON::AddonInfoPtr info{Declaring(declarations)};
  const ADDON::CAddonType* type{info ? info->Type(ADDON::AddonType::LIBRARY_BACKEND) : nullptr};
  return type ? CAddonBackends::ArtOptionsOf(*type) : ArtOptions{};
}

std::vector<MEDIA::MediaType> HoldersOf(const std::string& declarations)
{
  const ADDON::AddonInfoPtr info{Declaring(declarations)};
  const ADDON::CAddonType* type{info ? info->Type(ADDON::AddonType::LIBRARY_BACKEND) : nullptr};
  return type ? CAddonBackends::HoldersOf(*type) : std::vector<MEDIA::MediaType>{};
}

class CFakeConnection : public IAddonBackendConnection
{
public:
  bool List(const std::string& backendId, const ListRequest& request, CFileItemList& items) override
  {
    asked.push_back(backendId);
    items.Add(std::make_shared<CFileItem>("item"));
    return true;
  }
  std::shared_ptr<CFileItem> GetItem(const std::string& backendId,
                                     const MEDIA::ItemReference& reference,
                                     const std::set<Detail>& details) override
  {
    asked.push_back(backendId);
    return std::make_shared<CFileItem>(reference.id);
  }
  bool Update(const std::string& backendId,
              const MEDIA::ItemReference& reference,
              const ItemChanges& changes) override
  {
    updated.push_back(reference.id);
    return true;
  }
  bool Refresh(const std::string& backendId, const MEDIA::ItemReference& reference) override
  {
    updated.push_back("refresh " + reference.id);
    return true;
  }
  bool Remove(const std::string& backendId, const MEDIA::ItemReference& reference) override
  {
    updated.push_back("remove " + reference.id);
    return true;
  }
  std::vector<PlaybackOption> ResolveSource(const std::string& backendId,
                                            const MEDIA::ItemReference& reference,
                                            const std::string& sourceId) override
  {
    return {{"http://server/" + reference.id + "/" + sourceId, {}}};
  }
  std::optional<Access> DescribeAccess(const std::string& backendId) override
  {
    return Access{"https://server/", {{"api_key", "k1"}}, {}};
  }
  std::vector<std::string> ListArtTypes(const std::string& backendId,
                                        const MEDIA::ItemReference& reference) override
  {
    return {"poster", "clearlogo"};
  }
  bool ListArt(const std::string& backendId,
               const MEDIA::ItemReference& reference,
               const std::string& artType,
               const std::string& folder,
               CFileItemList& choices) override
  {
    choices.Add(std::make_shared<CFileItem>(reference.id + "/" + folder + artType + ".jpg", false));
    return true;
  }

  std::vector<std::string> asked;
  std::vector<std::string> updated;
};

//! Has movies only
class CMoviesConnection : public IAddonBackendConnection
{
public:
  bool List(const std::string& backendId, const ListRequest& request, CFileItemList& items) override
  {
    requests.push_back(request);
    if (request.kind.type == MEDIA::TYPE::MOVIE)
      items.Add(std::make_shared<CFileItem>("movie"));
    return true;
  }
  std::shared_ptr<CFileItem> GetItem(const std::string& backendId,
                                     const MEDIA::ItemReference& reference,
                                     const std::set<Detail>& details) override
  {
    return nullptr;
  }

  std::vector<ListRequest> requests;
};
} // namespace

TEST(TestAddonBackend, AnswersOnlyWhileConnected)
{
  CAddonBackend backend{"library.backend.test", "srv1", "Test", "", {"movies"}};
  EXPECT_EQ("library.backend.test/srv1", backend.GetId());

  CFileItemList items;
  EXPECT_FALSE(backend.List({}, items));

  const auto connection{std::make_shared<CFakeConnection>()};
  backend.Connect(connection);
  EXPECT_TRUE(backend.List({}, items));
  EXPECT_EQ(1, items.Size());
  EXPECT_EQ((std::vector<std::string>{"library.backend.test/srv1"}), connection->asked);

  const MEDIA::ItemReference movie{"library.backend.test/srv1", MEDIA::TYPE::MOVIE, "m1"};
  const auto item{backend.GetItem(movie, {})};
  ASSERT_TRUE(item);
  EXPECT_EQ("m1", item->GetLabel());

  backend.Connect(nullptr);
  EXPECT_FALSE(backend.List({}, items));
  EXPECT_FALSE(backend.GetItem(movie, {}));
}

TEST(TestAddonBackend, ShowsItsAddonsNameAndIcon)
{
  const CAddonBackend backend{
      "library.backend.test", "srv1", "Server", "special://home/addons/test/icon.png", {"movies"}};
  EXPECT_EQ("Server", backend.GetName());
  EXPECT_EQ("special://home/addons/test/icon.png", backend.GetIcon());
}

TEST(TestAddonBackend, ContentTypesKodiKnows)
{
  std::vector<std::string> unknown;
  EXPECT_EQ((std::vector<std::string>{"movies", "music"}),
            CAddonBackends::ContentTypesOf(" movies  homevideos music movies", unknown));
  EXPECT_EQ((std::vector<std::string>{"homevideos"}), unknown);
}

TEST(TestAddonBackend, LearnsWhatItHasWhileConnected)
{
  CAddonBackend backend{"library.backend.test", "srv1", "Test", "", {"movies", "tvshows"}};
  const auto connection{std::make_shared<CMoviesConnection>()};
  backend.Connect(connection);
  EXPECT_EQ(std::nullopt, backend.HasContent(Content::MOVIES));

  backend.LearnContent();
  EXPECT_EQ(true, backend.HasContent(Content::MOVIES));
  EXPECT_EQ(false, backend.HasContent(Content::TV_SHOWS));
  // Not of its content types, or not asked
  EXPECT_EQ(std::nullopt, backend.HasContent(Content::MUSIC_VIDEOS));
  EXPECT_EQ(std::nullopt, backend.HasContent(Content::SONGS));
  EXPECT_EQ(std::nullopt, backend.HasContent(Content::SINGLES));
  ASSERT_FALSE(connection->requests.empty());
  for (const auto& request : connection->requests)
    EXPECT_EQ(1, request.sorting.limitEnd);

  backend.Connect(nullptr);
  EXPECT_EQ(std::nullopt, backend.HasContent(Content::MOVIES));
}

TEST(TestAddonBackend, StartsWithWhatItHadUntilItLearnsWhatItHas)
{
  CAddonBackend backend{"library.backend.test", "srv1", "Test", "", {"movies", "tvshows"}};
  const auto connection{std::make_shared<CMoviesConnection>()};
  backend.Connect(connection);
  backend.SetContent({{"movie", false}, {"tvshow", true}, {"song", true}, {"unknown", true}});
  EXPECT_EQ(false, backend.HasContent(Content::MOVIES));
  EXPECT_EQ(true, backend.HasContent(Content::TV_SHOWS));
  EXPECT_EQ(std::nullopt, backend.HasContent(Content::SONGS)) << "not of its content types";
  EXPECT_EQ((std::map<std::string, bool, std::less<>>{{"movie", false}, {"tvshow", true}}),
            backend.GetContent());

  backend.LearnContent();
  EXPECT_EQ((std::map<std::string, bool, std::less<>>{
                {"movie", true}, {"set", false}, {"tvshow", false}}),
            backend.GetContent());
}

TEST(TestAddonBackend, ItsItemsHaveNoPlayStateUnlessItStoresIt)
{
  const CAddonBackend backend{"library.backend.test", "srv1", "Test", "", {"movies"}};
  const CFileItem movie{"media://backends/library.backend.test/srv1/items/movie/m1/", false};

  EXPECT_FALSE(backend.Can(movie, MEDIA::Capability::PROGRESS));
  EXPECT_FALSE(backend.Can(movie, MEDIA::Capability::RESUME));
}

TEST(TestAddonBackend, StoresWhatItDeclares)
{
  std::vector<std::string> ignored;
  EXPECT_EQ((std::set{MEDIA::Capability::PROGRESS, MEDIA::Capability::USER_RATING}),
            StoredOf(R"(<capability type="progress"/><capability type="resume"/>)"
                     R"(<capability type="userrating"/>)",
                     ignored));
  EXPECT_EQ((std::set{MEDIA::Capability::CHOOSE_ART, MEDIA::Capability::EDIT_DETAILS}),
            StoredOf(R"(<capability type="chooseart"/><capability type="editdetails"/>)", ignored));
  EXPECT_EQ((std::set{MEDIA::Capability::REFRESH, MEDIA::Capability::DELETE}),
            StoredOf(R"(<capability type="refresh"/><capability type="delete"/>)", ignored));
  EXPECT_EQ((std::vector<std::string>{"resume"}), ignored);

  CAddonBackend backend{"library.backend.test",       "srv1", "Test", "", {"tvshows"},
                        {MEDIA::Capability::PROGRESS}};
  const CFileItem show{"media://backends/library.backend.test/srv1/items/tvshow/s1/", true};
  EXPECT_TRUE(backend.Stores(MEDIA::Capability::RESUME));
  EXPECT_TRUE(backend.Can(show, MEDIA::Capability::PROGRESS));
  EXPECT_FALSE(backend.Can(show, MEDIA::Capability::RESUME));

  const MEDIA::ItemReference episode{"library.backend.test/srv1", MEDIA::TYPE::EPISODE, "e1"};
  EXPECT_FALSE(backend.UpdateItem(episode, {}));
  const auto connection{std::make_shared<CFakeConnection>()};
  backend.Connect(connection);
  EXPECT_TRUE(backend.UpdateItem(episode, {}));
  EXPECT_EQ((std::vector<std::string>{"e1"}), connection->updated);
}

TEST(TestAddonBackend, ValidInstanceIds)
{
  EXPECT_TRUE(CAddonBackends::IsValidInstanceId("server-1.user_2"));
  EXPECT_FALSE(CAddonBackends::IsValidInstanceId(""));
  EXPECT_FALSE(CAddonBackends::IsValidInstanceId("123"));
  EXPECT_FALSE(CAddonBackends::IsValidInstanceId("Server"));
  EXPECT_FALSE(CAddonBackends::IsValidInstanceId("a/b"));
  EXPECT_FALSE(CAddonBackends::IsValidInstanceId(std::string(65, 'a')));
}

TEST(TestAddonBackend, IsAvailableWhileConnectedAndOnline)
{
  CAddonBackend backend{"library.backend.test", "srv1", "Test", "", {"movies"}};
  const auto first{std::make_shared<CFakeConnection>()};
  EXPECT_FALSE(backend.IsAvailable());
  EXPECT_FALSE(backend.MarkContentKnown(first.get())) << "not connected";
  backend.Connect(first);
  EXPECT_FALSE(backend.IsAvailable()) << "not before it is known what it has";
  EXPECT_FALSE(backend.MarkContentKnown(nullptr)) << "for a connection that went away";
  EXPECT_TRUE(backend.MarkContentKnown(first.get()));
  EXPECT_FALSE(backend.MarkContentKnown(first.get())) << "available already";
  EXPECT_TRUE(backend.IsAvailable());

  EXPECT_TRUE(backend.SetOnline(false));
  EXPECT_FALSE(backend.SetOnline(false));
  EXPECT_FALSE(backend.IsAvailable());
  EXPECT_TRUE(backend.SetOnline(true));
  EXPECT_TRUE(backend.IsAvailable());

  backend.SetOnline(false);
  const auto second{std::make_shared<CFakeConnection>()};
  backend.Connect(second);
  EXPECT_FALSE(backend.IsAvailable()) << "registering again learns what it has again";
  EXPECT_FALSE(backend.MarkContentKnown(first.get())) << "not for the connection before";
  backend.MarkContentKnown(second.get());
  EXPECT_TRUE(backend.IsAvailable()) << "and starts online";
}

TEST(TestAddonBackend, RatesWhatItDeclaresItRates)
{
  CAddonBackend backend{"library.backend.test",          "srv1", "Test", "", {"movies"},
                        {MEDIA::Capability::USER_RATING}};
  CFileItem movie{"media://backends/library.backend.test/srv1/items/movie/m1", false};
  MEDIA::SetReference(movie, {"library.backend.test/srv1", MEDIA::TYPE::MOVIE, "m1"});
  CFileItem set{"media://backends/library.backend.test/srv1/items/set/c1/", true};
  MEDIA::SetReference(set, {"library.backend.test/srv1", MEDIA::TYPE::VIDEO_COLLECTION, "c1"});

  EXPECT_TRUE(backend.Can(movie, MEDIA::Capability::USER_RATING));
  EXPECT_TRUE(backend.Can(set, MEDIA::Capability::USER_RATING))
      << "any of its items, whatever type";

  const auto connection{std::make_shared<CFakeConnection>()};
  backend.Connect(connection);
  const MEDIA::ItemReference reference{"library.backend.test/srv1", MEDIA::TYPE::MOVIE, "m1"};
  ItemChanges rating;
  rating.userRating = 7;
  EXPECT_TRUE(backend.UpdateItem(reference, rating));
  // What it doesn't declare it stores never reaches it
  ItemChanges played;
  played.playCount = 1;
  EXPECT_FALSE(backend.UpdateItem(reference, played));
  EXPECT_EQ((std::vector<std::string>{"m1"}), connection->updated);
}

TEST(TestAddonBackend, AnItemNamesTheCapabilitiesThatApplyToIt)
{
  CAddonBackend backend{"library.backend.test",
                        "srv1",
                        "Test",
                        "",
                        {"tvshows"},
                        {MEDIA::Capability::PROGRESS, MEDIA::Capability::USER_RATING}};
  CFileItem season{"media://backends/library.backend.test/srv1/items/season/s1/", true};
  MEDIA::SetReference(season, {"library.backend.test/srv1", MEDIA::TYPE::SEASON, "s1"});
  EXPECT_TRUE(backend.Can(season, MEDIA::Capability::USER_RATING));

  CAddonBackend::SetCapabilities(season, {"progress"});
  EXPECT_FALSE(backend.Can(season, MEDIA::Capability::USER_RATING));
  EXPECT_TRUE(backend.Can(season, MEDIA::Capability::PROGRESS));
}

TEST(TestAddonBackend, OffersTheArtOfItsItemsIfItDeclaresChoosingIt)
{
  CAddonBackend backend{"library.backend.test", "srv1", "Test", "", {"movies"}};
  CFileItem movie{"media://backends/library.backend.test/srv1/items/movie/m1", false};
  MEDIA::SetReference(movie, {"library.backend.test/srv1", MEDIA::TYPE::MOVIE, "m1"});
  const MEDIA::ItemReference reference{"library.backend.test/srv1", MEDIA::TYPE::MOVIE, "m1"};
  const auto connection{std::make_shared<CFakeConnection>()};
  backend.Connect(connection);
  EXPECT_FALSE(backend.Can(movie, MEDIA::Capability::CHOOSE_ART));
  CFileItemList choices;
  EXPECT_FALSE(backend.GetArtChoices(reference, "poster", "", choices));

  EXPECT_TRUE(backend.GetArtTypes(reference).empty());
  EXPECT_FALSE(backend.GetArtOptions(reference, "poster").upload);

  CAddonBackend choosing{"library.backend.test",         "srv1", "Test", "", {"movies"},
                         {MEDIA::Capability::CHOOSE_ART}};
  choosing.Connect(connection);
  EXPECT_TRUE(choosing.Can(movie, MEDIA::Capability::CHOOSE_ART));
  EXPECT_EQ((std::vector<std::string>{"poster", "clearlogo"}), choosing.GetArtTypes(reference));
  ASSERT_TRUE(choosing.GetArtChoices(reference, "poster", "", choices));
  ASSERT_EQ(1, choices.Size());
  EXPECT_EQ("m1/poster.jpg", choices[0]->GetPath());
  choices.Clear();
  ASSERT_TRUE(choosing.GetArtChoices(reference, "poster", "tmdb/", choices));
  EXPECT_EQ("m1/tmdb/poster.jpg", choices[0]->GetPath());
  ItemChanges changes;
  changes.art.emplace("poster", ItemChanges::Art{"m1/poster.jpg"});
  EXPECT_TRUE(choosing.UpdateItem(reference, changes));
  EXPECT_FALSE(backend.UpdateItem(reference, changes));

  // An image file only if it declares uploading
  ItemChanges file;
  file.art.emplace("poster", ItemChanges::Art{"/pictures/poster.jpg", true});
  EXPECT_FALSE(choosing.UpdateItem(reference, file));
  CAddonBackend uploading{
      "library.backend.test", "srv1", "Test", "", {"movies"}, {MEDIA::Capability::CHOOSE_ART},
      ArtOptions{true, false}};
  uploading.Connect(connection);
  EXPECT_TRUE(uploading.GetArtOptions(reference, "poster").upload);
  EXPECT_FALSE(uploading.GetArtOptions(reference, "poster").mirror);
  EXPECT_TRUE(uploading.UpdateItem(reference, file));

  CFileItem album{"media://backends/library.backend.test/srv1/items/album/a1/", true};
  MEDIA::SetReference(album, {"library.backend.test/srv1", MEDIA::TYPE::ALBUM, "a1"});
  EXPECT_TRUE(choosing.Can(album, MEDIA::Capability::CHOOSE_ART));
}

TEST(TestAddonBackend, DeclaresWhatItDoesWithArtOnChoosingIt)
{
  EXPECT_FALSE(ArtOptionsOf(R"(<capability type="chooseart"/>)").upload);
  EXPECT_FALSE(ArtOptionsOf(R"(<capability type="chooseart"/>)").addArtType);
  const ArtOptions options{
      ArtOptionsOf(R"(<capability type="progress"/>)"
                   R"(<capability type="chooseart" upload="true" addarttype="true"/>)")};
  EXPECT_TRUE(options.upload);
  EXPECT_TRUE(options.addArtType);
  EXPECT_FALSE(ArtOptionsOf(R"(<capability type="progress" upload="true"/>)").upload);
}

TEST(TestAddonBackend, DeclaresTheHoldersItMarksAsAWhole)
{
  EXPECT_EQ((std::vector<MEDIA::MediaType>{MEDIA::TYPE::TV_SHOW, MEDIA::TYPE::SEASON}),
            HoldersOf(R"(<capability type="progress" holders="tvshow season movie unknown"/>)"))
      << "only types that hold others";
  EXPECT_TRUE(HoldersOf(R"(<capability type="chooseart" holders="tvshow"/>)").empty());

  CAddonBackend marking{
      "library.backend.test", "srv1", "", "", {"tvshows"}, {MEDIA::Capability::PROGRESS}, {},
      {MEDIA::TYPE::TV_SHOW}};
  EXPECT_TRUE(marking.HandlesAsWhole(MEDIA::Capability::PROGRESS, MEDIA::TYPE::TV_SHOW));
  EXPECT_FALSE(marking.HandlesAsWhole(MEDIA::Capability::PROGRESS, MEDIA::TYPE::SEASON));
  CAddonBackend notStoring{"library.backend.test", "srv1", "", "", {"tvshows"}, {}, {},
                           {MEDIA::TYPE::TV_SHOW}};
  EXPECT_FALSE(notStoring.HandlesAsWhole(MEDIA::Capability::PROGRESS, MEDIA::TYPE::TV_SHOW));
}

TEST(TestAddonBackend, EditsTheDetailsOfItsItemsIfItDeclaresIt)
{
  CAddonBackend backend{"library.backend.test", "srv1", "Test", "", {"movies"}};
  CAddonBackend editing{"library.backend.test",           "srv1", "Test", "", {"movies"},
                        {MEDIA::Capability::EDIT_DETAILS}};
  CFileItem movie{"media://backends/library.backend.test/srv1/items/movie/m1", false};
  MEDIA::SetReference(movie, {"library.backend.test/srv1", MEDIA::TYPE::MOVIE, "m1"});
  const auto connection{std::make_shared<CFakeConnection>()};
  backend.Connect(connection);
  editing.Connect(connection);

  EXPECT_FALSE(backend.Can(movie, MEDIA::Capability::EDIT_DETAILS));
  EXPECT_TRUE(editing.Can(movie, MEDIA::Capability::EDIT_DETAILS));
  ItemChanges changes;
  changes.sortTitle = "One";
  EXPECT_FALSE(backend.UpdateItem(*MEDIA::ReferenceOf(movie), changes));
  EXPECT_TRUE(editing.UpdateItem(*MEDIA::ReferenceOf(movie), changes));
}

TEST(TestAddonBackend, RefreshesAndRemovesItsItemsIfItDeclaresIt)
{
  CAddonBackend backend{"library.backend.test", "srv1", "Test", "", {"movies"}};
  CAddonBackend managing{"library.backend.test",
                         "srv1",
                         "Test",
                         "",
                         {"movies"},
                         {MEDIA::Capability::REFRESH, MEDIA::Capability::DELETE}};
  CFileItem movie{"media://backends/library.backend.test/srv1/items/movie/m1", false};
  const MEDIA::ItemReference reference{"library.backend.test/srv1", MEDIA::TYPE::MOVIE, "m1"};
  MEDIA::SetReference(movie, reference);
  const auto connection{std::make_shared<CFakeConnection>()};
  backend.Connect(connection);
  managing.Connect(connection);

  EXPECT_FALSE(backend.Can(movie, MEDIA::Capability::REFRESH));
  EXPECT_FALSE(backend.RefreshItem(reference));
  EXPECT_FALSE(backend.RemoveItem(reference));
  EXPECT_TRUE(managing.Can(movie, MEDIA::Capability::REFRESH));
  EXPECT_TRUE(managing.Can(movie, MEDIA::Capability::DELETE));
  EXPECT_TRUE(managing.RefreshItem(reference));
  EXPECT_TRUE(managing.RemoveItem(reference));
  EXPECT_EQ((std::vector<std::string>{"refresh m1", "remove m1"}), connection->updated);

  // Any item of the backend, whatever shows a way to refresh it
  CFileItem album{"media://backends/library.backend.test/srv1/items/album/a1/", true};
  MEDIA::SetReference(album, {"library.backend.test/srv1", MEDIA::TYPE::ALBUM, "a1"});
  CFileItem artist{"media://backends/library.backend.test/srv1/items/person/p1/", true};
  MEDIA::SetReference(artist, {"library.backend.test/srv1", MEDIA::TYPE::PERSON, "p1"});
  EXPECT_TRUE(managing.Can(album, MEDIA::Capability::REFRESH));
  EXPECT_TRUE(managing.Can(artist, MEDIA::Capability::REFRESH));
  EXPECT_TRUE(managing.Can(album, MEDIA::Capability::DELETE));
}

TEST(TestAddonBackend, ResolvesTheSourcesOfItsItemsWhileConnected)
{
  CAddonBackend backend{"library.backend.test", "srv1", "Test", "", {"movies"}};
  const MEDIA::ItemReference reference{"library.backend.test/srv1", MEDIA::TYPE::MOVIE, "m1"};
  EXPECT_TRUE(backend.ResolveSource(reference, "s1").empty());

  backend.Connect(std::make_shared<CFakeConnection>());
  const std::vector<PlaybackOption> options{backend.ResolveSource(reference, "s1")};
  ASSERT_EQ(1u, options.size());
  EXPECT_EQ("http://server/m1/s1", options[0].url);
}

TEST(TestAddonBackend, TellsHowItsServerIsReachedWhileConnected)
{
  CAddonBackend backend{"library.backend.test", "srv1", "Test", "", {"movies"}};
  EXPECT_FALSE(backend.GetAccess());

  backend.Connect(std::make_shared<CFakeConnection>());
  EXPECT_EQ((Access{"https://server/", {{"api_key", "k1"}}, {}}), backend.GetAccess());
}

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "interfaces/AnnouncementEvents.h"
#include "library/LibraryChanges.h"
#include "library/LibraryManager.h"
#include "library/LibraryVariants.h"
#include "library/test/CachedListings.h"
#include "library/test/FakeLibraryBackend.h"
#include "media/ItemCapabilities.h"
#include "media/LibraryItemReference.h"
#include "threads/Event.h"
#include "video/VideoInfoTag.h"

#include <algorithm>
#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include <gtest/gtest.h>

using namespace KODI;
using namespace KODI::LIBRARIES;
using KODI::LIBRARIES::TEST::CCachedListings;
using KODI::LIBRARIES::TEST::CFakeLibraryBackend;
namespace LIBRARY = ANNOUNCEMENT::EVENT::LIBRARY;

namespace
{
const std::string FAKE{"library.backend.fake/srv1"};

MEDIA::ItemReference Movie(const std::string& id)
{
  return {FAKE, MEDIA::TYPE::MOVIE, id};
}

//! The names of types, sorted
std::vector<std::string> NamesOf(const std::vector<MEDIA::MediaType>& types)
{
  std::vector<std::string> names;
  for (const auto& type : types)
    names.push_back(MEDIA::NameOf(type));
  std::ranges::sort(names);
  return names;
}

class TestLibraryChanges : public ::testing::Test
{
protected:
  TestLibraryChanges()
  {
    m_manager.Register(m_backend);
    auto item{std::make_shared<CFileItem>("Movie One")};
    item->GetVideoInfoTag()->SetPlayCount(1);
    MEDIA::SetReference(*item, Movie("m1"));
    m_backend->listed = {item};
    m_backend->stored = {MEDIA::Capability::PROGRESS};
  }

  //! The announcements, as library backend events
  std::vector<ANNOUNCEMENT::LibraryBackendEvent> Announced() const
  {
    std::vector<ANNOUNCEMENT::LibraryBackendEvent> events;
    for (const auto& announcement : m_announced)
    {
      if (const auto* event = std::get_if<ANNOUNCEMENT::LibraryBackendEvent>(&announcement))
        events.push_back(*event);
    }
    return events;
  }

  CLibraryManager m_manager;
  std::shared_ptr<CFakeLibraryBackend> m_backend{std::make_shared<CFakeLibraryBackend>(FAKE)};
  std::vector<ANNOUNCEMENT::Announcement> m_announced;
  CLibraryChanges m_changes{m_manager, std::chrono::milliseconds{0},
                            [this](const ANNOUNCEMENT::Announcement& announcement)
                            { m_announced.push_back(announcement); }};
};
} // namespace

TEST_F(TestLibraryChanges, AChangedItemIsListedAgainAndAnnounced)
{
  m_changes.ItemsChanged(FAKE, {Movie("m1")});
  m_changes.ItemsChanged(FAKE, {Movie("m1")});
  EXPECT_TRUE(Announced().empty()) << "reports are combined until they are handled";
  m_changes.Flush();

  // One item through a call of its own
  EXPECT_TRUE(m_backend->requests.empty());
  ASSERT_EQ(1u, m_backend->itemsAsked.size());
  EXPECT_EQ(Movie("m1"), m_backend->itemsAsked[0].first);
  const auto events{Announced()};
  ASSERT_EQ(2u, events.size());
  const auto* update{std::get_if<LIBRARY::Update>(&events[0])};
  ASSERT_NE(nullptr, update);
  ASSERT_NE(nullptr, update->item);
  EXPECT_EQ("media://backends/library.backend.fake/srv1/items/movie/m1", update->item->GetPath());
  EXPECT_EQ(1, update->item->GetVideoInfoTag()->GetPlayCount());
  EXPECT_EQ((std::vector<std::string>{"movie"}), NamesOf(update->affected));
  const auto* holding{std::get_if<LIBRARY::Refresh>(&events[1])};
  ASSERT_NE(nullptr, holding);
  EXPECT_EQ((std::vector<std::string>{"set"}), NamesOf(holding->affected))
      << "the listings of the types holding it, which may show what changed";
  EXPECT_EQ(0, m_backend->learned);
}

TEST_F(TestLibraryChanges, AVariantsChangedProgressAlsoChangesItsItem)
{
  auto cut{std::make_shared<CFileItem>("Movie One")};
  MEDIA::SetReference(*cut, Movie("m1-dc"));
  SetVariantOf(*cut, "m1");
  m_backend->listed.push_back(cut);

  m_changes.ItemsChanged(FAKE, {Movie("m1-dc")}, {MEDIA::Capability::USER_RATING});
  m_changes.Flush();
  EXPECT_EQ(1u, Announced().size()) << "its item shows nothing of a variant's rating";

  m_announced.clear();
  m_changes.ItemsChanged(FAKE, {Movie("m1-dc")}, {MEDIA::Capability::PROGRESS});
  m_changes.Flush();
  const auto events{Announced()};
  ASSERT_EQ(3u, events.size());
  const auto* item{std::get_if<LIBRARY::Update>(&events[1])};
  ASSERT_NE(nullptr, item);
  ASSERT_NE(nullptr, item->item);
  EXPECT_EQ(Movie("m1"), MEDIA::ReferenceOf(*item->item)) << "listed again, with the progress";
}

TEST_F(TestLibraryChanges, SeveralChangedItemsAreListedAgainByTheirIds)
{
  auto second{std::make_shared<CFileItem>("Movie Two")};
  MEDIA::SetReference(*second, Movie("m2"));
  m_backend->listed.push_back(second);

  m_changes.ItemsChanged(FAKE, {Movie("m1"), Movie("m2")});
  m_changes.Flush();

  EXPECT_TRUE(m_backend->itemsAsked.empty());
  ASSERT_EQ(1u, m_backend->requests.size());
  EXPECT_EQ((std::vector<std::string>{"m1", "m2"}), m_backend->requests[0].ids);
  const auto events{Announced()};
  ASSERT_EQ(3u, events.size()) << "one refresh of the types holding them for both";
  EXPECT_TRUE(std::holds_alternative<LIBRARY::Refresh>(events[2]));
}

TEST_F(TestLibraryChanges, WhatChangedDecidesWhichHoldersAreAffected)
{
  m_changes.ItemsChanged(FAKE, {Movie("m1")}, {MEDIA::Capability::USER_RATING});
  m_changes.Flush();
  auto events{Announced()};
  ASSERT_EQ(1u, events.size());
  const auto* rated{std::get_if<LIBRARY::Update>(&events[0])};
  ASSERT_NE(nullptr, rated);
  EXPECT_EQ((std::vector<std::string>{"movie"}), NamesOf(rated->affected))
      << "a set shows nothing of its movies' ratings";
  EXPECT_EQ(std::set<MEDIA::Capability>{MEDIA::Capability::USER_RATING}, rated->changed)
      << "what changed, so a window keeps the labels its listing gave the item";

  m_announced.clear();
  m_changes.ItemsChanged(FAKE, {Movie("m1")}, {MEDIA::Capability::PROGRESS});
  m_changes.Flush();
  events = Announced();
  ASSERT_EQ(2u, events.size());
  const auto* holding{std::get_if<LIBRARY::Refresh>(&events[1])};
  ASSERT_NE(nullptr, holding);
  EXPECT_EQ((std::vector<std::string>{"set"}), NamesOf(holding->affected))
      << "a set shows its movies' progress";
}

TEST_F(TestLibraryChanges, AChangedItemTheBackendCantListRefreshesWhatItAffects)
{
  m_backend->listed.clear();
  m_changes.ItemsChanged(FAKE, {Movie("m1")});
  m_changes.Flush();

  const auto events{Announced()};
  ASSERT_EQ(1u, events.size());
  const auto* refresh{std::get_if<LIBRARY::Refresh>(&events[0])};
  ASSERT_NE(nullptr, refresh);
  EXPECT_EQ(FAKE, refresh->backend);
  EXPECT_EQ((std::vector<std::string>{"movie", "set"}), NamesOf(refresh->affected));
}

TEST_F(TestLibraryChanges, AReplacedItemIsListedAndAnnouncedAsTheItemItReplaces)
{
  MEDIA::SetReference(*m_backend->listed[0], Movie("m2"));
  m_changes.ItemsReplaced(FAKE, {{Movie("m1"), Movie("m2")}});
  m_changes.Flush();

  ASSERT_EQ(1u, m_backend->itemsAsked.size());
  EXPECT_EQ(Movie("m2"), m_backend->itemsAsked[0].first);
  const auto events{Announced()};
  ASSERT_EQ(2u, events.size()) << "the update, and the refresh of the types holding it";
  const auto* update{std::get_if<LIBRARY::Update>(&events[0])};
  ASSERT_NE(nullptr, update);
  ASSERT_NE(nullptr, update->item);
  EXPECT_EQ("media://backends/library.backend.fake/srv1/items/movie/m2", update->item->GetPath());
  EXPECT_EQ(Movie("m1"), update->replaces);
  EXPECT_EQ((std::vector<std::string>{"movie"}), NamesOf(update->affected));
  EXPECT_EQ(0, m_backend->learned);
}

TEST_F(TestLibraryChanges, AnItemReplacedByItselfIsAChangedItem)
{
  m_changes.ItemsReplaced(FAKE, {{Movie("m1"), Movie("m1")}});
  m_changes.Flush();

  const auto events{Announced()};
  ASSERT_EQ(2u, events.size());
  const auto* update{std::get_if<LIBRARY::Update>(&events[0])};
  ASSERT_NE(nullptr, update);
  EXPECT_FALSE(update->replaces);
}

TEST_F(TestLibraryChanges, AReplacingItemTheBackendCantListRefreshesWhatItAffects)
{
  m_changes.ItemsReplaced(FAKE, {{Movie("m1"), Movie("m9")}});
  m_changes.Flush();

  const auto events{Announced()};
  ASSERT_EQ(1u, events.size());
  const auto* refresh{std::get_if<LIBRARY::Refresh>(&events[0])};
  ASSERT_NE(nullptr, refresh);
  EXPECT_EQ((std::vector<std::string>{"movie", "set"}), NamesOf(refresh->affected));
}

TEST_F(TestLibraryChanges, AddedAndRemovedItemsMakeOneRefreshAndTheBackendLearnsAgain)
{
  const unsigned int changes{m_manager.GetChangeCount()};
  m_changes.ItemsAdded(FAKE, {Movie("m2"), {FAKE, MEDIA::TYPE::EPISODE, "e1"}});
  m_changes.ItemsRemoved(FAKE, {Movie("m3")});
  m_changes.Flush();

  const auto events{Announced()};
  ASSERT_EQ(1u, events.size()) << "no event per removed item";
  const auto* refresh{std::get_if<LIBRARY::Refresh>(&events[0])};
  ASSERT_NE(nullptr, refresh);
  EXPECT_EQ((std::vector<std::string>{"episode", "movie", "season", "set", "tvshow"}),
            NamesOf(refresh->affected));
  EXPECT_EQ(1, m_backend->learned);
  EXPECT_GT(m_manager.GetChangeCount(), changes);
}

TEST_F(TestLibraryChanges, AnAddedItemAffectsEveryTypeHoldingIt)
{
  m_changes.ItemsAdded(FAKE, {{FAKE, MEDIA::TYPE::SONG, "s1"}});
  m_changes.Flush();

  const auto events{Announced()};
  ASSERT_EQ(1u, events.size());
  const auto* refresh{std::get_if<LIBRARY::Refresh>(&events[0])};
  ASSERT_NE(nullptr, refresh);
  EXPECT_EQ((std::vector<std::string>{"album", "artist", "song"}), NamesOf(refresh->affected))
      << "an artist shows nothing of its songs, but may have gained or lost one";
}

TEST_F(TestLibraryChanges, AContentTypeOfItsOwnRefreshesTheWholeBackend)
{
  m_changes.ContentChanged(FAKE, "movies");
  m_changes.ContentChanged(FAKE, "x-homevideos");
  m_changes.Flush();

  const auto events{Announced()};
  ASSERT_EQ(1u, events.size());
  const auto* refresh{std::get_if<LIBRARY::Refresh>(&events[0])};
  ASSERT_NE(nullptr, refresh);
  EXPECT_TRUE(refresh->affected.empty()) << "everything of the backend";
}

TEST_F(TestLibraryChanges, AReportClearsTheCachedListingsOfTheGroupsOfItsItems)
{
  const CCachedListings cached;
  m_changes.ItemsChanged(FAKE, {Movie("m1")});
  m_changes.Flush();
  EXPECT_FALSE(cached.HasVideo());
  EXPECT_TRUE(cached.HasAudio());

  // Everything of the backend: the groups of its content types
  cached.Write();
  m_changes.ContentChanged(FAKE, "");
  m_changes.Flush();
  EXPECT_FALSE(cached.HasVideo());
  EXPECT_TRUE(cached.HasAudio());
}

TEST_F(TestLibraryChanges, ReportsOfABackendThatIsGoneAreDropped)
{
  m_changes.ItemsChanged("library.backend.gone/srv1", {Movie("m1")});
  m_changes.Flush();
  EXPECT_TRUE(m_announced.empty());
}

TEST_F(TestLibraryChanges, AWrittenItemIsBusyUntilItsBackendReportsIt)
{
  m_changes.BeginWrite(Movie("m1"), {MEDIA::Capability::USER_RATING});
  EXPECT_TRUE(m_changes.IsWriting(Movie("m1"), MEDIA::Capability::USER_RATING));
  EXPECT_FALSE(m_changes.IsWriting(Movie("m1"), MEDIA::Capability::PROGRESS));
  EXPECT_FALSE(m_changes.IsWriting(Movie("m2"), MEDIA::Capability::USER_RATING));
  EXPECT_FALSE(
      m_changes.IsWriting(Movie("m1"), MEDIA::Capability::USER_RATING, std::chrono::hours{1}));

  m_changes.ItemsChanged(FAKE, {Movie("m1")});
  m_changes.Flush();
  EXPECT_FALSE(m_changes.IsWriting(Movie("m1"), MEDIA::Capability::USER_RATING));
}

TEST_F(TestLibraryChanges, AReportNamingWhatChangedEndsOnlyTheWritesOfThat)
{
  m_changes.BeginWrite(Movie("m1"), {MEDIA::Capability::USER_RATING});
  m_changes.BeginWrite(Movie("m1"), {MEDIA::Capability::EDIT_DETAILS});

  m_changes.ItemsChanged(FAKE, {Movie("m1")}, {MEDIA::Capability::USER_RATING});
  m_changes.Flush();
  EXPECT_FALSE(m_changes.IsWriting(Movie("m1"), MEDIA::Capability::USER_RATING));
  EXPECT_TRUE(m_changes.IsWriting(Movie("m1"), MEDIA::Capability::EDIT_DETAILS));
}

TEST_F(TestLibraryChanges, AReplacementEndsTheWritesOfTheItemItReplaces)
{
  m_changes.BeginWrite(Movie("m1"), {MEDIA::Capability::REFRESH});
  MEDIA::SetReference(*m_backend->listed[0], Movie("m2"));
  m_changes.ItemsReplaced(FAKE, {{Movie("m1"), Movie("m2")}});
  m_changes.Flush();
  EXPECT_FALSE(m_changes.IsWriting(Movie("m1"), MEDIA::Capability::REFRESH));
}

TEST_F(TestLibraryChanges, AFailedWriteEndsAtOnce)
{
  m_changes.BeginWrite(Movie("m1"), {MEDIA::Capability::USER_RATING});
  m_changes.EndWrite(Movie("m1"), {MEDIA::Capability::USER_RATING});
  EXPECT_FALSE(m_changes.IsWriting(Movie("m1"), MEDIA::Capability::USER_RATING));
}

TEST(TestLibraryChangesTimeout, ItsThreadListsAWrittenItemItsBackendDoesntReportAgain)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CFakeLibraryBackend>(FAKE)};
  auto item{std::make_shared<CFileItem>("Movie One")};
  MEDIA::SetReference(*item, Movie("m1"));
  backend->listed = {item};
  manager.Register(backend);
  CEvent listedAgain;
  CLibraryChanges changes{manager, std::chrono::milliseconds{0},
                          [&listedAgain](const ANNOUNCEMENT::Announcement&) { listedAgain.Set(); },
                          std::chrono::milliseconds{0}};
  changes.Start();

  changes.BeginWrite(Movie("m1"), {MEDIA::Capability::REFRESH});
  EXPECT_TRUE(listedAgain.Wait(std::chrono::seconds{3}))
      << "an idle thread checks the written items once a write begins";
  EXPECT_FALSE(changes.IsWriting(Movie("m1"), MEDIA::Capability::REFRESH));
}

TEST(TestLibraryChangesTimeout, AWrittenItemItsBackendDoesntReportIsListedAgain)
{
  CLibraryManager manager;
  const auto backend{std::make_shared<CFakeLibraryBackend>(FAKE)};
  backend->stored = {MEDIA::Capability::PROGRESS};
  manager.Register(backend);
  std::vector<ANNOUNCEMENT::Announcement> announced;
  CLibraryChanges changes{manager, std::chrono::milliseconds{0},
                          [&announced](const ANNOUNCEMENT::Announcement& announcement)
                          { announced.push_back(announcement); }, std::chrono::milliseconds{0}};

  changes.BeginWrite(Movie("m1"), {MEDIA::Capability::PROGRESS});
  changes.Flush();
  EXPECT_FALSE(changes.IsWriting(Movie("m1"), MEDIA::Capability::PROGRESS));
  ASSERT_EQ(1u, backend->itemsAsked.size());
  EXPECT_EQ(Movie("m1"), backend->itemsAsked[0].first);
}

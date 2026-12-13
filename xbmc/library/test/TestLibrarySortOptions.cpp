/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "ServiceBroker.h"
#include "library/LibrarySortOptions.h"
#include "settings/AdvancedSettings.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>

#include <gtest/gtest.h>

using namespace KODI;
using namespace KODI::LIBRARIES;

namespace
{
const LibrarySortOption* Find(const LibraryListing& listing, SortBy sortBy)
{
  const auto it{std::ranges::find(listing.sortOptions, sortBy, &LibrarySortOption::sortBy)};
  return it != listing.sortOptions.end() ? &*it : nullptr;
}
} // namespace

class TestLibrarySortOptions : public testing::Test
{
protected:
  void SetUp() override
  {
    m_trackFormat = Settings()->GetString(CSettings::SETTING_MUSICFILES_TRACKFORMAT);
    m_libraryTrackFormat = Settings()->GetString(CSettings::SETTING_MUSICFILES_LIBRARYTRACKFORMAT);
    m_originalDate = Settings()->GetBool(CSettings::SETTING_MUSICLIBRARY_USEORIGINALDATE);
    m_albumFormat = AlbumFormat();
  }

  void TearDown() override
  {
    Settings()->SetString(CSettings::SETTING_MUSICFILES_TRACKFORMAT, m_trackFormat);
    Settings()->SetString(CSettings::SETTING_MUSICFILES_LIBRARYTRACKFORMAT, m_libraryTrackFormat);
    Settings()->SetBool(CSettings::SETTING_MUSICLIBRARY_USEORIGINALDATE, m_originalDate);
    AlbumFormat() = m_albumFormat;
  }

  static std::shared_ptr<CSettings> Settings()
  {
    return CServiceBroker::GetSettingsComponent()->GetSettings();
  }

  static std::string& AlbumFormat()
  {
    return CServiceBroker::GetSettingsComponent()
        ->GetAdvancedSettings()
        ->m_strMusicLibraryAlbumFormat;
  }

  static const ListingContext SONGS;

private:
  std::string m_trackFormat;
  std::string m_libraryTrackFormat;
  bool m_originalDate{false};
  std::string m_albumFormat;
};

const ListingContext TestLibrarySortOptions::SONGS{MEDIA::MediaSection::MUSIC, "song"};

TEST_F(TestLibrarySortOptions, KnowsNoOtherListings)
{
  EXPECT_FALSE(CLibrarySortOptions::Get({MEDIA::MediaSection::VIDEO, "song"}));
  EXPECT_FALSE(CLibrarySortOptions::Get({MEDIA::MediaSection::MUSIC, "unknown"}));
}

TEST_F(TestLibrarySortOptions, TakesTheKindForAParentWithoutListingOfItsOwn)
{
  const std::optional<LibraryListing> songs{CLibrarySortOptions::Get(SONGS)};
  ASSERT_TRUE(songs);

  ListingContext albumSongs{SONGS};
  albumSongs.parent = "album";
  const std::optional<LibraryListing> listing{CLibrarySortOptions::Get(albumSongs)};
  ASSERT_TRUE(listing);
  EXPECT_EQ(listing->sortOptions.size(), songs->sortOptions.size());
  EXPECT_EQ(listing->saveState, songs->saveState);

  albumSongs.origin = ListingOrigin::PLAYED_MOST;
  ListingContext songsPlayedMost{SONGS};
  songsPlayedMost.origin = ListingOrigin::PLAYED_MOST;
  EXPECT_NE(CLibrarySortOptions::Get(albumSongs)->sortOptions.size(),
            CLibrarySortOptions::Get(songsPlayedMost)->sortOptions.size());
}

TEST_F(TestLibrarySortOptions, LabelsWithTheFormatsOfTheSettings)
{
  Settings()->SetString(CSettings::SETTING_MUSICFILES_TRACKFORMAT, "track");
  Settings()->SetString(CSettings::SETTING_MUSICFILES_LIBRARYTRACKFORMAT, "library track");
  AlbumFormat() = "album";

  std::optional<LibraryListing> listing{CLibrarySortOptions::Get(SONGS)};
  ASSERT_TRUE(listing);
  EXPECT_EQ(Find(*listing, SortBy::TRACK_NUMBER)->masks.m_strLabelFile, "library track");

  ListingContext content{SONGS};
  content.origin = ListingOrigin::CONTENT;
  listing = CLibrarySortOptions::Get(content);
  ASSERT_TRUE(listing);
  EXPECT_EQ(Find(*listing, SortBy::TRACK_NUMBER)->masks.m_strLabelFile, "track");
  EXPECT_EQ(listing->playlistMasks.m_strLabelFile, "track");

  listing = CLibrarySortOptions::Get({MEDIA::MediaSection::MUSIC, "album"});
  ASSERT_TRUE(listing);
  EXPECT_EQ(Find(*listing, SortBy::ALBUM)->masks.m_strLabelFolder, "album");

  Settings()->SetString(CSettings::SETTING_MUSICFILES_LIBRARYTRACKFORMAT, "");
  AlbumFormat().clear();
  EXPECT_EQ(Find(*CLibrarySortOptions::Get(SONGS), SortBy::TRACK_NUMBER)->masks.m_strLabelFile,
            "track");
  EXPECT_EQ(Find(*CLibrarySortOptions::Get({MEDIA::MediaSection::MUSIC, "album"}), SortBy::ALBUM)
                ->masks.m_strLabelFolder,
            "%B");
}

TEST_F(TestLibrarySortOptions, OffersTheOriginalDateOnlyWhenNotTheYear)
{
  Settings()->SetBool(CSettings::SETTING_MUSICLIBRARY_USEORIGINALDATE, false);
  EXPECT_TRUE(Find(*CLibrarySortOptions::Get(SONGS), SortBy::ORIG_DATE));

  Settings()->SetBool(CSettings::SETTING_MUSICLIBRARY_USEORIGINALDATE, true);
  EXPECT_FALSE(Find(*CLibrarySortOptions::Get(SONGS), SortBy::ORIG_DATE));
}

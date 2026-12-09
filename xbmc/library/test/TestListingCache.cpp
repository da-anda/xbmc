/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItemList.h"
#include "filesystem/Directory.h"
#include "filesystem/File.h"
#include "filesystem/SpecialProtocol.h"
#include "library/ListingCache.h"

#include <chrono>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include <gtest/gtest.h>

using namespace KODI::LIBRARIES;

namespace
{
constexpr const char* CACHE{"special://temp/archive_cache/"};

void Write(const std::string& name)
{
  XFILE::CFile file;
  ASSERT_TRUE(file.OpenForWrite(CACHE + name, true));
  file.Write("x", 1);
  file.Close();
}

bool Exists(const std::string& name)
{
  return XFILE::CFile::Exists(CACHE + name);
}

class TestListingCache : public ::testing::Test
{
protected:
  void SetUp() override { ASSERT_TRUE(XFILE::CDirectory::Create(CACHE)); }
  void TearDown() override { XFILE::CDirectory::RemoveRecursive(CACHE); }
};
} // unnamed namespace

TEST(TestListingCachePrefix, NamesLibraryListingsByGroup)
{
  EXPECT_EQ("lib-video-", LISTING_CACHE::PrefixOf("library://video/movies/titles.xml/"));
  EXPECT_EQ("lib-audio-", LISTING_CACHE::PrefixOf("library://music/albums.xml/"));
  EXPECT_EQ("lib-video-", LISTING_CACHE::PrefixOf("media://movies/titles/"));
  EXPECT_EQ("lib-audio-", LISTING_CACHE::PrefixOf("media://music/albums/"));
  EXPECT_EQ("lib-video-",
            LISTING_CACHE::PrefixOf("media://backends/provider/1/content/tvshows/titles/"));
  // An item's children are in the group of its type
  EXPECT_EQ("lib-video-", LISTING_CACHE::PrefixOf("media://backends/provider/1/items/tvshow/5/"));
  EXPECT_EQ("lib-audio-", LISTING_CACHE::PrefixOf("media://backends/provider/1/items/album/7/"));
}

TEST(TestListingCachePrefix, NamesListingsOfNoSingleGroupMixed)
{
  EXPECT_EQ("lib-mixed-", LISTING_CACHE::PrefixOf("media://"));
  EXPECT_EQ("lib-mixed-", LISTING_CACHE::PrefixOf("media://backends/"));
  EXPECT_EQ("lib-mixed-", LISTING_CACHE::PrefixOf("media://backends/provider/1/"));
}

TEST(TestListingCachePrefix, LeavesOtherPathsAlone)
{
  EXPECT_EQ("", LISTING_CACHE::PrefixOf("videodb://movies/titles/"));
  EXPECT_EQ("", LISTING_CACHE::PrefixOf("musicdb://albums/"));
  EXPECT_EQ("", LISTING_CACHE::PrefixOf("/home/user/videos/"));
}

TEST(TestListingCacheGroups, GroupsOfContentTypes)
{
  EXPECT_EQ((std::set{MediaGroup::VIDEO}), LISTING_CACHE::GroupsOf({"movies", "tvshows"}));
  EXPECT_EQ((std::set{MediaGroup::VIDEO, MediaGroup::AUDIO}),
            LISTING_CACHE::GroupsOf({"movies", "music"}));
  EXPECT_TRUE(LISTING_CACHE::GroupsOf({}).empty());
  // A content type of no known group may be in any
  EXPECT_EQ((std::set{MediaGroup::VIDEO, MediaGroup::AUDIO}),
            LISTING_CACHE::GroupsOf({"movies", "x-homevideos"}));
}

TEST_F(TestListingCache, ClearsTheGroupsMixedAndSmartPlaylists)
{
  for (const char* name : {"lib-video-1.fi", "lib-audio-2.fi", "lib-mixed-3.fi", "sp-4.fi",
                           "vdb-5.fi", "mdb-6.fi", "10025-7.fi"})
    Write(name);

  LISTING_CACHE::Clear({MediaGroup::VIDEO});

  EXPECT_FALSE(Exists("lib-video-1.fi"));
  EXPECT_FALSE(Exists("lib-mixed-3.fi"));
  EXPECT_FALSE(Exists("sp-4.fi"));
  EXPECT_TRUE(Exists("lib-audio-2.fi"));
  EXPECT_TRUE(Exists("vdb-5.fi"));
  EXPECT_TRUE(Exists("mdb-6.fi"));
  EXPECT_TRUE(Exists("10025-7.fi"));
}

TEST_F(TestListingCache, LibraryListingsExpire)
{
  Write("lib-video-1.fi");
  Write("vdb-2.fi");
  EXPECT_FALSE(LISTING_CACHE::IsExpired(std::string{CACHE} + "lib-video-1.fi"));

  const auto old{std::filesystem::file_time_type::clock::now() - LISTING_CACHE::LIFETIME -
                 std::chrono::seconds{1}};
  for (const char* name : {"lib-video-1.fi", "vdb-2.fi"})
    std::filesystem::last_write_time(CSpecialProtocol::TranslatePath(std::string{CACHE} + name),
                                     old);

  EXPECT_TRUE(LISTING_CACHE::IsExpired(std::string{CACHE} + "lib-video-1.fi"));
  // Database listings are cleared when the database changes, and don't expire
  EXPECT_FALSE(LISTING_CACHE::IsExpired(std::string{CACHE} + "vdb-2.fi"));
}

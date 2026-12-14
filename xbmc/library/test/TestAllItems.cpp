/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItemList.h"
#include "library/AllItems.h"
#include "media/LibraryItemReference.h"
#include "utils/ContentNames.h"

#include <optional>
#include <string>

#include <gtest/gtest.h>

using namespace KODI;
using namespace KODI::LIBRARIES;

namespace
{
std::optional<AllItem> AllItemOfChildren(const MEDIA::ItemReference& node,
                                         const std::string& content)
{
  CFileItemList children{"media://backends/p/i/items/x/y/"};
  MEDIA::SetReference(children, node);
  children.SetContent(content);
  return AllItemOf(children);
}
} // namespace

TEST(TestAllItems, AShowsSeasonsListAllItsEpisodes)
{
  const std::optional<AllItem> all{
      AllItemOfChildren({"p/i", MEDIA::TYPE::TV_SHOW, "s1"}, MEDIA::CONTENT::SEASONS)};
  ASSERT_TRUE(all);
  EXPECT_EQ("media://backends/p/i/items/tvshow/s1/within/episode/", all->path);
  EXPECT_EQ(MEDIA::TYPE::EPISODE, all->within);
  EXPECT_EQ(20366, all->label);
  EXPECT_EQ(MEDIA::MediaSection::VIDEO, all->section);
}

TEST(TestAllItems, AnArtistsAlbumsListAllItsSongs)
{
  const std::optional<AllItem> all{
      AllItemOfChildren({"p/i", MEDIA::TYPE::ARTIST, "a1"}, MEDIA::CONTENT::ALBUMS)};
  ASSERT_TRUE(all);
  EXPECT_EQ("media://backends/p/i/items/artist/a1/within/song/", all->path);
  EXPECT_EQ(15102, all->label);
  EXPECT_EQ(MEDIA::MediaSection::MUSIC, all->section);
}

TEST(TestAllItems, OtherListingsHaveNone)
{
  EXPECT_FALSE(AllItemOfChildren({"p/i", MEDIA::TYPE::SEASON, "se1"}, MEDIA::CONTENT::EPISODES));
  EXPECT_FALSE(AllItemOfChildren({"p/i", MEDIA::TYPE::TV_SHOW, "s1"}, MEDIA::CONTENT::EPISODES));
  EXPECT_FALSE(AllItemOf(CFileItemList{"media://backends/p/i/content/tvshows/titles/"}));
}

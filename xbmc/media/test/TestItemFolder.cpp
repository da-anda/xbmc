/*
 *  Copyright (C) 2027 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "media/ItemFolder.h"
#include "media/LibraryItemReference.h"
#include "media/MediaType.h"
#include "utils/ItemProperties.h"

#include <gtest/gtest.h>

using namespace KODI;

TEST(TestItemFolder, AnItemBelongsToTheListingItWasIn)
{
  CFileItem episode{"media://backends/p/i/items/episode/e1", false};
  MEDIA::SetReference(episode, {"p/i", MEDIA::TYPE::EPISODE, "e1"});
  MEDIA::SetHolders(episode, {{"p/i", MEDIA::TYPE::SEASON, "se1"}});
  episode.SetProperty(ITEM::PROPERTY::PARENT_PATH, "media://tvshows/category/genre/Drama/");
  EXPECT_EQ("media://tvshows/category/genre/Drama/", MEDIA::FolderOf(episode));
}

TEST(TestItemFolder, ALibraryItemByItsIdentityPathBelongsToItsDirectHolder)
{
  CFileItem episode{"media://backends/p/i/items/episode/e1", false};
  MEDIA::SetReference(episode, {"p/i", MEDIA::TYPE::EPISODE, "e1"});
  MEDIA::SetHolders(episode,
                    {{"p/i", MEDIA::TYPE::TV_SHOW, "s1"}, {"p/i", MEDIA::TYPE::SEASON, "se1"}});
  EXPECT_EQ("media://backends/p/i/items/season/se1/", MEDIA::FolderOf(episode));
}

TEST(TestItemFolder, WithoutAHolderItBelongsToTheNodeOfItsTypeButNoSection)
{
  CFileItem movie{"media://backends/p/i/items/movie/m1", false};
  MEDIA::SetReference(movie, {"p/i", MEDIA::TYPE::MOVIE, "m1"});
  EXPECT_EQ("media://backends/p/i/content/movies/movie/", MEDIA::FolderOf(movie));

  CFileItem episode{"media://backends/p/i/items/episode/e1", false};
  MEDIA::SetReference(episode, {"p/i", MEDIA::TYPE::EPISODE, "e1"});
  EXPECT_EQ("", MEDIA::FolderOf(episode)) << "its section would be the whole TV library";
}

TEST(TestItemFolder, AnyOtherItemBelongsToTheFolderOfItsPath)
{
  EXPECT_EQ("videodb://tvshows/titles/2/1/",
            MEDIA::FolderOf(CFileItem{"videodb://tvshows/titles/2/1/7", false}));
  EXPECT_EQ("/media/show/", MEDIA::FolderOf(CFileItem{"/media/show/s01e01.mkv", false}));
}

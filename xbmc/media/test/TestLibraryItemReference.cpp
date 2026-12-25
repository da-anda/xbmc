/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "media/LibraryItemReference.h"
#include "music/tags/MusicInfoTag.h"
#include "video/VideoInfoTag.h"

#include <gtest/gtest.h>

using namespace KODI::MEDIA;

TEST(TestLibraryItemReference, ADatabaseIdAloneNamesNoItem)
{
  // The database backend names its items where they are listed or looked up
  CFileItem item{"videodb://movies/titles/7", false};
  item.GetVideoInfoTag()->SetMediaType(TYPE::MOVIE);
  item.GetVideoInfoTag()->m_iDbId = 7;
  EXPECT_FALSE(ReferenceOf(item));
}

TEST(TestLibraryItemReference, BackendItem)
{
  CFileItem item{"plugin://library.backend.test/movie/x1", false};
  item.GetVideoInfoTag()->SetMediaType(TYPE::MOVIE);
  const ItemReference set{"library.backend.test/abc", TYPE::MOVIE, "x1"};
  SetReference(item, set);

  const std::optional<ItemReference> reference{ReferenceOf(item)};
  EXPECT_EQ(set, reference);
  EXPECT_FALSE(reference->IsLocal());

  // Stays with copies, as the item is passed on to players and dialogs
  const CFileItem copy{item};
  EXPECT_EQ(set, ReferenceOf(copy));
}

TEST(TestLibraryItemReference, ABackendsOwnTypeIsPartOfTheReference)
{
  const ItemReference video{"library.backend.test/srv1", MediaType::Of("x-homevideo"), "1"};
  const ItemReference photo{"library.backend.test/srv1", MediaType::Of("x-photo"), "1"};
  EXPECT_NE(video, photo);
  EXPECT_EQ("x-homevideo", NameOf(video.type));

  CFileItem item{"", false};
  SetReference(item, video);
  EXPECT_EQ(video, ReferenceOf(item));
}

TEST(TestLibraryItemReference, ExternalIdsStayWithCopies)
{
  CFileItem item{"media://backends/library.backend.test/srv1/items/movie/m1", false};
  EXPECT_TRUE(ExternalIdsOf(item).empty());

  const ExternalIds ids{{"imdb", "tt0117731"}, {"tmdb", "199"}};
  SetExternalIds(item, ids);
  EXPECT_EQ(ids, ExternalIdsOf(item));
  EXPECT_EQ(ids, ExternalIdsOf(CFileItem{item}));

  SetExternalIds(item, {});
  EXPECT_TRUE(ExternalIdsOf(item).empty());
}

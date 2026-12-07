/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "FileItemList.h"
#include "URL.h"
#include "library/DatabaseBackend.h"
#include "media/LibraryQuery.h"
#include "test/TestLibrary.h"

#include <algorithm>

#include <gtest/gtest.h>

using namespace KODI;
using namespace KODI::LIBRARIES;
using enum MEDIA::TYPE;

namespace
{
ListRequest Request(Kind kind, MEDIA::TYPE of)
{
  ListRequest request;
  request.kind = std::move(kind);
  request.of = of;
  return request;
}
} // namespace

TEST(TestDatabaseBackend, PathOfItems)
{
  EXPECT_EQ("videodb://movies/titles/", CDatabaseBackend::PathOf(Request(Kind{MOVIE}, MOVIE)));
  EXPECT_EQ("musicdb://albums/", CDatabaseBackend::PathOf(Request(Kind{ALBUM}, ALBUM)));
}

TEST(TestDatabaseBackend, PathOfGroups)
{
  EXPECT_EQ("videodb://movies/genres/", CDatabaseBackend::PathOf(Request(Kind{GENRE}, MOVIE)));
  EXPECT_EQ("videodb://movies/directors/",
            CDatabaseBackend::PathOf(Request(Kind{Facet::PERSON, "director"}, MOVIE)));
  EXPECT_EQ("videodb://movies/years/", CDatabaseBackend::PathOf(Request(Kind{Facet::YEAR}, MOVIE)));
  // No role the database groups by
  EXPECT_FALSE(CDatabaseBackend::PathOf(Request(Kind{Facet::PERSON, "composer"}, MOVIE)));
}

TEST(TestDatabaseBackend, NoPathBelowAParent)
{
  ListRequest request{Request(Kind{SEASON}, SEASON)};
  request.parent = Node{{std::string{MEDIA::LOCAL_VIDEO_LIBRARY}, TV_SHOW, "5"}, Kind{TV_SHOW}};
  EXPECT_FALSE(CDatabaseBackend::PathOf(request));
}

TEST(TestDatabaseBackend, PathOfAQuery)
{
  MEDIA::CLibraryQuery query;
  ASSERT_TRUE(query.LoadFromJson(
      R"({"type":"movies","rules":{"and":[{"field":"title","operator":"is","value":"A"}]}})"));
  ListRequest request{Request(Kind{MOVIE}, MOVIE)};
  request.query = &query;

  const std::optional<std::string> path{CDatabaseBackend::PathOf(request)};
  ASSERT_TRUE(path);
  const CURL url{*path};
  EXPECT_EQ("videodb://movies/titles/", url.GetWithoutOptions());
  EXPECT_TRUE(url.HasOption("xsp"));
}

TEST(TestDatabaseBackend, ListsTheLibrary)
{
  CTestLibrary library{"TestDatabaseBackend"};
  ASSERT_GT(library.AddMovie("Movie one"), 0);
  ASSERT_GT(library.AddMovie("Movie two"), 0);

  CDatabaseBackend backend{CDatabaseBackend::Database::VIDEO};
  CFileItemList items;
  ASSERT_TRUE(backend.List(Request(Kind{MOVIE}, MOVIE), items));
  std::vector<std::string> labels;
  for (const auto& item : items)
    labels.push_back(item->GetLabel());
  std::ranges::sort(labels);
  EXPECT_EQ((std::vector<std::string>{"Movie one", "Movie two"}), labels);
}

TEST(TestDatabaseBackend, ListsTheItemsAddedLast)
{
  CTestLibrary library{"TestDatabaseBackendAddedLast"};
  ASSERT_GT(library.AddMovie("Movie one"), 0);
  ASSERT_GT(library.AddMovie("Movie two"), 0);

  CDatabaseBackend backend{CDatabaseBackend::Database::VIDEO};
  CFileItemList items;
  ListRequest request{Request(Kind{MOVIE}, MOVIE)};
  request.sorting = {SortBy::DATE_ADDED, SortOrder::DESCENDING};
  request.sorting.limitEnd = 1;
  ASSERT_TRUE(backend.List(request, items));
  EXPECT_EQ(1, items.Size());
}

TEST(TestDatabaseBackend, EachDatabaseServesItsOwnContent)
{
  CDatabaseBackend video{CDatabaseBackend::Database::VIDEO};
  CDatabaseBackend music{CDatabaseBackend::Database::MUSIC};
  EXPECT_EQ("database/video", video.GetId());
  EXPECT_EQ("database/music", music.GetId());
  EXPECT_EQ((std::vector<std::string>{"movies", "tvshows", "musicvideos"}), video.GetContentTypes());
  EXPECT_EQ((std::vector<std::string>{"music"}), music.GetContentTypes());

  CFileItemList items;
  EXPECT_FALSE(video.List(Request(Kind{ALBUM}, ALBUM), items));
  EXPECT_FALSE(music.List(Request(Kind{MOVIE}, MOVIE), items));
  EXPECT_FALSE(video.CountArtistsInRole("composer"));
  EXPECT_FALSE(music.HasContent(Content::MOVIES));
}

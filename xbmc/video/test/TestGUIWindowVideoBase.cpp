/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "guilib/WindowIDs.h"
#include "media/LibraryItemReference.h"
#include "media/MediaType.h"
#include "video/VideoInfoTag.h"
#include "video/windows/GUIWindowVideoBase.h"

#include <memory>

#include <gtest/gtest.h>

namespace
{
// The video library windows' own view states need a GUI, so this takes the general one
class CTestGUIWindowVideoBase : public CGUIWindowVideoBase
{
public:
  CTestGUIWindowVideoBase() : CGUIWindowVideoBase(WINDOW_INVALID, "") {}

  using CGUIWindowVideoBase::CanContainFilter;
  using CGUIWindowVideoBase::IsListedAs;
};

std::shared_ptr<CFileItem> Set(const std::string& path)
{
  auto item{std::make_shared<CFileItem>(path, true)};
  item->GetVideoInfoTag()->SetMediaType(KODI::MEDIA::TYPE::VIDEO_COLLECTION);
  KODI::MEDIA::SetReference(*item, {std::string{KODI::MEDIA::LOCAL_VIDEO_LIBRARY},
                                    KODI::MEDIA::TYPE::VIDEO_COLLECTION, "3"});
  return item;
}
} // namespace

TEST(TestGUIWindowVideoBase, AVideoLibraryPathCanCarryAFilter)
{
  CTestGUIWindowVideoBase window;
  EXPECT_TRUE(window.CanContainFilter("videodb://movies/titles/"));
  EXPECT_TRUE(window.CanContainFilter("videodb://tvshows/genres/1/"));
  EXPECT_FALSE(window.CanContainFilter("musicdb://albums/"));
  EXPECT_FALSE(window.CanContainFilter("smb://server/films/"));
}

TEST(TestGUIWindowVideoBase, AChangedLibraryItemIsFoundByItsReferenceWhereverItIsListed)
{
  // A set grouped in a movie listing carries the listing's options in its path
  const auto listed{Set("videodb://movies/sets/3/?setid=3&xsp=%7b%7d")};
  EXPECT_TRUE(
      CTestGUIWindowVideoBase::IsListedAs(*listed, *Set("videodb://movies/sets/3/?setid=3")));

  auto other{Set("videodb://movies/sets/3/?setid=3&xsp=%7b%7d")};
  KODI::MEDIA::SetReference(*other, {std::string{KODI::MEDIA::LOCAL_VIDEO_LIBRARY},
                                     KODI::MEDIA::TYPE::VIDEO_COLLECTION, "4"});
  EXPECT_FALSE(CTestGUIWindowVideoBase::IsListedAs(*listed, *other)) << "another set on that path";
}

TEST(TestGUIWindowVideoBase, AChangedItemOfNoLibraryIsFoundByItsPath)
{
  const CFileItem file{"/movies/a.mkv", false};
  EXPECT_TRUE(CTestGUIWindowVideoBase::IsListedAs(file, CFileItem{"/movies/a.mkv", false}));
  EXPECT_FALSE(CTestGUIWindowVideoBase::IsListedAs(file, CFileItem{"/movies/b.mkv", false}));
}

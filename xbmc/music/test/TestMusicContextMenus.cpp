/*
 *  Copyright (C) 2027 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "media/LibraryItemReference.h"
#include "media/MediaType.h"
#include "music/ContextMenus.h"

#include <gtest/gtest.h>

using namespace KODI;

namespace
{
CFileItem LibraryItem(const std::string& backend, MEDIA::TYPE type, const std::string& id)
{
  CFileItem item{"media://backends/" + backend + "/items/" + MEDIA::NameOf(type) + "/" + id,
                 type == MEDIA::TYPE::ALBUM};
  MEDIA::SetReference(item, {backend, type, id});
  return item;
}
} // namespace

TEST(TestMusicContextMenus, ALibrarySongOrAlbumGoesToItsArtists)
{
  const CONTEXTMENU::CMusicGoToArtist goToArtist;
  EXPECT_TRUE(goToArtist.IsVisible(LibraryItem("library.backend.fake/1", MEDIA::TYPE::SONG, "s1")));
  EXPECT_TRUE(
      goToArtist.IsVisible(LibraryItem("library.backend.fake/1", MEDIA::TYPE::ALBUM, "a1")));
  EXPECT_TRUE(goToArtist.IsVisible(LibraryItem("database/music", MEDIA::TYPE::SONG, "7")));
  EXPECT_FALSE(
      goToArtist.IsVisible(LibraryItem("library.backend.fake/1", MEDIA::TYPE::MOVIE, "m1")));
  EXPECT_FALSE(goToArtist.IsVisible(CFileItem{"/music/song.flac", false}))
      << "an item of no library";
}

TEST(TestMusicContextMenus, AnAlbumOrASongWithAnAlbumGoesToTheAlbum)
{
  const CONTEXTMENU::CMusicGoToAlbum goToAlbum;
  EXPECT_TRUE(goToAlbum.IsVisible(LibraryItem("library.backend.fake/1", MEDIA::TYPE::ALBUM, "a1")));

  CFileItem song{LibraryItem("library.backend.fake/1", MEDIA::TYPE::SONG, "s1")};
  EXPECT_FALSE(goToAlbum.IsVisible(song)) << "a song that names no album";
  MEDIA::SetHolders(song, {{"library.backend.fake/1", MEDIA::TYPE::ALBUM, "a1"}});
  EXPECT_TRUE(goToAlbum.IsVisible(song));
  EXPECT_FALSE(goToAlbum.IsVisible(CFileItem{"/music/song.flac", false}));
}

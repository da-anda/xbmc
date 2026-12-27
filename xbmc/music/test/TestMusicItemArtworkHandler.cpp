/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "FileItemList.h"
#include "media/MediaType.h"
#include "music/MusicDatabase.h"
#include "music/MusicItemArtworkHandler.h"
#include "music/tags/MusicInfoTag.h"
#include "test/TestLibrary.h"
#include "utils/ArtTypes.h"

#include <string>

#include <gtest/gtest.h>

using namespace KODI;

TEST(TestMusicItemArtworkHandler, AnAlbumsScrapedImagesAreChoicesWithTheImageAsPath)
{
  CTestLibrary library{"TestMusicItemArtworkHandler"};
  library.AddSong("Song", "Album", "Artist");
  CMusicDatabase& db{library.Music()};
  ASSERT_TRUE(db.ExecuteQuery("UPDATE album SET strImage = "
                              "'<thumb aspect=\"thumb\">http://example.com/cover.jpg</thumb>'"));
  const int idAlbum{std::stoi(db.GetSingleValue("SELECT idAlbum FROM album"))};

  CFileItem album("musicdb://albums/1/", true);
  album.GetMusicInfoTag()->SetDatabaseId(idAlbum, MEDIA::TYPE::ALBUM);
  CFileItemList choices;
  MUSIC::CMusicItemArtworkHandler(album, ART::TYPE::THUMB).GetChoices(choices);

  ASSERT_EQ(1, choices.Size());
  EXPECT_EQ("http://example.com/cover.jpg", choices[0]->GetPath());
  EXPECT_EQ("http://example.com/cover.jpg", choices[0]->GetArt(ART::TYPE::THUMB));
}

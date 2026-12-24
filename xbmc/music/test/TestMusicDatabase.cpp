/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "FileItemList.h"
#include "filesystem/File.h"
#include "filesystem/SpecialProtocol.h"
#include "music/MusicDatabase.h"
#include "music/Song.h"
#include "music/tags/MusicInfoTag.h"
#include "settings/AdvancedSettings.h"
#include "test/TestAnnouncements.h"
#include "test/TestLibrary.h"
#include "utils/XBMCTinyXML2.h"
#include "utils/XMLUtils.h"

#include <gtest/gtest.h>

namespace
{
constexpr const char* DB_NAME = "TestMusicDatabase";

class TestMusicDatabase : public testing::Test
{
protected:
  void SetUp() override
  {
    m_settings.type = "sqlite3";
    m_settings.host = CSpecialProtocol::TranslatePath("special://temp/");
    ASSERT_EQ(CDatabase::ConnectionState::STATE_CONNECTED, m_db.Connect(DB_NAME, m_settings, true));
  }

  void TearDown() override
  {
    m_db.Close();
    XFILE::CFile::Delete(m_settings.host + DB_NAME + ".db");
  }

  // Tracks 1 and 2 of the cue sheet album.flac and the song song.flac, all in /music/.
  void AddCueSheetAndSong()
  {
    ASSERT_TRUE(m_db.ExecuteQuery("INSERT INTO path (idPath, strPath) VALUES (1, '/music/')"));
    ASSERT_TRUE(m_db.ExecuteQuery("INSERT INTO album (idAlbum, strAlbum) VALUES (1, 'Album')"));
    ASSERT_TRUE(m_db.ExecuteQuery("INSERT INTO artist (idArtist, strArtist) VALUES (2, 'Artist')"));
    ASSERT_TRUE(m_db.ExecuteQuery(
        "INSERT INTO song (idSong, idAlbum, idPath, strTitle, strFileName, iStartOffset, "
        "iTimesPlayed) VALUES "
        "(1, 1, 1, 'Track 1', 'album.flac', 0, 0), (2, 1, 1, 'Track 2', 'album.flac', 60000, 0), "
        "(3, 1, 1, 'Song', 'song.flac', 0, 0)"));
    ASSERT_TRUE(m_db.ExecuteQuery(
        "INSERT INTO song_artist (idArtist, idSong, idRole, iOrder, strArtist) VALUES "
        "(2, 1, 1, 0, 'Artist'), (2, 2, 1, 0, 'Artist'), (2, 3, 1, 0, 'Artist')"));
  }

  void ExpectNoScratchTables()
  {
    EXPECT_EQ("0", m_db.GetSingleValue("SELECT COUNT(*) FROM sqlite_master WHERE type = 'table' "
                                       "AND name IN ('tempDisco', 'tempAlbum')"));
  }

  DatabaseSettings m_settings;
  CMusicDatabase m_db;
};
} // namespace

TEST_F(TestMusicDatabase, DiscographyCleansUpAfterSuccess)
{
  ASSERT_TRUE(m_db.ExecuteQuery("INSERT INTO discography VALUES (2, 'Album', '2026', 'release')"));
  CFileItemList items;
  EXPECT_TRUE(m_db.GetArtistDiscography(2, items));
  EXPECT_EQ(1, items.Size());
  ExpectNoScratchTables();
}

TEST_F(TestMusicDatabase, DiscographyCleansUpAfterEmptyResult)
{
  CFileItemList items;
  EXPECT_TRUE(m_db.GetArtistDiscography(2, items));
  EXPECT_EQ(0, items.Size());
  ExpectNoScratchTables();
}

TEST_F(TestMusicDatabase, DiscographyCleansUpAfterQueryError)
{
  ASSERT_TRUE(m_db.ExecuteQuery("DROP TABLE discography"));
  CFileItemList items;
  EXPECT_FALSE(m_db.GetArtistDiscography(2, items));
  ExpectNoScratchTables();
}

TEST_F(TestMusicDatabase, DiscographyRecoversLeftoverTables)
{
  ASSERT_TRUE(m_db.ExecuteQuery("CREATE TABLE tempDisco (strAlbum TEXT)"));
  ASSERT_TRUE(m_db.ExecuteQuery("CREATE TABLE tempAlbum (strAlbum TEXT)"));
  CFileItemList items;
  EXPECT_TRUE(m_db.GetArtistDiscography(2, items));
  EXPECT_EQ(0, items.Size());
  ExpectNoScratchTables();
}

TEST_F(TestMusicDatabase, CommitTransactionSucceedsWithoutAGUI)
{
  // The test process has no GUI, so there are no library info booleans to refresh
  m_db.BeginTransaction();
  ASSERT_TRUE(m_db.ExecuteQuery("INSERT INTO discography VALUES (2, 'Album', '2026', 'release')"));
  EXPECT_TRUE(m_db.CommitTransaction());
  EXPECT_EQ("1", m_db.GetSingleValue("SELECT COUNT(*) FROM discography"));
}

TEST(TestMusicDatabaseAnnouncements, ChangedUserRatingsAndArtAreAnnounced)
{
  CTestLibrary library{"TestMusicDatabaseAnnouncements"};
  const int idSong{library.AddSong("Song", "Album", "Artist")};
  ASSERT_GT(idSong, 0);
  CMusicDatabase& db{library.Music()};
  const auto announcements{std::make_shared<CQueuedAnnouncements>()};
  const CScopedAnnouncementManager registered{announcements};

  ASSERT_TRUE(db.SetSongUserrating(idSong, 7));
  EXPECT_EQ(1, announcements->CountAudioUpdated(KODI::MEDIA::TYPE::SONG, idSong));
  ASSERT_NE(nullptr, announcements->LastUpdate());
  ASSERT_TRUE(announcements->LastUpdate()->properties);
  EXPECT_EQ(7, (*announcements->LastUpdate()->properties)["userrating"].asInteger());
  db.SetItemUpdated(idSong, KODI::MEDIA::TYPE::SONG);
  EXPECT_EQ(2, announcements->CountAudioUpdated(KODI::MEDIA::TYPE::SONG, idSong));
}

TEST(TestMusicDatabaseAnnouncements, APlayedSongIsAnnounced)
{
  CTestLibrary library{"TestMusicDatabasePlayCount"};
  const int idSong{library.AddSong("Song", "Album", "Artist")};
  ASSERT_GT(idSong, 0);
  const auto announcements{std::make_shared<CQueuedAnnouncements>()};
  const CScopedAnnouncementManager registered{announcements};

  CFileItem song{"/music/song.mp3", false};
  song.GetMusicInfoTag()->SetDatabaseId(idSong, KODI::MEDIA::TYPE::SONG);
  library.Music().IncrementPlayCount(song);
  EXPECT_EQ(1, announcements->CountAudioUpdated(KODI::MEDIA::TYPE::SONG, idSong));
  ASSERT_TRUE(announcements->LastUpdate()->properties);
  EXPECT_TRUE(announcements->LastUpdate()->properties->isMember("lastplayed"));
}

TEST_F(TestMusicDatabase, ExportSongHistory)
{
  ASSERT_TRUE(m_db.ExecuteQuery("INSERT INTO album (idAlbum, strAlbum, strMusicBrainzAlbumID, "
                                "strArtistDisp) VALUES (1, 'Album & Co', 'album-mbid', 'Artist')"));
  ASSERT_TRUE(m_db.ExecuteQuery(
      "INSERT INTO song (idSong, idAlbum, idPath, strArtistDisp, strTitle, iTrack, strFileName, "
      "strMusicBrainzTrackID, iTimesPlayed, lastplayed, rating, votes, userrating) VALUES "
      "(1, 1, 1, 'Artist', 'Played', 3, 'played.mp3', 'track-mbid', 2, '2020-01-02 03:04:05', 7.5, "
      "10, 8), "
      "(2, 1, 1, 'Artist', 'Not played', 4, 'unplayed.mp3', '', 0, NULL, 0, 0, 0)"));

  CXBMCTinyXML2 doc;
  tinyxml2::XMLElement* root = doc.NewElement("musicdb");
  doc.InsertEndChild(root);
  ASSERT_TRUE(m_db.ExportSongHistory(root));
  EXPECT_EQ(
      "<musicdb><song><idsong>1</idsong><artistdesc>Artist</artistdesc>"
      "<title>Played</title><track>3</track><filename>played.mp3</filename>"
      "<musicbrainztrackid>track-mbid</musicbrainztrackid><idalbum>1</idalbum>"
      "<albumtitle>Album &amp; Co</albumtitle>"
      "<musicbrainzalbumid>album-mbid</musicbrainzalbumid>"
      "<albumartistdesc>Artist</albumartistdesc><timesplayed>2</timesplayed>"
      "<lastplayed>2020-01-02 03:04:05</lastplayed><rating max=\"10\">7.5</rating>"
      "<votes>10</votes><userrating max=\"10\">8</userrating></song></musicdb>",
      XMLUtils::NodeStringSerialization(doc.RootElement(), XMLUtils::SerializationFormat::COMPACT));
}

TEST_F(TestMusicDatabase, GetSongByFileNameTellsCueSheetTracksApartByTheirStartOffset)
{
  ASSERT_NO_FATAL_FAILURE(AddCueSheetAndSong());

  const auto songFor = [this](const std::string& file, int64_t startOffset)
  {
    CSong song;
    return m_db.GetSongByFileName(file, song, startOffset) ? song.idSong : -1;
  };

  EXPECT_EQ(songFor("/music/album.flac", 60000), 2);
  EXPECT_EQ(songFor("/music/album.flac", 30000), -1);
  EXPECT_EQ(songFor("/music/song.flac", 30000), 3);
  EXPECT_EQ(songFor("/music/song.flac", STARTOFFSET_RESUME), 3);
}

TEST_F(TestMusicDatabase, IncrementPlayCountOfACueSheetTrack)
{
  ASSERT_NO_FATAL_FAILURE(AddCueSheetAndSong());

  CFileItem item{"/music/album.flac", false};
  item.GetMusicInfoTag()->SetDatabaseId(2, KODI::MEDIA::TYPE::SONG);
  m_db.IncrementPlayCount(item);

  EXPECT_EQ("0", m_db.GetSingleValue("SELECT iTimesPlayed FROM song WHERE idSong = 1"));
  EXPECT_EQ("1", m_db.GetSingleValue("SELECT iTimesPlayed FROM song WHERE idSong = 2"));
}

TEST_F(TestMusicDatabase, IncrementPlayCountOfACueSheetTrackWithoutASongTag)
{
  ASSERT_NO_FATAL_FAILURE(AddCueSheetAndSong());

  CFileItem item{"/music/album.flac", false};
  item.SetStartOffset(60000);
  m_db.IncrementPlayCount(item);

  EXPECT_EQ("0", m_db.GetSingleValue("SELECT iTimesPlayed FROM song WHERE idSong = 1"));
  EXPECT_EQ("1", m_db.GetSingleValue("SELECT iTimesPlayed FROM song WHERE idSong = 2"));
}

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "library/LibraryNode.h"
#include "library/LibraryRecord.h"
#include "library/LibraryRelated.h"
#include "library/LibraryTotals.h"
#include "music/tags/MusicInfoTag.h"
#include "video/VideoInfoTag.h"

#include <gtest/gtest.h>

using namespace KODI;
using namespace KODI::LIBRARIES;

namespace
{
constexpr char BACKEND[]{"library.backend.fake/srv1"};

CLibraryRecord RecordOf(MEDIA::TYPE type, const std::string& id, const std::string& title)
{
  CLibraryRecord record{{BACKEND, type, id}};
  record.common.title = title;
  return record;
}

RecordDate DateOf(std::string_view date)
{
  return RecordDate::FromString(date).value();
}

Link PersonLink(const std::string& name, const std::string& role)
{
  Link link;
  link.kind = LinkKind::PERSON;
  link.to = {BACKEND, MEDIA::TYPE::PERSON, name};
  link.title = name;
  link.subtype = role;
  return link;
}

Link HolderLink(MEDIA::TYPE type, const std::string& title, int position = -1, int group = -1)
{
  Link link;
  link.kind = LinkKind::CHILD;
  link.to = {BACKEND, type, title};
  link.title = title;
  link.position = position;
  link.group = group;
  return link;
}
} // namespace

TEST(TestLibraryRecord, ADateMayBePartial)
{
  EXPECT_EQ(DateOf("1999").precision, RecordDate::Precision::YEAR);
  EXPECT_EQ(DateOf("1999").value.GetYear(), 1999);
  EXPECT_EQ(DateOf("1999-05").precision, RecordDate::Precision::MONTH);
  EXPECT_EQ(DateOf("1999-05").value.GetMonth(), 5);
  EXPECT_EQ(DateOf("1999-05-17").precision, RecordDate::Precision::DAY);
  EXPECT_EQ(DateOf("1999-05-17 20:15:00").value.GetHour(), 20);
  EXPECT_EQ(DateOf("1999-05-17T20:15:00Z").precision, RecordDate::Precision::TIME);
  EXPECT_FALSE(RecordDate::FromString(""));
  EXPECT_FALSE(RecordDate::FromString("May 1999"));
  EXPECT_FALSE(RecordDate::FromString("1999-13"));
}

TEST(TestLibraryRecord, AMovieFillsItsVideoTag)
{
  CLibraryRecord record{RecordOf(MEDIA::TYPE::MOVIE, "m1", "First Contact")};
  record.common.sortTitle = "Star Trek 08";
  record.common.description = "The Borg";
  record.common.began = DateOf("1996-11-22");
  record.common.added = DateOf("2020-01-02 03:04:05");
  record.common.duration = 6660;
  record.common.ratings["imdb"] = {7.6f, 1000, true};
  record.common.userRating = 8;
  record.common.art["poster"] = "poster.jpg";
  record.externalIds = {{"imdb", "tt0117731"}, {"tmdb", "199"}};
  record.tags = {"borg"};
  record.links.push_back(PersonLink("Jonathan Frakes", "director"));
  record.links.push_back(PersonLink("Brannon Braga", "writer"));
  Link actor{PersonLink("Patrick Stewart", "actor")};
  actor.label = "Picard";
  actor.position = 0;
  record.links.push_back(actor);
  record.links.push_back(HolderLink(MEDIA::TYPE::VIDEO_COLLECTION, "Star Trek"));
  record.progress = Progress{2, DateOf("2024-05-01 20:00:00").value, 600.0, 6660.0};
  record.TypeMetadataAs<MovieMetadata>()->tagline = "Resistance is futile";

  const auto item{ToFileItem(record)};
  EXPECT_EQ(item->GetLabel(), "First Contact");
  EXPECT_EQ(MEDIA::ReferenceOf(*item), record.reference);
  EXPECT_EQ(MEDIA::ExternalIdsOf(*item), record.externalIds);
  EXPECT_EQ(item->GetArt("poster"), "poster.jpg");
  ASSERT_TRUE(item->HasVideoInfoTag());
  const CVideoInfoTag& tag{*item->GetVideoInfoTag()};
  EXPECT_EQ(tag.m_type, "movie");
  EXPECT_EQ(tag.m_strTitle, "First Contact");
  EXPECT_EQ(tag.m_strSortTitle, "Star Trek 08");
  EXPECT_EQ(tag.m_strPlot, "The Borg");
  EXPECT_EQ(tag.GetPremiered().GetAsDBDate(), "1996-11-22");
  EXPECT_EQ(tag.GetYear(), 1996);
  EXPECT_EQ(tag.m_dateAdded.GetAsDBDateTime(), "2020-01-02 03:04:05");
  EXPECT_EQ(tag.GetDuration(), 6660);
  EXPECT_FLOAT_EQ(tag.GetRating("imdb").rating, 7.6f);
  EXPECT_EQ(tag.m_iUserRating, 8);
  EXPECT_EQ(tag.GetUniqueID("tmdb"), "199");
  EXPECT_EQ(tag.m_tags, std::vector<std::string>{"borg"});
  EXPECT_EQ(tag.m_director, std::vector<std::string>{"Jonathan Frakes"});
  EXPECT_EQ(tag.m_writingCredits, std::vector<std::string>{"Brannon Braga"});
  ASSERT_EQ(tag.m_cast.size(), 1U);
  EXPECT_EQ(tag.m_cast[0].strName, "Patrick Stewart");
  EXPECT_EQ(tag.m_cast[0].strRole, "Picard");
  EXPECT_EQ(tag.m_set.GetTitle(), "Star Trek");
  EXPECT_EQ(tag.GetPlayCount(), 2);
  EXPECT_EQ(tag.m_lastPlayed.GetAsDBDateTime(), "2024-05-01 20:00:00");
  EXPECT_DOUBLE_EQ(tag.GetResumePoint().timeInSeconds, 600.0);
  EXPECT_EQ(tag.m_strTagLine, "Resistance is futile");
}

TEST(TestLibraryRecord, APartialDateSetsOnlyTheYear)
{
  CLibraryRecord record{RecordOf(MEDIA::TYPE::MOVIE, "m1", "First Contact")};
  record.common.began = DateOf("1996");

  const auto item{ToFileItem(record)};
  EXPECT_EQ(item->GetVideoInfoTag()->GetYear(), 1996);
  EXPECT_FALSE(item->GetVideoInfoTag()->HasPremiered());
}

TEST(TestLibraryRecord, AnEpisodeTakesItsNumbersAndShowFromItsHolders)
{
  CLibraryRecord record{RecordOf(MEDIA::TYPE::EPISODE, "e1", "The Best of Both Worlds")};
  record.common.began = DateOf("1990-06-18");
  record.links.push_back(HolderLink(MEDIA::TYPE::SEASON, "Season 3", 26, 3));
  record.links.push_back(HolderLink(MEDIA::TYPE::TV_SHOW, "Star Trek: TNG"));

  const std::shared_ptr<CFileItem> item{ToFileItem(record)};
  const CVideoInfoTag& tag{*item->GetVideoInfoTag()};
  EXPECT_EQ(tag.m_iSeason, 3);
  EXPECT_EQ(tag.m_iEpisode, 26);
  EXPECT_EQ(tag.m_strShowTitle, "Star Trek: TNG");
  EXPECT_EQ(tag.m_firstAired.GetAsDBDate(), "1990-06-18");
  EXPECT_FALSE(tag.HasPremiered());
  // The item knows them, so Kodi can ask for what the item lacks, such as the show's art
  const CFileItem copy{*item};
  EXPECT_EQ((std::vector<MEDIA::ItemReference>{{BACKEND, MEDIA::TYPE::SEASON, "Season 3"},
                                               {BACKEND, MEDIA::TYPE::TV_SHOW, "Star Trek: TNG"}}),
            MEDIA::HoldersOf(copy));
}

TEST(TestLibraryRecord, AnItemShowsItsDefaultContentRating)
{
  CLibraryRecord record{RecordOf(MEDIA::TYPE::EPISODE, "e1", "The Best of Both Worlds")};
  record.common.contentRatings.push_back({"TV-PG", "", "US", false});
  record.common.contentRatings.push_back({"FSK 12", "fsk", "", true});

  const auto item{ToFileItem(record)};
  EXPECT_EQ(item->GetVideoInfoTag()->m_strMPAARating, "FSK 12");
  const std::vector<ContentRating> ratings{ContentRatingsOf(*item)};
  ASSERT_EQ(ratings.size(), 2u);
  EXPECT_EQ(ratings[0].value, "TV-PG");
  EXPECT_EQ(ratings[0].region, "US");
  EXPECT_TRUE(ratings[0].system.empty());
  EXPECT_EQ(ratings[1].system, "fsk");
  EXPECT_TRUE(ratings[1].isDefault);

  // Music has no field for it, only the property
  CLibraryRecord song{RecordOf(MEDIA::TYPE::SONG, "t1", "Breathe")};
  song.common.contentRatings.push_back({"Explicit", "advisory", "", false});
  EXPECT_EQ(ContentRatingsOf(*ToFileItem(song)).at(0).value, "Explicit");
}

TEST(TestLibraryRecord, AShowHasATagline)
{
  CLibraryRecord record{RecordOf(MEDIA::TYPE::TV_SHOW, "s1", "Star Trek: TNG")};
  record.TypeMetadataAs<TvShowMetadata>()->tagline = "Boldly go";
  record.TypeMetadataAs<TvShowMetadata>()->status = "Ended";

  const CVideoInfoTag& tag{*ToFileItem(record)->GetVideoInfoTag()};
  EXPECT_EQ(tag.m_strTagLine, "Boldly go");
  EXPECT_EQ(tag.m_strStatus, "Ended");
}

TEST(TestLibraryRecord, AShowTellsItsCountsAsProperties)
{
  CLibraryRecord record{RecordOf(MEDIA::TYPE::TV_SHOW, "s1", "Star Trek: TNG")};
  record.hasLinks[LinkHint::CHILD] = {7, std::nullopt};
  record.hasLinks[LinkHint::ITEM] = {178, 100};
  record.hasLinks[LinkHint::EXTRA] = {};

  const auto item{ToFileItem(record)};
  EXPECT_EQ(item->GetProperty("TotalSeasons").asInteger(), 7);
  EXPECT_EQ(item->GetProperty("TotalEpisodes").asInteger(), 178);
  EXPECT_EQ(item->GetProperty("WatchedEpisodes").asInteger(), 100);
  EXPECT_EQ(item->GetProperty("UnWatchedEpisodes").asInteger(), 78);
  EXPECT_TRUE(HasExtras(*item));
  EXPECT_FALSE(HasRelated(*item));
}

TEST(TestLibraryRecord, AnyOtherCollectionTellsItsCountsAsProperties)
{
  CLibraryRecord record{RecordOf(MEDIA::TYPE::VIDEO_COLLECTION, "b1", "Star Trek Collection")};
  record.hasLinks[LinkHint::ITEM] = {13, 4};

  const auto item{ToFileItem(record)};
  EXPECT_EQ(item->GetProperty("total").asInteger(), 13);
  EXPECT_EQ(item->GetProperty("watched").asInteger(), 4);
  EXPECT_EQ(item->GetProperty("unwatched").asInteger(), 9);
  EXPECT_FALSE(item->HasProperty("TotalEpisodes"));
}

TEST(TestLibraryRecord, ARelatedLinkGivesTheRelatedType)
{
  CLibraryRecord record{RecordOf(MEDIA::TYPE::EXTRA, "x1", "Trailer")};
  Link related;
  related.kind = LinkKind::RELATED;
  related.to = {BACKEND, MEDIA::TYPE::MOVIE, "m1"};
  related.subtype = "trailer";
  related.position = 2;
  record.links.push_back(related);

  const auto item{ToFileItem(record)};
  EXPECT_EQ(RelatedTypeOf(*item), "trailer");
}

TEST(TestLibraryRecord, ASongFillsItsMusicTag)
{
  CLibraryRecord record{RecordOf(MEDIA::TYPE::SONG, "t1", "Breathe")};
  record.common.began = DateOf("1973-03-01");
  record.common.duration = 163;
  record.links.push_back(HolderLink(MEDIA::TYPE::ALBUM, "The Dark Side of the Moon", 2, 1));
  record.links.push_back(PersonLink("Pink Floyd", "artist"));
  record.links.push_back(PersonLink("Pink Floyd", "albumartist"));
  record.links.push_back(PersonLink("Roger Waters", "composer"));
  record.externalIds = {{"musicbrainz", "mbid"}};
  record.progress = Progress{3, std::nullopt, 0.0, 0.0};
  record.TypeMetadataAs<SongMetadata>()->bpm = 120;

  const auto item{ToFileItem(record)};
  ASSERT_TRUE(item->HasMusicInfoTag());
  EXPECT_FALSE(item->HasVideoInfoTag());
  const MUSIC_INFO::CMusicInfoTag& tag{*item->GetMusicInfoTag()};
  EXPECT_EQ(tag.GetTitle(), "Breathe");
  EXPECT_EQ(tag.GetAlbum(), "The Dark Side of the Moon");
  EXPECT_EQ(tag.GetTrackNumber(), 2);
  EXPECT_EQ(tag.GetDiscNumber(), 1);
  EXPECT_EQ(tag.GetArtist(), std::vector<std::string>{"Pink Floyd"});
  EXPECT_EQ(tag.GetAlbumArtist(), std::vector<std::string>{"Pink Floyd"});
  EXPECT_EQ(tag.GetArtistStringForRole("composer"), "Roger Waters");
  EXPECT_EQ(tag.GetYear(), 1973);
  EXPECT_EQ(tag.GetDuration(), 163);
  EXPECT_EQ(tag.GetMusicBrainzTrackID(), "mbid");
  EXPECT_EQ(tag.GetPlayCount(), 3);
  EXPECT_EQ(tag.GetBPM(), 120);
}

TEST(TestLibraryRecord, APersonTellsWhatTheMusicDialogsRead)
{
  CLibraryRecord band{RecordOf(MEDIA::TYPE::PERSON, "p1", "The Beatles")};
  band.common.sortTitle = "Beatles, The";
  band.common.began = DateOf("1960");
  band.common.ended = DateOf("1970-04-10");
  band.TypeMetadataAs<PersonMetadata>()->kind = "group";
  band.categories.push_back({std::string{CATEGORY::STYLE}, "Merseybeat", "", {}, {}});

  const auto item{ToFileItem(band)};
  EXPECT_EQ(item->GetProperty("artist_style").asString(), "Merseybeat");
  EXPECT_EQ(item->GetProperty("artist_sortname").asString(), "Beatles, The");
  EXPECT_EQ(item->GetProperty("artist_formed").asString(), "1960");
  EXPECT_EQ(item->GetProperty("artist_disbanded").asString(), "1970-04-10");
  EXPECT_EQ(item->GetProperty("artist_type").asString(), "group");
  EXPECT_FALSE(item->HasProperty("artist_born"));

  CLibraryRecord person{RecordOf(MEDIA::TYPE::PERSON, "p2", "John Lennon")};
  person.common.began = DateOf("1940-10-09");
  EXPECT_EQ(ToFileItem(person)->GetProperty("artist_born").asString(), "1940-10-09");
}

TEST(TestLibraryRecord, AnAlbumTellsWhatTheMusicDialogsRead)
{
  CLibraryRecord record{RecordOf(MEDIA::TYPE::ALBUM, "a1", "The Dark Side of the Moon")};
  record.common.description = "A concept album";
  record.common.ratings["default"] = {9.0f, 120, true};
  for (const auto& [type, value] :
       {std::pair{CATEGORY::MOOD, "Brooding"}, std::pair{CATEGORY::STYLE, "Prog-Rock"},
        std::pair{CATEGORY::THEME, "Madness"}, std::pair{CATEGORY::THEME, "Time"},
        std::pair{CATEGORY::RECORD_LABEL, "Harvest"}})
    record.categories.push_back({std::string{type}, value, "", {}, {}});

  const auto item{ToFileItem(record)};
  EXPECT_EQ(item->GetProperty("album_description").asString(), "A concept album");
  EXPECT_EQ(item->GetProperty("album_mood").asString(), "Brooding");
  EXPECT_EQ(item->GetProperty("album_style").asString(), "Prog-Rock");
  EXPECT_EQ(item->GetProperty("album_theme_array").size(), 2u);
  EXPECT_EQ(item->GetProperty("album_label").asString(), "Harvest");
  EXPECT_EQ(item->GetProperty("album_rating").asString(), "9.0");
  EXPECT_EQ(item->GetProperty("album_votes").asInteger(), 120);
  EXPECT_FALSE(item->HasProperty("album_genre"));
}

TEST(TestLibraryRecord, AValueIsOnlyLabelled)
{
  CLibraryRecord record{RecordOf(MEDIA::TYPE::NONE, "1999", "1999")};
  record.total = 4;

  const auto item{ToFileItem(record)};
  EXPECT_EQ(item->GetLabel(), "1999");
  EXPECT_FALSE(item->HasVideoInfoTag());
  EXPECT_FALSE(item->HasMusicInfoTag());
  EXPECT_EQ(TotalOf(*item), 4);
}

TEST(TestLibraryRecord, OnlyItsTypeHasTypeMetadata)
{
  CLibraryRecord season{RecordOf(MEDIA::TYPE::SEASON, "s1", "Season 1")};
  EXPECT_EQ(season.TypeMetadataAs<MovieMetadata>(), nullptr);
  CLibraryRecord artist{RecordOf(MEDIA::TYPE::ARTIST, "a1", "Pink Floyd")};
  EXPECT_NE(artist.TypeMetadataAs<PersonMetadata>(), nullptr);
}

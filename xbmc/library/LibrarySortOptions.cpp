/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "LibrarySortOptions.h"

#include "ServiceBroker.h"
#include "media/MediaType.h"
#include "settings/AdvancedSettings.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "view/ViewStateNames.h"

#include <algorithm>
#include <memory>

using namespace KODI;
using namespace KODI::LIBRARIES;

namespace
{
using MEDIA::MediaSection;
using MEDIA::TYPE;
namespace STATE = VIEW::STATE;

//! The sort attributes a sort method takes from the settings
enum class Attributes
{
  NONE,
  //! Ignoring articles
  ARTICLES,
  //! Ignoring articles, and the sort names of artists
  MUSIC,
};

// Masks that stand for the formats the settings define
constexpr const char* TRACK_FORMAT{"$TRACK"};
constexpr const char* LIBRARY_TRACK_FORMAT{"$LIBRARYTRACK"};
constexpr const char* ALBUM_FORMAT{"$ALBUM"};

struct Masks
{
  const char* file{""};
  const char* file2{""};
  const char* folder{""};
  const char* folder2{""};
};

struct Option
{
  SortBy sortBy;
  int label;
  Masks masks;
  Attributes attributes{Attributes::NONE};
  //! Only offered while the library doesn't use original release dates for the year
  bool unlessOriginalDate{false};
};

using Options = std::vector<Option>;

struct Entry
{
  MediaSection section;
  std::string_view kind;
  std::string_view parent;
  ListingOrigin origin;
  const Options& options;
  const char* viewState;
  const char* sortState;
  const char* saveState;
  std::optional<SortBy> sortBy{};
  std::optional<SortOrder> sortOrder{};
  Masks playlistMasks{};
};

constexpr Attributes ARTICLES{Attributes::ARTICLES};
constexpr Attributes MUSIC{Attributes::MUSIC};
constexpr const char* NO_STATE{""};

// clang-format off

const Options VIDEO_PEOPLE{
    {SortBy::LABEL, 551, {"%T", "%R", "%L", ""}},
    {SortBy::RELEVANCE, 38026, {"%T", "%c", "%L", "%c"}},
};
const Options VIDEO_YEARS{
    {SortBy::LABEL, 562, {"%T", "%R", "%L", ""}},
};
const Options VIDEO_GROUPS{
    {SortBy::LABEL, 551, {"%T", "%R", "%L", ""}},
};
const Options VIDEO_SETS{
    {SortBy::LABEL, 551, {"%T", "%R", "%T", "%R"}, ARTICLES},
    {SortBy::SORT_TITLE, 556, {"%T", "%R", "%T", "%R"}, ARTICLES},
    {SortBy::YEAR, 562, {"%T", "%Y", "%T", "%Y"}},
    {SortBy::RATING, 563, {"%T", "%R", "%T", "%R"}},
    {SortBy::DATE_ADDED, 570, {"%T", "%a", "%T", "%a"}},
    {SortBy::PLAYCOUNT, 567, {"%T", "%V", "%T", "%V"}},
};
const Options VIDEO_TAGS{
    {SortBy::LABEL, 551, {"%T", "", "%T", ""}, ARTICLES},
};
const Options SEASONS{
    {SortBy::SEASON, 20373, {"%L", "", "%L", ""}},
};
const Options TVSHOWS{
    {SortBy::SORT_TITLE, 556, {"%T", "%M", "%T", "%M"}, ARTICLES},
    {SortBy::ORIGINAL_TITLE, 20376, {"%T", "%M", "%T", "%M"}, ARTICLES},
    {SortBy::NUMBER_OF_EPISODES, 20360, {"%L", "%M", "%L", "%M"}, ARTICLES},
    {SortBy::LAST_PLAYED, 568, {"%T", "%p", "%T", "%p"}, ARTICLES},
    {SortBy::DATE_ADDED, 570, {"%T", "%a", "%T", "%a"}, ARTICLES},
    {SortBy::YEAR, 562, {"%L", "%Y", "%L", "%Y"}, ARTICLES},
    {SortBy::RATING, 563, {"%T", "%R", "%T", "%R"}, ARTICLES},
    {SortBy::USER_RATING, 38018, {"%T", "%r", "%T", "%r"}, ARTICLES},
};
const Options CONTENT_TVSHOWS{
    {SortBy::SORT_TITLE, 556, {"%T", "%M", "%T", "%M"}, ARTICLES},
    {SortBy::NUMBER_OF_EPISODES, 20360, {"%L", "%M", "%L", "%M"}, ARTICLES},
    {SortBy::LAST_PLAYED, 568, {"%T", "%p", "%T", "%p"}, ARTICLES},
    {SortBy::DATE_ADDED, 570, {"%T", "%a", "%T", "%a"}, ARTICLES},
    {SortBy::YEAR, 562, {"%T", "%Y", "%T", "%Y"}, ARTICLES},
    {SortBy::USER_RATING, 38018, {"%T", "%r", "%T", "%r"}, ARTICLES},
};
const Options SEASON_EPISODES{
    {SortBy::EPISODE_NUMBER, 20359, {"%E. %T", "%R"}},
    {SortBy::RATING, 563, {"%E. %T", "%R"}},
    {SortBy::USER_RATING, 38018, {"%E. %T", "%r"}},
    {SortBy::MPAA, 20074, {"%E. %T", "%O"}},
    {SortBy::PRODUCTION_CODE, 20368, {"%E. %T", "%P", "%E. %T", "%P"}},
    {SortBy::DATE, 552, {"%E. %T", "%J", "%E. %T", "%J"}},
    {SortBy::PLAYCOUNT, 567, {"%E. %T", "%V"}},
    {SortBy::LABEL, 551, {"%T", "%R"}, ARTICLES},
};
const Options TVSHOW_EPISODES{
    {SortBy::EPISODE_NUMBER, 20359, {"%H. %T", "%R"}},
    {SortBy::RATING, 563, {"%H. %T", "%R"}},
    {SortBy::USER_RATING, 38018, {"%H. %T", "%r"}},
    {SortBy::MPAA, 20074, {"%H. %T", "%O"}},
    {SortBy::PRODUCTION_CODE, 20368, {"%H. %T", "%P", "%H. %T", "%P"}},
    {SortBy::DATE, 552, {"%H. %T", "%J", "%H. %T", "%J"}},
    {SortBy::PLAYCOUNT, 567, {"%H. %T", "%V"}},
    {SortBy::LABEL, 551, {"%T", "%R"}, ARTICLES},
};
const Options CONTENT_EPISODES{
    {SortBy::EPISODE_NUMBER, 20359, {"%Z - %H. %T", "%R"}},
    {SortBy::RATING, 563, {"%Z - %H. %T", "%R"}},
    {SortBy::USER_RATING, 38018, {"%Z - %H. %T", "%r"}},
    {SortBy::MPAA, 20074, {"%Z - %H. %T", "%O"}},
    {SortBy::PRODUCTION_CODE, 20368, {"%Z - %H. %T", "%P"}},
    {SortBy::DATE, 552, {"%Z - %H. %T", "%J"}},
    {SortBy::PLAYCOUNT, 567, {"%H. %T", "%V"}},
    {SortBy::LABEL, 551, {"%Z - %H. %T", "%R"}, ARTICLES},
};
const Options EPISODES_ADDED_LAST{
    {SortBy::NONE, 552, {"%Z - %H. %T", "%R"}},
};
const Options MOVIES{
    {SortBy::SORT_TITLE, 556, {"%T", "%R", "%T", "%R"}, ARTICLES},
    {SortBy::ORIGINAL_TITLE, 20376, {"%T", "%R", "%T", "%R"}, ARTICLES},
    {SortBy::YEAR, 562, {"%T", "%Y", "%T", "%Y"}},
    {SortBy::RATING, 563, {"%T", "%R", "%T", "%R"}},
    {SortBy::USER_RATING, 38018, {"%T", "%r", "%T", "%r"}},
    {SortBy::MPAA, 20074, {"%T", "%O"}},
    {SortBy::TIME, 180, {"%T", "%D"}},
    {SortBy::DATE_ADDED, 570, {"%T", "%a", "%T", "%a"}},
    {SortBy::LAST_PLAYED, 568, {"%T", "%p", "%T", "%p"}},
    {SortBy::PLAYCOUNT, 567, {"%T", "%V", "%T", "%V"}},
};
// The variants of a video, as the local library offers for the versions of a movie
const Options VIDEO_VARIANTS{
    {SortBy::LABEL, 551, {"%L", "", "%L", ""}},
    {SortBy::TIME, 180, {"%L", "%D", "%L", ""}},
    {SortBy::VIDEO_RESOLUTION, 21443, {"%L", "", "%L", ""}},
    {SortBy::VIDEO_CODEC, 21445, {"%L", "", "%L", ""}},
    {SortBy::AUDIO_CODEC, 21446, {"%L", "", "%L", ""}},
    {SortBy::DATE_ADDED, 570, {"%L", "%a", "%L", ""}},
    {SortBy::LAST_PLAYED, 568, {"%L", "%p", "%L", ""}},
    {SortBy::PLAYCOUNT, 567, {"%L", "%V", "%L", ""}},
};
// The extras of an item, in the order their backend gives; the second label is their related type
const Options EXTRAS{
    {SortBy::NONE, 571, {"%L", "", "%L", ""}},
    {SortBy::LABEL, 551, {"%L", "", "%L", ""}},
};
// The related items of an item, of any type; the second label is their related type
const Options RELATED{
    {SortBy::LABEL, 551, {"%L", "", "%L", ""}, ARTICLES},
    {SortBy::YEAR, 562, {"%L", "", "%L", ""}},
};
const Options SET_MOVIES{
    {SortBy::YEAR, 562, {"%T", "%Y"}},
    {SortBy::SORT_TITLE, 556, {"%T", "%R"}, ARTICLES},
    {SortBy::ORIGINAL_TITLE, 20376, {"%T", "%R"}, ARTICLES},
    {SortBy::RATING, 563, {"%T", "%R", "%T", "%R"}},
    {SortBy::USER_RATING, 38018, {"%T", "%r", "%T", "%r"}},
    {SortBy::MPAA, 20074, {"%T", "%O"}},
    {SortBy::TIME, 180, {"%T", "%D"}},
    {SortBy::DATE_ADDED, 570, {"%T", "%a", "%T", "%a"}},
    {SortBy::LAST_PLAYED, 568, {"%T", "%p", "%T", "%p"}},
    {SortBy::PLAYCOUNT, 567, {"%T", "%V", "%T", "%V"}},
};
const Options CONTENT_MOVIES{
    {SortBy::SORT_TITLE, 556, {"%T", "%R", "%T", "%R"}, ARTICLES},
    {SortBy::ORIGINAL_TITLE, 20376, {"%T", "%R", "%T", "%R"}, ARTICLES},
    {SortBy::YEAR, 562, {"%T", "%Y", "%T", "%Y"}},
    {SortBy::RATING, 563, {"%T", "%R", "%T", "%R"}},
    {SortBy::USER_RATING, 38018, {"%T", "%r", "%T", "%r"}},
    {SortBy::MPAA, 20074, {"%T", "%O"}},
    {SortBy::TIME, 180, {"%T", "%D"}},
    {SortBy::DATE_ADDED, 570, {"%T", "%a", "%T", "%a"}},
    {SortBy::PLAYCOUNT, 567, {"%T", "%V", "%T", "%V"}},
};
const Options MOVIES_ADDED_LAST{
    {SortBy::NONE, 552, {"%T", "%R"}},
};
const Options MUSICVIDEOS{
    {SortBy::LABEL, 551, {"%T - %A", "%Y"}, ARTICLES},
    {SortBy::ALBUM, 558, {"%B - %T - %A", "%Y"}, ARTICLES},
    {SortBy::ARTIST, 557, {"%A - %T", "%Y"}, ARTICLES},
    {SortBy::ARTIST_THEN_YEAR, 578, {"%A - %T", "%Y"}, ARTICLES},
    {SortBy::YEAR, 562, {"%T - %A", "%Y"}},
    {SortBy::TIME, 180, {"%T - %A", "%D"}},
    {SortBy::DATE_ADDED, 570, {"%T - %A", "%a"}},
    {SortBy::PLAYCOUNT, 567, {"%T - %A", "%V"}},
    {SortBy::MPAA, 20074, {"%T - %A", "%O"}},
    {SortBy::USER_RATING, 38018, {"%T - %A", "%r"}},
    {SortBy::TRACK_NUMBER, 554, {TRACK_FORMAT, "%N"}},
};
const Options MUSICVIDEOS_ADDED_LAST{
    {SortBy::NONE, 552, {"%A - %T", "%Y"}},
};
const Options MUSIC_MUSICVIDEOS{
    {SortBy::LABEL, 551, {"%T", "%Y"}, MUSIC},
    {SortBy::YEAR, 562, {"%T", "%Y"}},
    {SortBy::ARTIST, 557, {"%A - %T", "%Y"}, MUSIC},
    {SortBy::ARTIST_THEN_YEAR, 578, {"%A - %T", "%Y"}, MUSIC},
    {SortBy::ALBUM, 558, {"%B - %T", "%Y"}, MUSIC},
    {SortBy::TRACK_NUMBER, 554, {TRACK_FORMAT, "%D"}},
};
const Options MUSIC_GENRES{
    {SortBy::GENRE, 515, {"%F", "", "%G", ""}},
};
const Options MUSIC_ROLES{
    {SortBy::NONE, 576, {"%F", "", "%G", ""}},
};
const Options MUSIC_VARIANT_LABELS{
    {SortBy::LABEL, 551, {"%F", "", "%L", ""}},
};
const Options MUSIC_YEARS{
    {SortBy::LABEL, 562, {"%F", "", "%Y", ""}},
};
const Options ARTISTS{
    {SortBy::ARTIST, 557, {"%F", "", "%A", ""}, MUSIC},
    {SortBy::DATE_ADDED, 570, {"%F", "", "%A", "%a"}, MUSIC},
};
const Options ALBUMS{
    {SortBy::ALBUM, 558, {"%F", "", ALBUM_FORMAT, "%A"}, MUSIC},
    {SortBy::ARTIST, 557, {"%F", "", ALBUM_FORMAT, "%A"}, MUSIC},
    {SortBy::ARTIST_THEN_YEAR, 578, {"%F", "", ALBUM_FORMAT, "%A / %Y"}, MUSIC},
    {SortBy::TOTAL_DISCS, 38077, {"%F", "", ALBUM_FORMAT, "%b"}, MUSIC},
    {SortBy::YEAR, 562, {"%F", "", ALBUM_FORMAT, "%Y"}},
    {SortBy::ORIG_DATE, 38079, {"%F", "", ALBUM_FORMAT, "%e"}, MUSIC, true},
    {SortBy::DATE_ADDED, 570, {"%F", "", ALBUM_FORMAT, "%a"}, MUSIC},
    {SortBy::PLAYCOUNT, 567, {"%F", "", ALBUM_FORMAT, "%V"}},
    {SortBy::LAST_PLAYED, 568, {"%F", "", ALBUM_FORMAT, "%p"}},
    {SortBy::RATING, 563, {"%F", "", ALBUM_FORMAT, "%R"}},
    {SortBy::USER_RATING, 38018, {"%F", "", ALBUM_FORMAT, "%r"}},
};
const Options ALBUMS_ADDED_LAST{
    {SortBy::NONE, 552, {"%F", "", ALBUM_FORMAT, "%a"}},
};
const Options ALBUMS_PLAYED_LAST{
    {SortBy::LAST_PLAYED, 568, {"%F", "", ALBUM_FORMAT, "%p"}},
};
const Options ALBUMS_PLAYED_MOST{
    {SortBy::NONE, 551, {"%F", "", ALBUM_FORMAT, "%V"}},
};
const Options SONGS{
    {SortBy::TRACK_NUMBER, 554, {LIBRARY_TRACK_FORMAT, "%D"}},
    {SortBy::TITLE, 556, {"%T - %A", "%D"}, MUSIC},
    {SortBy::ALBUM, 558, {"%B - %T - %A", "%D"}, MUSIC},
    {SortBy::ARTIST, 557, {"%A - %T", "%D"}, MUSIC},
    {SortBy::ARTIST_THEN_YEAR, 578, {"%A - %T", "%Y"}, MUSIC},
    {SortBy::LABEL, 551, {LIBRARY_TRACK_FORMAT, "%D"}, MUSIC},
    {SortBy::TIME, 180, {"%T - %A", "%D"}},
    {SortBy::RATING, 563, {"%T - %A", "%R"}},
    {SortBy::USER_RATING, 38018, {"%T - %A", "%r"}},
    {SortBy::YEAR, 562, {"%T - %A", "%Y"}},
    {SortBy::ORIG_DATE, 38079, {"%T - %A", "%e"}, Attributes::NONE, true},
    {SortBy::DATE_ADDED, 570, {"%T - %A", "%a"}},
    {SortBy::PLAYCOUNT, 567, {"%T - %A", "%V"}},
    {SortBy::LAST_PLAYED, 568, {LIBRARY_TRACK_FORMAT, "%p"}},
    {SortBy::BPM, 38080, {LIBRARY_TRACK_FORMAT, "%f"}},
};
const Options SINGLES{
    {SortBy::ARTIST, 557, {"%A - %T", "%D"}, MUSIC},
    {SortBy::ARTIST_THEN_YEAR, 578, {"%A - %T", "%Y"}, MUSIC},
    {SortBy::TITLE, 556, {"%T - %A", "%D"}, MUSIC},
    {SortBy::LABEL, 551, {LIBRARY_TRACK_FORMAT, "%D"}, MUSIC},
    {SortBy::TIME, 180, {"%T - %A", "%D"}},
    {SortBy::RATING, 563, {"%T - %A", "%R"}},
    {SortBy::USER_RATING, 38018, {"%T - %A", "%r"}},
    {SortBy::YEAR, 562, {"%T - %A", "%Y"}},
    {SortBy::ORIG_DATE, 38079, {"%T - %A", "%e"}, Attributes::NONE, true},
    {SortBy::DATE_ADDED, 570, {"%T - %A", "%a"}},
    {SortBy::PLAYCOUNT, 567, {"%T - %A", "%V"}},
    {SortBy::LAST_PLAYED, 568, {LIBRARY_TRACK_FORMAT, "%p"}},
};
const Options CONTENT_SONGS{
    {SortBy::TRACK_NUMBER, 554, {TRACK_FORMAT, "%D"}},
    {SortBy::TITLE, 556, {"%T - %A", "%D"}, MUSIC},
    {SortBy::ALBUM, 558, {"%B - %T - %A", "%D"}, MUSIC},
    {SortBy::ARTIST, 557, {"%A - %T", "%D"}, MUSIC},
    {SortBy::ARTIST_THEN_YEAR, 578, {"%A - %T", "%Y"}, MUSIC},
    {SortBy::LABEL, 551, {TRACK_FORMAT, "%D"}, MUSIC},
    {SortBy::TIME, 180, {"%T - %A", "%D"}},
    {SortBy::RATING, 563, {"%T - %A", "%R"}},
    {SortBy::USER_RATING, 38018, {"%T - %A", "%r"}},
    {SortBy::YEAR, 562, {"%T - %A", "%Y"}},
    {SortBy::DATE_ADDED, 570, {"%T - %A", "%a"}},
    {SortBy::PLAYCOUNT, 567, {"%T - %A", "%V"}},
    {SortBy::ORIG_DATE, 38079, {"%T - %A", "%e"}, Attributes::NONE, true},
    {SortBy::BPM, 38080, {"%T - %A", "%f"}},
};
const Options SONGS_ADDED_LAST{
    {SortBy::NONE, 552, {LIBRARY_TRACK_FORMAT, "%a"}},
};
const Options SONGS_PLAYED_LAST{
    {SortBy::LAST_PLAYED, 568, {LIBRARY_TRACK_FORMAT, "%p"}},
};
const Options SONGS_PLAYED_MOST{
    {SortBy::NONE, 576, {"%T - %A", "%V"}},
};

constexpr std::string_view NO_PARENT{};
constexpr ListingOrigin NODE{ListingOrigin::NODE};
constexpr ListingOrigin CONTENT{ListingOrigin::CONTENT};
constexpr ListingOrigin ADDED_LAST{ListingOrigin::ADDED_LAST};
constexpr ListingOrigin PLAYED_LAST{ListingOrigin::PLAYED_LAST};
constexpr ListingOrigin PLAYED_MOST{ListingOrigin::PLAYED_MOST};

const std::vector<Entry>& Entries()
{
  const std::string_view movie{MEDIA::NameOf(TYPE::MOVIE)};
  const std::string_view set{MEDIA::NameOf(TYPE::VIDEO_COLLECTION)};
  const std::string_view tvshow{MEDIA::NameOf(TYPE::TV_SHOW)};
  const std::string_view season{MEDIA::NameOf(TYPE::SEASON)};
  const std::string_view episode{MEDIA::NameOf(TYPE::EPISODE)};
  const std::string_view musicvideo{MEDIA::NameOf(TYPE::MUSIC_VIDEO)};
  const std::string_view artist{MEDIA::NameOf(TYPE::ARTIST)};
  const std::string_view album{MEDIA::NameOf(TYPE::ALBUM)};
  const std::string_view song{MEDIA::NameOf(TYPE::SONG)};
  const std::string_view genre{MEDIA::NameOf(TYPE::GENRE)};
  constexpr MediaSection VIDEO{MediaSection::VIDEO};
  constexpr MediaSection MUSIC_SECTION{MediaSection::MUSIC};

  static const std::vector<Entry> entries{
    // section, kind, parent, origin, options,
    //   view mode state, sort state, save state, sort method, sort order, playlist masks
    {VIDEO, MEDIA::NameOf(TYPE::ACTOR), NO_PARENT, NODE, VIDEO_PEOPLE,
       STATE::VIDEO_NAV_ACTORS, STATE::VIDEO_NAV_ACTORS, STATE::VIDEO_NAV_ACTORS, SortBy::LABEL},
    {VIDEO, MEDIA::NameOf(TYPE::DIRECTOR), NO_PARENT, NODE, VIDEO_PEOPLE,
       STATE::VIDEO_NAV_ACTORS, STATE::VIDEO_NAV_ACTORS, NO_STATE, SortBy::LABEL},
    {VIDEO, MEDIA::NameOf(TYPE::WRITER), NO_PARENT, NODE, VIDEO_PEOPLE,
       STATE::VIDEO_NAV_ACTORS, STATE::VIDEO_NAV_ACTORS, NO_STATE, SortBy::LABEL},
    // The artists of music videos, which the video database lists as actors
    {VIDEO, artist, NO_PARENT, NODE, VIDEO_PEOPLE,
       STATE::VIDEO_NAV_ACTORS, STATE::VIDEO_NAV_ACTORS, STATE::VIDEO_NAV_ACTORS, SortBy::LABEL},
    // People in any role, and the roles people have
    {VIDEO, LISTING_KIND::PERSON, NO_PARENT, NODE, VIDEO_PEOPLE,
       STATE::VIDEO_NAV_ACTORS, STATE::VIDEO_NAV_ACTORS, NO_STATE, SortBy::LABEL},
    {VIDEO, LISTING_KIND::ROLE, NO_PARENT, NODE, VIDEO_GROUPS,
       STATE::VIDEO_NAV_GENRES, STATE::VIDEO_NAV_GENRES, NO_STATE, SortBy::LABEL},
    {VIDEO, LISTING_KIND::YEAR, NO_PARENT, NODE, VIDEO_YEARS,
       STATE::VIDEO_NAV_YEARS, STATE::VIDEO_NAV_YEARS, STATE::VIDEO_NAV_YEARS, SortBy::LABEL},
    {VIDEO, genre, NO_PARENT, NODE, VIDEO_GROUPS,
       STATE::VIDEO_NAV_GENRES, STATE::VIDEO_NAV_GENRES, STATE::VIDEO_NAV_GENRES, SortBy::LABEL},
    {VIDEO, LISTING_KIND::VARIANT, NO_PARENT, NODE, VIDEO_GROUPS,
       STATE::VIDEO_NAV_GENRES, STATE::VIDEO_NAV_GENRES, NO_STATE, SortBy::LABEL},
    {VIDEO, MEDIA::NameOf(TYPE::COUNTRY), NO_PARENT, NODE, VIDEO_GROUPS,
       STATE::VIDEO_NAV_GENRES, STATE::VIDEO_NAV_GENRES, NO_STATE, SortBy::LABEL},
    {VIDEO, MEDIA::NameOf(TYPE::STUDIO), NO_PARENT, NODE, VIDEO_GROUPS,
       STATE::VIDEO_NAV_GENRES, STATE::VIDEO_NAV_GENRES, NO_STATE, SortBy::LABEL},
    {VIDEO, album, NO_PARENT, NODE, VIDEO_GROUPS,
       STATE::VIDEO_NAV_GENRES, STATE::VIDEO_NAV_GENRES, NO_STATE, SortBy::LABEL},
    {VIDEO, set, NO_PARENT, NODE, VIDEO_SETS,
       STATE::VIDEO_NAV_GENRES, STATE::VIDEO_NAV_GENRES, NO_STATE, SortBy::LABEL},
    {VIDEO, MEDIA::NameOf(TYPE::TAG), NO_PARENT, NODE, VIDEO_TAGS,
       STATE::VIDEO_NAV_GENRES, STATE::VIDEO_NAV_GENRES, NO_STATE, SortBy::LABEL},
    {VIDEO, MEDIA::NameOf(TYPE::VIDEO_VERSION), NO_PARENT, NODE, VIDEO_TAGS,
       STATE::VIDEO_NAV_GENRES, STATE::VIDEO_NAV_GENRES, NO_STATE, SortBy::LABEL},
    {VIDEO, movie, NO_PARENT, NODE, MOVIES,
       STATE::VIDEO_NAV_TITLES, STATE::VIDEO_NAV_TITLES, STATE::VIDEO_NAV_TITLES},
    {VIDEO, movie, set, NODE, SET_MOVIES,
       STATE::VIDEO_NAV_TITLES, NO_STATE, NO_STATE, SortBy::YEAR, SortOrder::ASCENDING},
    // A video's variants, below it, viewed as a movie's versions; the variants of other media
    // types take their type's entry
    {VIDEO, movie, movie, NODE, VIDEO_VARIANTS,
       STATE::VIDEO_NAV_VERSIONS, STATE::VIDEO_NAV_VERSIONS, STATE::VIDEO_NAV_VERSIONS, SortBy::LABEL},
    {VIDEO, episode, episode, NODE, VIDEO_VARIANTS,
       STATE::VIDEO_NAV_VERSIONS, STATE::VIDEO_NAV_VERSIONS, STATE::VIDEO_NAV_VERSIONS, SortBy::LABEL},
    {VIDEO, musicvideo, musicvideo, NODE, VIDEO_VARIANTS,
       STATE::VIDEO_NAV_VERSIONS, STATE::VIDEO_NAV_VERSIONS, STATE::VIDEO_NAV_VERSIONS, SortBy::LABEL},
    {VIDEO, MEDIA::NameOf(TYPE::EXTRA), NO_PARENT, NODE, EXTRAS,
       NO_STATE, NO_STATE, NO_STATE, SortBy::NONE, SortOrder::NONE},
    {VIDEO, LISTING_KIND::RELATED, NO_PARENT, NODE, RELATED,
       NO_STATE, NO_STATE, NO_STATE, SortBy::LABEL, SortOrder::ASCENDING},
    {VIDEO, movie, NO_PARENT, ADDED_LAST, MOVIES_ADDED_LAST,
       STATE::VIDEO_NAV_TITLES, NO_STATE, NO_STATE, SortBy::NONE, SortOrder::NONE},
    {VIDEO, movie, NO_PARENT, CONTENT, CONTENT_MOVIES,
       STATE::VIDEO_NAV_TITLES, STATE::VIDEO_NAV_TITLES, STATE::VIDEO_NAV_TITLES, {}, {},
       {"%T", "%R", "%T", "%R"}},
    {VIDEO, tvshow, NO_PARENT, NODE, TVSHOWS,
       STATE::VIDEO_NAV_TVSHOWS, STATE::VIDEO_NAV_TVSHOWS, STATE::VIDEO_NAV_TVSHOWS,
       SortBy::SORT_TITLE},
    {VIDEO, tvshow, NO_PARENT, ListingOrigin::IN_PROGRESS, TVSHOWS,
       STATE::VIDEO_NAV_TVSHOWS, STATE::VIDEO_NAV_TVSHOWS, NO_STATE, SortBy::SORT_TITLE},
    {VIDEO, tvshow, NO_PARENT, CONTENT, CONTENT_TVSHOWS,
       STATE::VIDEO_NAV_TVSHOWS, STATE::VIDEO_NAV_TVSHOWS, STATE::VIDEO_NAV_TVSHOWS, {}, {},
       {"%T", "%M", "%T", "%M"}},
    {VIDEO, season, tvshow, NODE, SEASONS,
       STATE::VIDEO_NAV_SEASONS, STATE::VIDEO_NAV_SEASONS, STATE::VIDEO_NAV_SEASONS,
       SortBy::SEASON},
    {VIDEO, episode, season, NODE, SEASON_EPISODES,
       STATE::VIDEO_NAV_EPISODES, STATE::VIDEO_NAV_EPISODES, STATE::VIDEO_NAV_EPISODES},
    {VIDEO, episode, tvshow, NODE, TVSHOW_EPISODES,
       STATE::VIDEO_NAV_EPISODES, STATE::VIDEO_NAV_EPISODES, STATE::VIDEO_NAV_EPISODES},
    {VIDEO, episode, NO_PARENT, ADDED_LAST, EPISODES_ADDED_LAST,
       STATE::VIDEO_NAV_EPISODES, NO_STATE, NO_STATE, SortBy::NONE, SortOrder::NONE},
    {VIDEO, episode, NO_PARENT, CONTENT, CONTENT_EPISODES,
       STATE::VIDEO_NAV_EPISODES, STATE::VIDEO_NAV_EPISODES, STATE::VIDEO_NAV_EPISODES, {}, {},
       {"%Z - %H. %T", "%R"}},
    {VIDEO, musicvideo, NO_PARENT, NODE, MUSICVIDEOS,
       STATE::VIDEO_NAV_MUSICVIDEOS, STATE::VIDEO_NAV_MUSICVIDEOS, STATE::VIDEO_NAV_MUSICVIDEOS},
    {VIDEO, musicvideo, NO_PARENT, ADDED_LAST, MUSICVIDEOS_ADDED_LAST,
       STATE::VIDEO_NAV_MUSICVIDEOS, NO_STATE, NO_STATE, SortBy::NONE, SortOrder::NONE},
    {VIDEO, musicvideo, NO_PARENT, CONTENT, MUSICVIDEOS,
       STATE::VIDEO_NAV_MUSICVIDEOS, STATE::VIDEO_NAV_MUSICVIDEOS, STATE::VIDEO_NAV_MUSICVIDEOS,
       {}, {}, {"%A - %T", "%Y"}},

    {MUSIC_SECTION, genre, NO_PARENT, NODE, MUSIC_GENRES,
       NO_STATE, NO_STATE, NO_STATE, SortBy::GENRE, SortOrder::ASCENDING},
    {MUSIC_SECTION, LISTING_KIND::ROLE, NO_PARENT, NODE, MUSIC_ROLES,
       NO_STATE, NO_STATE, NO_STATE, SortBy::NONE, SortOrder::NONE},
    {MUSIC_SECTION, LISTING_KIND::YEAR, NO_PARENT, NODE, MUSIC_YEARS,
       NO_STATE, NO_STATE, NO_STATE, SortBy::LABEL, SortOrder::ASCENDING},
    {MUSIC_SECTION, LISTING_KIND::VARIANT, NO_PARENT, NODE, MUSIC_VARIANT_LABELS,
       NO_STATE, NO_STATE, NO_STATE, SortBy::LABEL, SortOrder::ASCENDING},
    {MUSIC_SECTION, artist, NO_PARENT, NODE, ARTISTS,
       STATE::MUSIC_NAV_ARTISTS, STATE::MUSIC_NAV_ARTISTS, STATE::MUSIC_NAV_ARTISTS,
       SortBy::ARTIST},
    {MUSIC_SECTION, artist, NO_PARENT, CONTENT, ARTISTS,
       STATE::MUSIC_NAV_ARTISTS, STATE::MUSIC_NAV_ARTISTS, NO_STATE, SortBy::ARTIST, {},
       {"%F", "", "%A", ""}},
    {MUSIC_SECTION, album, NO_PARENT, NODE, ALBUMS,
       STATE::MUSIC_NAV_ALBUMS, STATE::MUSIC_NAV_ALBUMS, STATE::MUSIC_NAV_ALBUMS},
    {MUSIC_SECTION, album, NO_PARENT, ADDED_LAST, ALBUMS_ADDED_LAST,
       STATE::MUSIC_NAV_ALBUMS, NO_STATE, NO_STATE, SortBy::NONE, SortOrder::NONE},
    {MUSIC_SECTION, album, NO_PARENT, PLAYED_LAST, ALBUMS_PLAYED_LAST,
       STATE::MUSIC_NAV_ALBUMS, NO_STATE, NO_STATE, SortBy::LAST_PLAYED, SortOrder::NONE},
    {MUSIC_SECTION, album, NO_PARENT, PLAYED_MOST, ALBUMS_PLAYED_MOST,
       NO_STATE, NO_STATE, NO_STATE, SortBy::NONE, SortOrder::NONE},
    {MUSIC_SECTION, album, NO_PARENT, CONTENT, ALBUMS,
       STATE::MUSIC_NAV_ALBUMS, STATE::MUSIC_NAV_SONGS, STATE::MUSIC_NAV_SONGS, {}, {},
       {"%F", "", ALBUM_FORMAT, "%D"}},
    {MUSIC_SECTION, song, NO_PARENT, NODE, SONGS,
       STATE::MUSIC_NAV_SONGS, STATE::MUSIC_NAV_SONGS, STATE::MUSIC_NAV_SONGS},
    {MUSIC_SECTION, song, artist, NODE, SONGS,
       STATE::MUSIC_NAV_SONGS, STATE::MUSIC_NAV_SONGS, STATE::MUSIC_NAV_SONGS, SortBy::ALBUM},
    {MUSIC_SECTION, song, NO_PARENT, ListingOrigin::SINGLES, SINGLES,
       STATE::MUSIC_NAV_SONGS, STATE::MUSIC_NAV_SONGS, STATE::MUSIC_NAV_SONGS},
    {MUSIC_SECTION, song, album, ADDED_LAST, SONGS_ADDED_LAST,
       STATE::MUSIC_NAV_SONGS, NO_STATE, NO_STATE, SortBy::NONE, SortOrder::NONE},
    {MUSIC_SECTION, song, album, PLAYED_LAST, SONGS_PLAYED_LAST,
       STATE::MUSIC_NAV_ALBUMS, NO_STATE, NO_STATE, SortBy::LAST_PLAYED, SortOrder::NONE},
    {MUSIC_SECTION, song, album, PLAYED_MOST, SONGS,
       STATE::MUSIC_NAV_SONGS, STATE::MUSIC_NAV_SONGS, NO_STATE},
    {MUSIC_SECTION, song, NO_PARENT, PLAYED_MOST, SONGS_PLAYED_MOST,
       STATE::MUSIC_NAV_SONGS, NO_STATE, NO_STATE, SortBy::NONE, SortOrder::NONE},
    {MUSIC_SECTION, song, NO_PARENT, CONTENT, CONTENT_SONGS,
       STATE::MUSIC_NAV_SONGS, STATE::MUSIC_NAV_SONGS, STATE::MUSIC_NAV_SONGS, {}, {},
       {TRACK_FORMAT, "%D"}},
    {MUSIC_SECTION, musicvideo, NO_PARENT, NODE, MUSIC_MUSICVIDEOS,
       STATE::MUSIC_NAV_SONGS, NO_STATE, NO_STATE, SortBy::LABEL, SortOrder::ASCENDING},
  };
  return entries;
}

// clang-format on

const Entry* Find(const ListingContext& context, std::string_view parent)
{
  const auto& entries{Entries()};
  const auto it{std::ranges::find_if(entries,
                                     [&context, parent](const Entry& entry)
                                     {
                                       return entry.section == context.section &&
                                              entry.kind == context.kind &&
                                              entry.parent == parent &&
                                              entry.origin == context.origin;
                                     })};
  return it != entries.end() ? &*it : nullptr;
}

struct Formats
{
  std::string track;
  std::string libraryTrack;
  std::string album;
};

std::string Resolve(const char* mask, const Formats& formats)
{
  const std::string_view text{mask};
  if (text == TRACK_FORMAT)
    return formats.track;
  if (text == LIBRARY_TRACK_FORMAT)
    return formats.libraryTrack;
  if (text == ALBUM_FORMAT)
    return formats.album;
  return std::string{text};
}

LABEL_MASKS Resolve(const Masks& masks, const Formats& formats)
{
  return {Resolve(masks.file, formats), Resolve(masks.file2, formats),
          Resolve(masks.folder, formats), Resolve(masks.folder2, formats)};
}
} // namespace

std::optional<LibraryListing> CLibrarySortOptions::Get(const ListingContext& context)
{
  const Entry* entry{Find(context, context.parent)};
  if (!entry && !context.parent.empty())
    entry = Find(context, NO_PARENT);
  if (!entry)
    return std::nullopt;

  const auto settingsComponent{CServiceBroker::GetSettingsComponent()};
  const std::shared_ptr<CSettings> settings{settingsComponent->GetSettings()};

  Formats formats;
  formats.track = settings->GetString(CSettings::SETTING_MUSICFILES_TRACKFORMAT);
  formats.libraryTrack = settings->GetString(CSettings::SETTING_MUSICFILES_LIBRARYTRACKFORMAT);
  if (formats.libraryTrack.empty())
    formats.libraryTrack = formats.track;
  formats.album = settingsComponent->GetAdvancedSettings()->m_strMusicLibraryAlbumFormat;
  if (formats.album.empty())
    formats.album = "%B";

  const bool ignoreArticles{settings->GetBool(CSettings::SETTING_FILELISTS_IGNORETHEWHENSORTING)};
  const bool artistSortName{settings->GetBool(CSettings::SETTING_MUSICLIBRARY_USEARTISTSORTNAME)};
  const bool originalDate{settings->GetBool(CSettings::SETTING_MUSICLIBRARY_USEORIGINALDATE)};

  LibraryListing listing;
  for (const Option& option : entry->options)
  {
    if (option.unlessOriginalDate && originalDate)
      continue;

    int attributes{SortAttributeNone};
    if (option.attributes != Attributes::NONE && ignoreArticles)
      attributes |= SortAttributeIgnoreArticle;
    if (option.attributes == Attributes::MUSIC && artistSortName)
      attributes |= SortAttributeUseArtistSortName;

    listing.sortOptions.push_back({option.sortBy, static_cast<SortAttribute>(attributes),
                                   option.label, Resolve(option.masks, formats)});
  }
  listing.viewState = entry->viewState;
  listing.sortState = entry->sortState;
  listing.saveState = entry->saveState;
  listing.sortBy = entry->sortBy;
  listing.sortOrder = entry->sortOrder;
  listing.playlistMasks = Resolve(entry->playlistMasks, formats);
  return listing;
}

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "media/ItemCapabilities.h"
#include "media/MediaType.h"

#include <algorithm>
#include <string>
#include <tuple>
#include <vector>

#include <gtest/gtest.h>

using namespace KODI::MEDIA;

namespace
{
constexpr KODI::MEDIA::TYPE FIRST{KODI::MEDIA::TYPE::MUSIC};
constexpr KODI::MEDIA::TYPE LAST{KODI::MEDIA::TYPE::WRITER};

KODI::MEDIA::TYPE Next(KODI::MEDIA::TYPE type)
{
  return static_cast<KODI::MEDIA::TYPE>(static_cast<int>(type) + 1);
}
} // namespace

TEST(TestMediaType, EveryTypeReadsBackFromItsNames)
{
  for (KODI::MEDIA::TYPE type{FIRST}; type <= LAST; type = Next(type))
  {
    EXPECT_FALSE(NameOf(type).empty());
    EXPECT_EQ(MediaTypeFromName(NameOf(type)), type) << NameOf(type);
    EXPECT_EQ(MediaTypeFromName(PluralNameOf(type)), type) << PluralNameOf(type);
  }
}

TEST(TestMediaType, NamesAreTheStoredSpellings)
{
  EXPECT_EQ(NameOf(KODI::MEDIA::TYPE::VIDEO_COLLECTION), "set");
  EXPECT_EQ(PluralNameOf(KODI::MEDIA::TYPE::VIDEO_COLLECTION), "sets");
  EXPECT_EQ(NameOf(KODI::MEDIA::TYPE::TV_SHOW), "tvshow");
  EXPECT_EQ(PluralNameOf(KODI::MEDIA::TYPE::MUSIC), "music");
  EXPECT_EQ(NameOf(KODI::MEDIA::TYPE::NONE), "");
}

TEST(TestMediaType, AKindTheLibraryIsBrowsedByIsNamedAsItsItemsAndListingsAre)
{
  using enum KODI::MEDIA::TYPE;
  const std::vector<std::tuple<KODI::MEDIA::TYPE, std::string, std::string>> kinds{
      {GENRE, "genre", "genres"},    {COUNTRY, "country", "countries"},
      {STUDIO, "studio", "studios"}, {TAG, "tag", "tags"},
      {ACTOR, "actor", "actors"},    {DIRECTOR, "director", "directors"},
      {WRITER, "writer", "writers"},
  };
  for (const auto& [kind, name, plural] : kinds)
  {
    EXPECT_EQ(NameOf(kind), name);
    EXPECT_EQ(PluralNameOf(kind), plural);
    EXPECT_EQ(MediaTypeOf(name), kind) << name;
    EXPECT_EQ(MediaTypeFromName(plural), kind) << plural;
    EXPECT_FALSE(IsMedia(kind)) << name;
    EXPECT_FALSE(IsContainer(kind)) << name;
  }
}

TEST(TestMediaType, OnlyAMediaTypeIsMedia)
{
  for (KODI::MEDIA::TYPE type{FIRST}; type <= KODI::MEDIA::TYPE::VIDEO_VERSION; type = Next(type))
    EXPECT_TRUE(IsMedia(type)) << NameOf(type);
  EXPECT_FALSE(IsMedia(KODI::MEDIA::TYPE::NONE));
}

TEST(TestMediaType, FormatsAsItsName)
{
  const KODI::MEDIA::TYPE movie{KODI::MEDIA::TYPE::MOVIE};
  EXPECT_EQ(fmt::format("{}", movie), "movie");
  EXPECT_EQ(fmt::format("{}", KODI::MEDIA::TYPE::TV_SHOW), "tvshow");
  EXPECT_EQ(fmt::format("{:s}", KODI::MEDIA::TYPE::ALBUM), "album");
}

TEST(TestMediaType, AFacetOrUnknownNameIsNoType)
{
  EXPECT_EQ(MediaTypeFromName(""), KODI::MEDIA::TYPE::NONE);
  EXPECT_EQ(MediaTypeFromName("year"), KODI::MEDIA::TYPE::NONE);
}

TEST(TestMediaType, ANameIsReadInAnyCase)
{
  EXPECT_EQ(MediaTypeFromName("Movie"), KODI::MEDIA::TYPE::MOVIE);
  EXPECT_EQ(MediaTypeFromName("TVSHOWS"), KODI::MEDIA::TYPE::TV_SHOW);
}

TEST(TestMediaType, OnlyTheStoredNameIsTheTypeExactly)
{
  for (KODI::MEDIA::TYPE type{FIRST}; type <= LAST; type = Next(type))
    EXPECT_EQ(MediaTypeOf(NameOf(type)), type) << NameOf(type);
  EXPECT_EQ(MediaTypeOf("movies"), KODI::MEDIA::TYPE::NONE);
  EXPECT_EQ(MediaTypeOf("Movie"), KODI::MEDIA::TYPE::NONE);
  EXPECT_EQ(MediaTypeOf(""), KODI::MEDIA::TYPE::NONE);
}

TEST(TestMediaType, ContainersHoldOtherItems)
{
  EXPECT_TRUE(IsContainer(KODI::MEDIA::TYPE::ALBUM));
  EXPECT_TRUE(IsContainer(KODI::MEDIA::TYPE::TV_SHOW));
  EXPECT_TRUE(IsContainer(KODI::MEDIA::TYPE::VIDEO_COLLECTION));
  EXPECT_FALSE(IsContainer(KODI::MEDIA::TYPE::MOVIE));
  EXPECT_FALSE(IsContainer(KODI::MEDIA::TYPE::SONG));
  EXPECT_FALSE(IsContainer(KODI::MEDIA::TYPE::NONE));
}

TEST(TestMediaType, ABackendsOwnTypeKeepsItsName)
{
  ASSERT_EQ("x-", CUSTOM_TYPE_PREFIX);
  const MediaType custom{MediaType::Of("x-homevideo")};
  EXPECT_TRUE(custom.IsCustom());
  EXPECT_EQ(TYPE::CUSTOM, custom);
  EXPECT_EQ("x-homevideo", NameOf(custom));
  EXPECT_NE(MediaType::Of("x-photo"), custom);
  EXPECT_EQ(MediaType::Of("x-homevideo"), custom);

  EXPECT_EQ(TYPE::MOVIE, MediaType::Of("movie"));
  EXPECT_EQ("movie", NameOf(MediaType{TYPE::MOVIE}));
  // Only prefixed names are custom, so they can't clash with a type Kodi adds later
  EXPECT_EQ(TYPE::NONE, MediaType::Of("homevideo"));
  EXPECT_EQ(TYPE::NONE, MediaType::Of(CUSTOM_TYPE_PREFIX));
  EXPECT_EQ(TYPE::NONE, MediaType::Of("x-Home/Video"));
  EXPECT_EQ("", NameOf(TYPE::CUSTOM));
}

TEST(TestMediaType, ATypeThatHoldsOthersIsAContainer)
{
  for (const TYPE type :
       {TYPE::TV_SHOW, TYPE::SEASON, TYPE::VIDEO_COLLECTION, TYPE::ARTIST, TYPE::ALBUM})
    EXPECT_TRUE(IsContainer(type)) << NameOf(type);
  // Media groups hold no items of their own
  for (const TYPE type : {TYPE::MOVIE, TYPE::EPISODE, TYPE::MUSIC_VIDEO, TYPE::SONG, TYPE::VIDEO,
                          TYPE::MUSIC, TYPE::GENRE})
    EXPECT_FALSE(IsContainer(type)) << NameOf(type);
}

namespace
{
std::vector<std::string> Sorted(const std::vector<MediaType>& types)
{
  std::vector<std::string> names;
  for (const MediaType& type : types)
    names.push_back(NameOf(type));
  std::ranges::sort(names);
  return names;
}
} // namespace

TEST(TestMediaType, AChangeAffectsTheTypesHoldingItThatShowWhatChanged)
{
  using enum Capability;
  // A change of anything goes up along what holders show of it
  EXPECT_EQ((std::vector<std::string>{"episode", "season", "tvshow"}),
            Sorted(AffectedBy(TYPE::EPISODE)));
  EXPECT_EQ((std::vector<std::string>{"movie", "set"}), Sorted(AffectedBy(TYPE::MOVIE)));
  // An artist shows nothing of its songs and music videos
  EXPECT_EQ((std::vector<std::string>{"album", "song"}), Sorted(AffectedBy(TYPE::SONG)));
  EXPECT_EQ((std::vector<std::string>{"musicvideo"}), Sorted(AffectedBy(TYPE::MUSIC_VIDEO)));

  EXPECT_EQ((std::vector<std::string>{"episode", "season", "tvshow"}),
            Sorted(AffectedBy(TYPE::EPISODE, {RESUME})));
  EXPECT_EQ((std::vector<std::string>{"episode"}),
            Sorted(AffectedBy(TYPE::EPISODE, {USER_RATING})));
  EXPECT_EQ((std::vector<std::string>{"x-photo"}), Sorted(AffectedBy(MediaType::Of("x-photo"))));
}

TEST(TestMediaType, AddingOrRemovingAnItemAffectsEveryTypeHoldingIt)
{
  EXPECT_EQ((std::vector<std::string>{"album", "artist", "song"}),
            Sorted(AffectedByAddingOrRemoving(TYPE::SONG)));
  EXPECT_EQ((std::vector<std::string>{"artist", "musicvideo"}),
            Sorted(AffectedByAddingOrRemoving(TYPE::MUSIC_VIDEO)));
}

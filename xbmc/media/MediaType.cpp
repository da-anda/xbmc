/*
 *  Copyright (C) 2013-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "MediaType.h"

#include "ServiceBroker.h"
#include "media/ItemCapabilities.h"
#include "resources/LocalizeStrings.h"
#include "resources/ResourcesComponent.h"
#include "utils/ContentNames.h"
#include "utils/StringUtils.h"

#include <algorithm>
#include <array>
#include <functional>
#include <utility>
#include <vector>

namespace KODI::MEDIA
{

namespace
{
struct MediaTypeInfo
{
  TYPE type;
  std::string_view name;
  std::string_view plural;
  bool media;
  int localizationSingularCapital;
};

// clang-format off
constexpr std::array<MediaTypeInfo, 22> MEDIA_TYPES{{
    {TYPE::MUSIC,            "music",        "music",                true,    249},
    {TYPE::ARTIST,           "artist",       CONTENT::ARTISTS,       true,    557},
    {TYPE::ALBUM,            "album",        CONTENT::ALBUMS,        true,    558},
    {TYPE::SONG,             "song",         CONTENT::SONGS,         true,    179},
    {TYPE::VIDEO,            "video",        "videos",               true,    291},
    {TYPE::VIDEO_COLLECTION, "set",          CONTENT::SETS,          true,  20141},
    {TYPE::MUSIC_VIDEO,      "musicvideo",   CONTENT::MUSICVIDEOS,   true,  20391},
    {TYPE::MOVIE,            "movie",        CONTENT::MOVIES,        true,  20338},
    {TYPE::TV_SHOW,          "tvshow",       CONTENT::TVSHOWS,       true,  36902},
    {TYPE::SEASON,           "season",       CONTENT::SEASONS,       true,  20373},
    {TYPE::EPISODE,          "episode",      CONTENT::EPISODES,      true,  20359},
    {TYPE::VIDEO_VERSION,    "videoversion", CONTENT::VIDEOVERSIONS, true,  40012},
    {TYPE::GENRE,            "genre",        CONTENT::GENRES,        false,     0},
    {TYPE::COUNTRY,          "country",      CONTENT::COUNTRIES,     false,     0},
    {TYPE::STUDIO,           "studio",       CONTENT::STUDIOS,       false,     0},
    {TYPE::TAG,              "tag",          CONTENT::TAGS,          false,     0},
    {TYPE::ACTOR,            "actor",        CONTENT::ACTORS,        false,     0},
    {TYPE::DIRECTOR,         "director",     CONTENT::DIRECTORS,     false,     0},
    {TYPE::WRITER,           "writer",       CONTENT::WRITERS,       false,     0},
    {TYPE::PERSON,           "person",       "people",               false,     0},
    {TYPE::EXTRA,            "extra",        "extras",               true,  40872},
    {TYPE::EXTRA_FOLDER,     "extrafolder",  "extrafolders",         true,      0},
}};

//! Which item types an item of a type may hold, and what of them it shows as its own, such as
//! a season how many of its episodes are watched. A type holding others is a collection.
struct Holds
{
  TYPE holder;
  TYPE held;
  bool showsPlayState;
};

constexpr std::array<Holds, 10> HOLDS{{
    {TYPE::TV_SHOW,          TYPE::SEASON,      true},
    {TYPE::TV_SHOW,          TYPE::EPISODE,     true},
    {TYPE::SEASON,           TYPE::EPISODE,     true},
    {TYPE::VIDEO_COLLECTION, TYPE::MOVIE,       true},
    {TYPE::ALBUM,            TYPE::SONG,        true},
    {TYPE::ARTIST,           TYPE::ALBUM,       false},
    {TYPE::ARTIST,           TYPE::SONG,        false},
    {TYPE::ARTIST,           TYPE::MUSIC_VIDEO, false},
    {TYPE::EXTRA_FOLDER,     TYPE::EXTRA,       true},
    {TYPE::EXTRA_FOLDER,     TYPE::EXTRA_FOLDER, true},
}};
// clang-format on

const MediaTypeInfo* Find(TYPE type)
{
  const auto it = std::ranges::find(MEDIA_TYPES, type, &MediaTypeInfo::type);
  return it != MEDIA_TYPES.end() ? &*it : nullptr;
}

//! Every type's Field as a string, indexed by type, so a name can be handed out by reference.
template<std::string_view MediaTypeInfo::* Field>
const std::string& Text(TYPE type)
{
  static const std::array<std::string, static_cast<size_t>(TYPE::CUSTOM) + 1> texts = []
  {
    std::array<std::string, static_cast<size_t>(TYPE::CUSTOM) + 1> result;
    for (const MediaTypeInfo& info : MEDIA_TYPES)
      result[static_cast<size_t>(info.type)] = std::string{info.*Field};
    return result;
  }();
  return texts[static_cast<size_t>(type)];
}

} // namespace

const std::string& NameOf(TYPE type)
{
  return Text<&MediaTypeInfo::name>(type);
}

const std::string& PluralNameOf(TYPE type)
{
  return Text<&MediaTypeInfo::plural>(type);
}

TYPE MediaTypeFromName(std::string_view name)
{
  const auto it = std::ranges::find_if(MEDIA_TYPES,
                                       [name](const MediaTypeInfo& info)
                                       {
                                         return StringUtils::EqualsNoCase(name, info.name) ||
                                                StringUtils::EqualsNoCase(name, info.plural);
                                       });
  return it != MEDIA_TYPES.end() ? it->type : TYPE::NONE;
}

TYPE MediaTypeOf(std::string_view name)
{
  const auto it = std::ranges::find(MEDIA_TYPES, name, &MediaTypeInfo::name);
  return it != MEDIA_TYPES.end() ? it->type : TYPE::NONE;
}

bool IsMedia(TYPE type)
{
  const MediaTypeInfo* info = Find(type);
  return info && info->media;
}

bool IsContainer(TYPE type)
{
  return std::ranges::any_of(HOLDS, [type](const Holds& holds) { return holds.holder == type; });
}

std::vector<TYPE> ParentsOf(TYPE type)
{
  std::vector<TYPE> parents;
  for (const Holds& holds : HOLDS)
  {
    if (holds.held == type)
      parents.push_back(holds.holder);
  }
  return parents;
}

namespace
{
//! The type and, going up, every type holding the last one along the relations \p follow takes
std::vector<MediaType> Up(const MediaType& type, const std::function<bool(const Holds&)>& follow)
{
  std::vector<MediaType> affected{type};
  for (size_t i = 0; i < affected.size(); ++i)
  {
    for (const Holds& holds : HOLDS)
    {
      if (holds.held == affected[i] && follow(holds) &&
          std::ranges::find(affected, MediaType{holds.holder}) == affected.end())
        affected.emplace_back(holds.holder);
    }
  }
  return affected;
}
} // namespace

std::vector<MediaType> AffectedBy(const MediaType& type, const std::set<Capability>& aspects)
{
  const bool playState{aspects.empty() || aspects.contains(Capability::PLAY_STATE) ||
                       aspects.contains(Capability::RESUME)};
  return Up(type, [playState](const Holds& holds) { return playState && holds.showsPlayState; });
}

std::vector<MediaType> AffectedByAddingOrRemoving(const MediaType& type)
{
  return Up(type, [](const Holds&) { return true; });
}

MediaType MediaType::Of(std::string_view name)
{
  if (const TYPE type{MediaTypeOf(name)}; type != TYPE::NONE)
    return type;
  if (name.size() <= CUSTOM_TYPE_PREFIX.size() || !name.starts_with(CUSTOM_TYPE_PREFIX) ||
      !std::ranges::all_of(
          name.substr(CUSTOM_TYPE_PREFIX.size()),
          [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; }))
    return TYPE::NONE;
  MediaType custom{TYPE::CUSTOM};
  custom.m_custom = name;
  return custom;
}

const std::string& MediaType::Name() const
{
  return m_type == TYPE::CUSTOM ? m_custom : NameOf(m_type);
}

std::string GetCapitalLocalization(TYPE type)
{
  const MediaTypeInfo* info = Find(type);
  if (!info || !info->media)
    return {};
  return CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(
      info->localizationSingularCapital);
}

} // namespace KODI::MEDIA

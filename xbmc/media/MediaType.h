/*
 *  Copyright (C) 2013-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <fmt/format.h> //! \todo remove after upgrade to libfmt >= 10.0

namespace KODI::MEDIA
{

enum class Capability;

//! \brief What an item in a library listing is: media, or a kind the library is browsed by.
enum class TYPE
{
  NONE,
  MUSIC,
  ARTIST,
  ALBUM,
  SONG,
  VIDEO,
  VIDEO_COLLECTION,
  MUSIC_VIDEO,
  MOVIE,
  TV_SHOW,
  SEASON,
  EPISODE,
  VIDEO_VERSION,
  GENRE,
  COUNTRY,
  STUDIO,
  TAG,
  ACTOR,
  DIRECTOR,
  WRITER,
  //! A person, whatever their role: the role belongs to the link between person and item
  PERSON,
  //! An extra of an item, whatever its media: a trailer, a commentary, a poster scan
  EXTRA,
  //! A folder of extras, such as "Behind the scenes"
  EXTRA_FOLDER,
  //! A type a library backend defines; its name is kept by MediaType
  CUSTOM,
};

//! \brief The name a type is stored and exposed under, e.g. "movie". Empty for NONE.
const std::string& NameOf(TYPE type);

//! \brief Formats as its name, for fmt.
inline std::string_view format_as(TYPE type)
{
  return NameOf(type);
}

//! \brief The plural name, e.g. "movies", and "sets" for a video collection. Empty for NONE.
const std::string& PluralNameOf(TYPE type);

//! \brief The type \p name gives, singular or plural, in any case. NONE for any other text.
TYPE MediaTypeFromName(std::string_view name);

//! \brief The type whose stored name is exactly \p name. NONE for any other text.
TYPE MediaTypeOf(std::string_view name);

//! \brief Whether an item of this type is media: false for NONE and the kinds browsed by.
bool IsMedia(TYPE type);

//! \brief Whether a media item of this type holds other items, as an album holds songs.
bool IsContainer(TYPE type);

//! \brief The types that may hold an item of this type, as a season and a TV show hold episodes.
std::vector<TYPE> ParentsOf(TYPE type);

/*!
 * \brief Whether an item of type \p held without art of a type shows that art of its holder of type
 * \p holder instead, as a song without a thumb shows its album's.
 */
bool LendsArt(TYPE holder, TYPE held, std::string_view artType);

//! \brief The localized name of a media type as a heading, e.g. "Movie". Empty for the others.
std::string GetCapitalLocalization(TYPE type);

/*!
 * \brief What the name of a type a library backend defines starts with, so it can't clash with a
 * type Kodi adds later: "x-homevideo".
 */
inline constexpr std::string_view CUSTOM_TYPE_PREFIX{"x-"};

/*!
 * \brief A media type that may be one a library backend defines: Kodi's types are a TYPE, a
 * backend's own ones TYPE::CUSTOM with their name, which starts with CUSTOM_TYPE_PREFIX. Converts
 * to and from TYPE, so code handling Kodi's types needn't know.
 */
class MediaType
{
public:
  MediaType() = default;
  MediaType(TYPE type) : m_type(type) {}

  /*!
   * \brief The type a name gives: Kodi's type of that name, or a custom type for a name of
   * CUSTOM_TYPE_PREFIX followed by [a-z0-9-]. NONE for any other text.
   */
  static MediaType Of(std::string_view name);

  operator TYPE() const { return m_type; }
  TYPE Get() const { return m_type; }
  bool IsCustom() const { return m_type == TYPE::CUSTOM; }

  //! \brief The name it is stored and exposed under: Kodi's name of the type, or the custom one.
  const std::string& Name() const;

  bool operator==(const MediaType&) const = default;
  bool operator==(TYPE type) const { return m_type == type; }

private:
  TYPE m_type{TYPE::NONE};
  std::string m_custom;
};

/*!
 * \brief The types a change to an item of this type affects: the type, and going up step by step,
 * every type holding the last one that shows one of the changed aspects as its own, such as a
 * season and a TV show the play state of an episode. No aspects for a change of anything. A custom
 * type affects itself.
 */
std::vector<MediaType> AffectedBy(const MediaType& type, const std::set<Capability>& aspects = {});

//! \brief The types adding or removing an item of this type affects: the type and every type
//! holding it, going up step by step, whatever they show of it.
std::vector<MediaType> AffectedByAddingOrRemoving(const MediaType& type);

//! \brief The name a type is stored and exposed under, the custom name for a custom type.
inline const std::string& NameOf(const MediaType& type)
{
  return type.Name();
}

inline std::string_view format_as(const MediaType& type)
{
  return type.Name();
}

} // namespace KODI::MEDIA

#if FMT_VERSION < 100000
// user-type formatter for libfmt < 10.0
//! \todo remove after libfmt upgrade
template<>
struct fmt::formatter<KODI::MEDIA::TYPE> : fmt::formatter<std::string_view>
{
  auto format(const KODI::MEDIA::TYPE& type, format_context& ctx) const
  {
    return fmt::formatter<std::string_view>::format(KODI::MEDIA::format_as(type), ctx);
  }
};

template<>
struct fmt::formatter<KODI::MEDIA::MediaType> : fmt::formatter<std::string_view>
{
  auto format(const KODI::MEDIA::MediaType& type, format_context& ctx) const
  {
    return fmt::formatter<std::string_view>::format(KODI::MEDIA::format_as(type), ctx);
  }
};
#endif

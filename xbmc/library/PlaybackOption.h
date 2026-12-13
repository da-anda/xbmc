/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace KODI::LIBRARIES
{

//! \brief How a playback option delivers a source.
enum class PlayMethod
{
  //! The file as it is, from the server
  DIRECT_PLAY,
  //! The streams of the file in another container (a remux)
  DIRECT_STREAM,
  //! The streams converted by the server
  TRANSCODE,
  //! The file read directly, by its path as the server sees it
  DIRECT_PATH,
};

inline constexpr std::array<std::pair<PlayMethod, std::string_view>, 4> PLAY_METHOD_NAMES{{
    {PlayMethod::DIRECT_PLAY, "directplay"},
    {PlayMethod::DIRECT_STREAM, "directstream"},
    {PlayMethod::TRANSCODE, "transcode"},
    {PlayMethod::DIRECT_PATH, "directpath"},
}};

constexpr std::string_view NameOf(PlayMethod method)
{
  for (const auto& [known, name] : PLAY_METHOD_NAMES)
  {
    if (known == method)
      return name;
  }
  return {};
}

constexpr std::optional<PlayMethod> PlayMethodFromName(std::string_view name)
{
  for (const auto& [method, known] : PLAY_METHOD_NAMES)
  {
    if (known == name)
      return method;
  }
  return std::nullopt;
}

//! \brief One way a backend can play a source of one of its items, as it gives it at play time.
struct PlaybackOption
{
  std::string url;
  //! HTTP headers the URL needs, such as a token
  std::map<std::string, std::string, std::less<>> headers;
  PlayMethod method{PlayMethod::DIRECT_PLAY};
};

//! \brief The item property holding the name of the play method of the option an item plays from.
inline constexpr char PLAY_METHOD_PROPERTY[] = "library.playmethod";

} // namespace KODI::LIBRARIES

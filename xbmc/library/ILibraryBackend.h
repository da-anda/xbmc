/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "library/LibraryNode.h"

#include <optional>
#include <string>

class CFileItemList;

namespace KODI::LIBRARIES
{

//! \brief What the Library.HasContent() conditions ask a backend about.
enum class Content
{
  SONGS,
  SINGLES,
  COMPILATIONS,
  BOXSETS,
  MOVIES,
  MOVIE_SETS,
  TV_SHOWS,
  MUSIC_VIDEOS,
};

/*!
 * \brief A library: the local databases, a media server, another Kodi, ... Each configured
 * instance of a backend provider is one backend.
 */
class ILibraryBackend
{
public:
  virtual ~ILibraryBackend() = default;

  //! \brief "<provider>/<instance>", e.g. "database/video" for the local video database.
  virtual const std::string& GetId() const = 0;

  //! \brief The name shown to the user; may change.
  virtual std::string GetName() const = 0;

  /*!
   * \brief Lists what a request asks for.
   * \return false if the backend can't answer the request, or failed to
   */
  virtual bool List(const ListRequest& request, CFileItemList& items) { return false; }

  //! \brief Whether the backend has any content of a kind. Nullopt if it can't be told.
  virtual std::optional<bool> HasContent(Content content) { return std::nullopt; }

  //! \brief How many music artists have a role. Nullopt if the backend has no music roles.
  virtual std::optional<int> CountArtistsInRole(const std::string& role) { return std::nullopt; }
};

} // namespace KODI::LIBRARIES

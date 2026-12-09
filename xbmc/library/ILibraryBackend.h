/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "XBDateTime.h"
#include "library/LibraryNode.h"
#include "media/ItemCapabilities.h"
#include "media/LibraryItemReference.h"

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

class CFileItem;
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

//! \brief A change to a library item; what is empty stays as it is.
struct ItemChanges
{
  std::optional<int> playCount;
  std::optional<CDateTime> lastPlayed;
  struct Resume
  {
    //! In seconds; 0 clears the resume point
    double position{0.0};
    double total{0.0};
  };
  std::optional<Resume> resume;
  //! 0 for none, else 1 to 10
  std::optional<int> userRating;

  bool HasPlayState() const { return playCount || lastPlayed || resume; }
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

  //! \brief The icon shown for the backend; empty for none.
  virtual std::string GetIcon() const { return {}; }

  /*!
   * \brief Whether it supports a capability for one of its items. The profile's write lock is
   * applied by the caller.
   */
  virtual bool Can(const CFileItem& item, MEDIA::Capability capability) const { return false; }

  /*!
   * \brief Whether it can be asked now. One that isn't, such as a media server that is down,
   * stays known and listed, marked unavailable, and requests to it fail at once.
   */
  virtual bool IsAvailable() const { return true; }

  /*!
   * \brief Asks itself again what content it has, after items were added or removed.
   */
  virtual void LearnContent() {}

  /*!
   * \brief Whether it stores what a capability changes. If it doesn't store the play state, its
   * items have none: Kodi keeps none for them and ignores what it lists.
   */
  virtual bool Stores(MEDIA::Capability capability) const { return false; }

  /*!
   * \brief Stores a change to one of its items.
   * \return false if it doesn't store such changes, or storing failed
   */
  virtual bool UpdateItem(const MEDIA::ItemReference& reference, const ItemChanges& changes)
  {
    return false;
  }

  /*!
   * \brief The content types it can serve: Kodi's are the sections of media:// ("movies",
   * "tvshows", "musicvideos", "music").
   */
  virtual std::vector<std::string> GetContentTypes() const = 0;

  //! \brief Whether it can serve a content type.
  bool Serves(std::string_view contentType) const
  {
    const std::vector<std::string> types{GetContentTypes()};
    return std::ranges::find(types, contentType) != types.end();
  }

  //! \brief Whether it serves a content type and has some of it, or can't tell.
  bool Offers(std::string_view contentType)
  {
    if (!Serves(contentType))
      return false;
    static constexpr std::array<std::pair<std::string_view, Content>, 4> CONTENT{{
        {"movies", Content::MOVIES},
        {"tvshows", Content::TV_SHOWS},
        {"musicvideos", Content::MUSIC_VIDEOS},
        {"music", Content::SONGS},
    }};
    const auto it{
        std::ranges::find(CONTENT, contentType, &std::pair<std::string_view, Content>::first)};
    return it == CONTENT.end() || HasContent(it->second).value_or(true);
  }

  /*!
   * \brief Lists what a request asks for.
   * \return false if the backend can't answer the request, or failed to
   */
  virtual bool List(const ListRequest& request, CFileItemList& items) { return false; }

  /*!
   * \brief One of its items, with the details asked for, such as the item a listing of its
   * children is named after.
   * \return null if it doesn't have the item, or failed
   */
  virtual std::shared_ptr<CFileItem> GetItem(const MEDIA::ItemReference& reference,
                                             const std::set<Detail>& details) = 0;

  //! \brief Whether the backend has any content of a kind. Nullopt if it can't be told.
  virtual std::optional<bool> HasContent(Content content) { return std::nullopt; }

  //! \brief How many music artists have a role. Nullopt if the backend has no music roles.
  virtual std::optional<int> CountArtistsInRole(const std::string& role) { return std::nullopt; }
};

} // namespace KODI::LIBRARIES

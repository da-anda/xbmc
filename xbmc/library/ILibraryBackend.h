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
#include "library/PlaybackOption.h"
#include "media/ItemCapabilities.h"
#include "media/LibraryItemReference.h"

#include <algorithm>
#include <array>
#include <map>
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
  struct Art
  {
    //! One of the images the backend offers, or an image file the user chose; empty for none
    std::string image;
    //! Whether the image is a file the backend reads itself to store it, such as by uploading it
    bool isFile{false};
  };
  //! The chosen image of each art type that changed
  std::map<std::string, Art, std::less<>> art;
  std::optional<std::string> title;
  std::optional<std::string> sortTitle;

  bool HasPlayState() const { return playCount || lastPlayed || resume; }
};

/*!
 * \brief How a backend's server is reached, for the images it gives relative to the server: the
 * URL of such an image is the base URL and its relative path, with the query parameters added and
 * the headers sent. Kept in memory only, as it may hold a token.
 */
struct Access
{
  std::string baseUrl;
  std::map<std::string, std::string, std::less<>> query;
  std::map<std::string, std::string, std::less<>> headers;

  bool operator==(const Access&) const = default;
};

//! \brief What a backend can do with the art of its items besides storing an image it offers.
struct ArtOptions
{
  //! Store an image file the user chose (ItemChanges::Art::isFile)
  bool upload{false};
  //! Store art of a type the user names, besides the art types it offers
  bool addArtType{false};
  //! Store a chosen image mirrored, as Kodi's image URL of it that shows it mirrored
  bool mirror{false};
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
   * \brief Whether it applies a change of a capability to a holder of a type, such as marking a
   * TV show watched, to what the holder holds itself. Kodi updates the held items of any other
   * holder one by one.
   */
  virtual bool HandlesAsWhole(MEDIA::Capability capability, const MEDIA::MediaType& holder) const
  {
    return false;
  }

  /*!
   * \brief Stores a change to one of its items.
   * \return false if it doesn't store such changes, or storing failed
   */
  virtual bool UpdateItem(const MEDIA::ItemReference& reference, const ItemChanges& changes)
  {
    return false;
  }

  //! \brief The art types it keeps for one of its items, for the user to choose images of.
  virtual std::vector<std::string> GetArtTypes(const MEDIA::ItemReference& reference) { return {}; }

  /*!
   * \brief What it can do with an art type of one of its items besides storing an image it offers.
   * \param artType empty before the user chose an art type; only addArtType applies then
   */
  virtual ArtOptions GetArtOptions(const MEDIA::ItemReference& reference,
                                   const std::string& artType) const
  {
    return {};
  }

  /*!
   * \brief Lists what it offers to choose from for an art type of one of its items: images, with
   * the image as their path, and folders with more of them, with an id of its own as their path.
   * \param folder the id of one of the folders it listed; empty for the art type's choices
   * \return false if it failed
   */
  virtual bool GetArtChoices(const MEDIA::ItemReference& reference,
                             const std::string& artType,
                             const std::string& folder,
                             CFileItemList& choices)
  {
    return false;
  }

  /*!
   * \brief Looks up the information of one of its items again.
   * \return false if it can't, or failed
   */
  virtual bool RefreshItem(const MEDIA::ItemReference& reference) { return false; }

  /*!
   * \brief Removes one of its items from its library; what happens to the item's files is its
   * own decision.
   * \return false if it can't, or failed
   */
  virtual bool RemoveItem(const MEDIA::ItemReference& reference) { return false; }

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

  /*!
   * \brief The ways a source of one of its items can be played, asked when playback starts. A URL
   * may hold what is valid only for a while, such as a session or a token.
   * \param sourceId the id of the source the item was listed with
   * \return the options in the order the backend prefers them; none if it can't be played, or
   * resolving failed
   */
  virtual std::vector<PlaybackOption> ResolveSource(const MEDIA::ItemReference& reference,
                                                    const std::string& sourceId)
  {
    return {};
  }

  /*!
   * \brief How its server is reached, for the images it gives relative to the server (a path
   * without a protocol), asked when Kodi first needs it in a session and again when the server
   * refuses it.
   * \return nullopt if it gives no images that way
   */
  virtual std::optional<Access> GetAccess() { return std::nullopt; }

  //! \brief Whether the backend has any content of a kind. Nullopt if it can't be told.
  virtual std::optional<bool> HasContent(Content content) { return std::nullopt; }
};

} // namespace KODI::LIBRARIES

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "interfaces/IAnnouncer.h"
#include "library/ILibraryBackend.h"
#include "library/LibraryCredits.h"
#include "media/MediaType.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class CFileItem;

namespace KODI::LIBRARIES
{

class CLibraryChanges;

/*!
 * \brief A local database as a library backend: the video database, or the music database.
 *
 * The databases announce their changes as VideoLibrary and AudioLibrary events, for JSON-RPC and
 * Python. The backend reports them to the library from there, as an add-on reports what its server
 * tells it. While a scan or clean runs it reports nothing; its end is reported as a change of
 * everything.
 *
 * A change that moves an entry to another file of a movie (another default version, another
 * Blu-ray playlist) can't be reported: the database lists the versions of a movie as entries with
 * the same id, told apart by their file, so their writers update the windows themselves.
 */
class CDatabaseBackend : public ILibraryBackend, private ANNOUNCEMENT::IAnnouncer
{
public:
  enum class Database
  {
    VIDEO,
    MUSIC,
  };

  /*!
   * \param changes where it reports its database's changes; none for nowhere
   */
  explicit CDatabaseBackend(Database database, std::weak_ptr<CLibraryChanges> changes = {});
  ~CDatabaseBackend() override;

  const std::string& GetId() const override;
  std::string GetName() const override;
  std::vector<std::string> GetContentTypes() const override;
  /*!
   * \brief What its database supports for one of its items; play state as for any file
   * (MEDIA::CanByPath()). While its library is scanned, only play state, user ratings and listings.
   */
  bool Can(const CFileItem& item, MEDIA::Capability capability) const override;
  bool Stores(MEDIA::Capability capability) const override;
  //! \brief Marks the items of a TV show, a season or a movie set watched or unwatched at once.
  bool HandlesAsWhole(MEDIA::Capability capability, const MEDIA::MediaType& holder) const override;
  bool UpdateItem(const MEDIA::ItemReference& reference, const ItemChanges& changes) override;
  std::vector<std::string> GetArtTypes(const MEDIA::ItemReference& reference) override;
  //! \brief Browsed image files can be chosen, art types added, and fanart mirrored.
  ArtOptions GetArtOptions(const MEDIA::ItemReference& reference,
                           const std::string& artType) const override;
  /*!
   * \brief Lists the images to choose from (embedded, scraped and local) and the item's folders
   * to browse. A folder's id is its path.
   */
  bool GetArtChoices(const MEDIA::ItemReference& reference,
                     const std::string& artType,
                     const std::string& folder,
                     CFileItemList& choices) override;
  //! \brief Removes one of its videos from the video library; its files stay.
  /*!
   * \brief Refreshes a local video with the refresh of the video library, which asks the user its
   * own questions and announces its outcome: the video removed and added again under a new id. A
   * local artist or album is refreshed with its scraper and keeps its id.
   */
  bool RefreshItem(const MEDIA::ItemReference& reference) override;
  bool RemoveItem(const MEDIA::ItemReference& reference) override;

  bool List(const ListRequest& request, CFileItemList& items) override;
  //! \brief One of its items by its database id, as a listing by that id gives it, with the
  //! details asked for.
  std::shared_ptr<CFileItem> GetItem(const MEDIA::ItemReference& reference,
                                     const std::set<Detail>& details) override;
  //! \brief The file one of its items plays from, unaltered.
  std::vector<PlaybackOption> ResolveSource(const MEDIA::ItemReference& reference,
                                            const std::string& sourceId) override;
  std::optional<bool> HasContent(Content content) override;

  /*!
   * \brief The local library item \p item is: the databases name their items by their database
   * id, a movie listed as one of its other versions as a variant of it and an extra as an extra,
   * both by their file id (see AssetKeyOf()). Nullopt for an item of no local library, such as a plugin listing,
   * whatever database id it claims.
   */
  static std::optional<MEDIA::ItemReference> ReferenceOf(const CFileItem& item);

  /*!
   * \brief Marks \p item as the local library item it is (ReferenceOf()), with the items holding it:
   * the season and the show of an episode, the show of a season, the set of a movie, the album of a
   * song, and of what plays its source, its file. Leaves any other item as it is.
   */
  static void NameItem(CFileItem& item);

  /*!
   * \brief Makes \p item, an audio file without a reference, the library song of that file if the
   * music database has one, as when Kodi plays it from a playlist or by its path.
   */
  static void NameSongOfFile(CFileItem& item);

  /*!
   * \brief The database id of a local item, such as 123 for the movie with idMovie 123. Nullopt for
   * movie versions and extras, which have no table of their own (see AssetKeyOf()), and for items
   * of other backends.
   */
  static std::optional<int> IdOf(const MEDIA::ItemReference& reference);

  /*!
   * \brief The file id of a movie version or an extra, read from its reference id: 12 for the
   * version "variant:12" and for the extra "12". Nullopt for anything else.
   */
  static std::optional<int> AssetKeyOf(const MEDIA::ItemReference& reference);

  //! \brief The local database that keeps items of a type: music for artists, albums and songs.
  static std::string_view LibraryOf(MEDIA::TYPE type);

  /*!
   * \brief The database path that lists what a request asks for: the items of a type or their
   * groups, narrowed by the request's query.
   * \return nullopt if the databases have no such listing, for a request with a parent, or if the
   * query can't be written
   */
  static std::optional<std::string> PathOf(const ListRequest& request);

  /*!
   * \brief The database path listing a local item's children: a TV show's seasons, a season's
   * episodes, a set's movies, an artist's albums or an album's songs.
   * \return nullopt for an item of another kind, or of another backend
   */
  static std::optional<std::string> ChildrenPathOf(const CFileItem& item);

  /*!
   * \brief The total of a listing of the databases, which count the matches of a limited one.
   * \return nullopt if they gave none
   */
  static std::optional<int> TotalOf(const CFileItemList& listed);

  //! \brief Reports a change its database announced.
  void Report(const ANNOUNCEMENT::LibraryEvent& event);

private:
  void OnVideoLibraryEvent(const ANNOUNCEMENT::VideoLibraryEvent& event) override;
  void OnAudioLibraryEvent(const ANNOUNCEMENT::AudioLibraryEvent& event) override;

  //! Whether items of a type are kept in its database
  bool Keeps(MEDIA::TYPE type) const;
  //! Lists its items, before they are named
  bool ListOwn(const ListRequest& request, CFileItemList& items);
  bool StorePlayState(const MEDIA::ItemReference& reference, const ItemChanges& changes);
  //! Marks the items a holder holds at any depth watched or unwatched, in one transaction
  bool StoreHoldersPlayState(const MEDIA::ItemReference& holder, const ItemChanges& changes);
  bool StoreUserRating(MEDIA::TYPE type, int id, int rating) const;
  bool StoreArt(const MEDIA::ItemReference& reference,
                const std::map<std::string, ItemChanges::Art, std::less<>>& art);
  //! Lists the people credited on one of its items, each with its credit
  bool ListPeopleOf(const ListRequest& request, CFileItemList& items) const;
  //! Lists the items one of its people is credited on, each with its credit
  bool ListItemsOf(const ListRequest& request, CFileItemList& items) const;
  //! Lists a movie's extras: its video assets of the type extra
  bool ListExtras(const ListRequest& request, CFileItemList& items) const;
  //! Lists an artist's discography: its albums in the library and those only scraped
  bool ListDiscography(const ListRequest& request, CFileItemList& items) const;
  //! Lists videos by their ids with only the details asked for, which the database loads at once
  bool ListVideoDetailsOnly(const ListRequest& request, CFileItemList& items) const;
  //! Loads the details asked for of listed videos at once
  void LoadVideoListDetails(const std::set<Detail>& details, CFileItemList& items) const;
  //! Loads a video's details as the video database keeps them
  void LoadVideoDetails(const MEDIA::ItemReference& reference,
                        const std::set<Detail>& details,
                        CFileItem& item) const;
  //! Loads an artist's or an album's information, as backends give it with the item
  void LoadMusicDetails(const MEDIA::ItemReference& reference, CFileItem& item) const;
  //! The database id of an item, or of the movie a version or an extra is of
  std::optional<int> ItemIdOf(const MEDIA::ItemReference& reference) const;
  //! Lists movie versions (as variants, of type movie) or extras by their file ids
  bool ListAssets(MEDIA::TYPE type, const std::vector<int>& keys, CFileItemList& items) const;
  //! Lists the versions of movies that have more than one, each as a variant of its movie
  bool ListVariantsOf(const std::vector<int>& movies, CFileItemList& items) const;

  Database m_database;
  std::string m_id;
  std::weak_ptr<CLibraryChanges> m_changes;
  bool m_listening{false};
  //! Only the announcement thread touches these
  bool m_scanning{false};
  bool m_cleaning{false};
};

} // namespace KODI::LIBRARIES

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "library/ILibraryBackend.h"
#include "media/MediaType.h"

#include <optional>
#include <string>

class CFileItem;

namespace KODI::LIBRARIES
{

/*!
 * \brief A local database as a library backend: the video database, or the music database.
 */
class CDatabaseBackend : public ILibraryBackend
{
public:
  enum class Database
  {
    VIDEO,
    MUSIC,
  };

  explicit CDatabaseBackend(Database database);

  const std::string& GetId() const override;
  std::string GetName() const override;
  std::vector<std::string> GetContentTypes() const override;

  bool List(const ListRequest& request, CFileItemList& items) override;
  //! \brief None: its items are reached by their own paths.
  std::shared_ptr<CFileItem> GetItem(const MEDIA::ItemReference& reference,
                                     const std::set<Detail>& details) override;
  std::optional<bool> HasContent(Content content) override;
  std::optional<int> CountArtistsInRole(const std::string& role) override;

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

private:
  //! Whether items of a type are kept in its database
  bool Keeps(MEDIA::TYPE type) const;

  Database m_database;
  std::string m_id;
};

} // namespace KODI::LIBRARIES

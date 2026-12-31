/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "IDirectory.h"

#include <memory>
#include <string>
#include <string_view>

class CFileItem;

namespace KODI::LIBRARIES
{
class CMediaPath;
class ILibraryBackend;
struct Kind;
struct ListRequest;
} // namespace KODI::LIBRARIES

namespace XFILE
{
/*!
 * \brief media://, the libraries of the library backends.
 * \sa KODI::LIBRARIES::CMediaPath
 */
class CMediaDirectory : public IDirectory
{
public:
  bool GetDirectory(const CURL& url, CFileItemList& items) override;
  bool AllowAll() const override { return true; }
  /*!
   * \brief Asks the backend of a library item where to play it from, and sets the item's dynamic
   * path to that. Its path stays the identity path.
   */
  bool Resolve(CFileItem& item) const override;
  CacheType GetCacheType(const CURL& url) const override { return CacheType::NEVER; }

  /*!
   * \brief The library item a path names by its identity, such as that of a favourite, as its
   * backend gives it.
   * \return nullptr for another path, or an item its backend doesn't give
   */
  static std::shared_ptr<CFileItem> ItemOf(const std::string& path);

  /*!
   * \brief Names the backend instance on the item standing for it (KODI::MEDIA::PROPERTY_BACKEND)
   * and marks it unavailable if it is (KODI::MEDIA::PROPERTY_UNAVAILABLE).
   */
  static void SetBackend(CFileItem& item, const KODI::LIBRARIES::ILibraryBackend& backend);

  //! \brief The label of a section ("movies") or a section's node ("genres"); the name if unknown.
  static std::string LabelOf(std::string_view name);

  /*!
   * \brief Whether a listing shows each version of a movie as its own entry: for playable video
   * items when the "flatten versions" setting is on, as in the local library.
   */
  static bool ListsVariants(const KODI::LIBRARIES::ListRequest& request);

  /*!
   * \brief Gives an item its path as a listing of a node gives it to what it lists: a backend's
   * node, or a combined one. Values get the path below the node, nodes with an identity their
   * identity path; the local library's items keep their own paths.
   * \param listed what the listing lists
   * \return false for an item that can't have a path there, such as one without a reference
   */
  static bool SetListedPath(CFileItem& item,
                            const KODI::LIBRARIES::CMediaPath& node,
                            const KODI::LIBRARIES::Kind& listed);
};
} // namespace XFILE

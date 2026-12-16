/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "media/LibraryItemReference.h"
#include "utils/Artwork.h"

#include <string>
#include <vector>

class CFileItem;

namespace KODI::LIBRARIES
{

/*!
 * \brief A category of an item: a typed value, such as the genre "Drama", that can be identified by
 * something other than its text.
 */
struct Category
{
  //! A declared category type: "genre", "studio", "x-platform", ...
  std::string type;
  //! The value as the backend reported it
  std::string value;
  //! The backend's id of the value; empty if it has none
  std::string id;
  MEDIA::ExternalIds externalIds;
  //! Art of the value, such as a studio's logo
  ART::Artwork art;

  bool operator==(const Category&) const = default;
};

using Categories = std::vector<Category>;

//! \brief The categories of an item, as SetCategories() kept them.
Categories CategoriesOf(const CFileItem& item);

/*!
 * \brief Keeps the categories of an item. A type the item's content type doesn't carry is left out;
 * values of a type Kodi has a field of the item's tag for fill that field (genres, studios,
 * countries, the record label and moods), replacing what it held.
 */
void SetCategories(CFileItem& item, const Categories& categories);

} // namespace KODI::LIBRARIES

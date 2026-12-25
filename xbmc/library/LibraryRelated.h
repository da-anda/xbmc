/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <optional>
#include <string>
#include <string_view>

class CFileItem;
class CFileItemList;

namespace KODI::LIBRARIES
{

struct Relation;

//! \brief A declared type of related links.
struct RelatedTypeInfo
{
  std::string_view type;
  //! The name of a linked item's relation to the item, such as "Sequel"
  int label;
  //! Whether the linked item is an extra of the item
  bool owned;
};

//! \brief A related type Kodi declares; nullptr for any other.
const RelatedTypeInfo* FindRelatedType(std::string_view type);

//! \brief Whether an item has extras or related items, as its backend tells with every listing.
bool HasExtras(const CFileItem& item);
void SetHasExtras(CFileItem& item, bool hasExtras);
bool HasRelated(const CFileItem& item);
void SetHasRelated(CFileItem& item, bool hasRelated);

/*!
 * \brief The related type of an item listed as related to another, as its backend gave it; nullopt
 * for an item listed otherwise.
 */
std::optional<std::string> RelatedTypeOf(const CFileItem& item);

/*!
 * \brief Gives an item listed as related to another its related type and its position among the
 * extras, -1 for none.
 */
void SetRelatedType(CFileItem& item, const std::string& type, int position = -1);

/*!
 * \brief Keeps of a backend's answer the items of a relation: those of a declared type of it whose
 * own type fits (an extra or an extras folder for an owned type, any other for the others), and,
 * of the others, items nobody resolves that are marked unavailable (MEDIA::PROPERTY_UNAVAILABLE).
 * Extras are ordered by their position, those without one last. Each kept item shows its related type as
 * its second label.
 */
void KeepRelated(CFileItemList& items, const Relation& relation);

} // namespace KODI::LIBRARIES

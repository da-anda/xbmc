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
#include <vector>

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

//! \brief The kinds of an item's links a relation filter can name, besides holder and related types.
namespace RELATIONS
{
constexpr std::string_view VARIANTS{"variants"};
constexpr std::string_view EXTRAS{"extras"};
constexpr std::string_view RELATED{"related"};
} // namespace RELATIONS

//! \brief The relation an item is listed for in the relations of another, such as "set" or "sequel".
std::optional<std::string> RelationOf(const CFileItem& item);
void SetRelation(CFileItem& item, const std::string& relation);

/*!
 * \brief Whether an item has relations of \p filter, from what it carries, without asking its
 * backend: a holder type, such as "set", from its holders; "variants", "extras" and "related"
 * from its hints; a declared related type, such as "sequel", as whether it has extras or related
 * items at all, as only their listing tells their types. Any relation if \p filter is empty.
 */
bool HasRelations(const CFileItem& item, const std::vector<std::string>& filter = {});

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

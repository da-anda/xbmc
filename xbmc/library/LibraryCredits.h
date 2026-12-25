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

class CFileItem;

namespace KODI::LIBRARIES
{

struct ListRequest;

/*!
 * \brief The person link a node of a listing between people and items comes with: what the person
 * did on the item.
 */
struct Credit
{
  //! Such as "actor", "director" or "Composer", as the backend names it; compared without case
  std::string role;
  //! The link's own text, such as the character an actor plays; empty for none
  std::string label;
  //! Such as the order of the cast; -1 for none
  int position{-1};

  bool operator==(const Credit&) const = default;
};

/*!
 * \brief Whether a request lists between people and items: the people credited on an item, or the
 * items a person is credited on. Each listed node comes with its person link.
 */
bool ListsCredits(const ListRequest& request);

//! \brief The role a listing between people and items is narrowed to; empty for any.
std::string RequestedRoleOf(const ListRequest& request);

//! \brief The credit a node of a listing between people and items came with; nullopt for any other.
std::optional<Credit> CreditOf(const CFileItem& item);

/*!
 * \brief Sets the credit of a node of a listing between people and items. Kept in a list item
 * property, so it stays with copies of the item.
 */
void SetCredit(CFileItem& item, const Credit& credit);

} // namespace KODI::LIBRARIES

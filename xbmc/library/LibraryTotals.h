/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <optional>

class CGUIListItem;

namespace KODI::LIBRARIES
{

struct ListRequest;

/*!
 * \brief The total of a listing, the number of items its request matches without page or limit,
 * or of a value, the total of the listing it leads to; nullopt where it isn't known.
 */
std::optional<int> TotalOf(const CGUIListItem& listingOrValue);
void SetTotal(CGUIListItem& listingOrValue, int total);
void ClearTotal(CGUIListItem& listingOrValue);

//! \brief Whether a request lists a page or up to a limit, so its total isn't what it lists.
bool IsLimited(const ListRequest& request);

/*!
 * \brief Adds the totals of a value merged from several items, keeping \p into's total only while
 * every merged item has one.
 */
void AddTotal(CGUIListItem& into, const CGUIListItem& merged);

} // namespace KODI::LIBRARIES

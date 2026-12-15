/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "LibraryTotals.h"

#include "guilib/GUIListItem.h"
#include "library/LibraryNode.h"
#include "media/LibraryQuery.h"
#include "utils/Variant.h"

namespace KODI::LIBRARIES
{
namespace
{
constexpr char PROPERTY_TOTAL[] = "library.total";
} // namespace

std::optional<int> TotalOf(const CGUIListItem& listingOrValue)
{
  if (!listingOrValue.HasProperty(PROPERTY_TOTAL))
    return std::nullopt;
  return listingOrValue.GetProperty(PROPERTY_TOTAL).asInteger32();
}

void SetTotal(CGUIListItem& listingOrValue, int total)
{
  listingOrValue.SetProperty(PROPERTY_TOTAL, total);
}

void ClearTotal(CGUIListItem& listingOrValue)
{
  listingOrValue.ClearProperty(PROPERTY_TOTAL);
}

bool IsLimited(const ListRequest& request)
{
  return request.sorting.limitStart > 0 || request.sorting.limitEnd >= 0 ||
         (request.query && request.query->GetLimit() > 0);
}

void AddTotal(CGUIListItem& into, const CGUIListItem& merged)
{
  const std::optional<int> total{TotalOf(into)};
  const std::optional<int> more{TotalOf(merged)};
  if (total && more)
    SetTotal(into, *total + *more);
  else
    ClearTotal(into);
}

} // namespace KODI::LIBRARIES

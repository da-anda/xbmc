/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "LibraryCredits.h"

#include "FileItem.h"
#include "library/LibraryNode.h"
#include "utils/Variant.h"

namespace KODI::LIBRARIES
{
namespace
{
constexpr char PROPERTY_CREDIT[] = "library.credit";
} // namespace

bool ListsCredits(const ListRequest& request)
{
  if (!request.parent)
    return false;
  const Facet parent{request.parent->kind.facet};
  // An item's people, or a person's items
  return (request.kind.facet == Facet::PERSON && parent == Facet::NONE) ||
         (request.kind.facet == Facet::NONE && parent == Facet::PERSON);
}

std::string RequestedRoleOf(const ListRequest& request)
{
  if (!ListsCredits(request))
    return {};
  return request.kind.facet == Facet::PERSON ? request.kind.subtype : request.parent->kind.subtype;
}

std::optional<Credit> CreditOf(const CFileItem& item)
{
  if (!item.HasProperty(PROPERTY_CREDIT))
    return std::nullopt;
  const CVariant& property{item.GetProperty(PROPERTY_CREDIT)};
  return Credit{property["role"].asString(), property["label"].asString(),
                static_cast<int>(property["position"].asInteger(-1))};
}

void SetCredit(CFileItem& item, const Credit& credit)
{
  CVariant property{CVariant::VariantTypeObject};
  property["role"] = credit.role;
  property["label"] = credit.label;
  property["position"] = credit.position;
  item.SetProperty(PROPERTY_CREDIT, property);
}

} // namespace KODI::LIBRARIES

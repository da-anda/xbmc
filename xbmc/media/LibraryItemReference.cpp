/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "LibraryItemReference.h"

#include "FileItem.h"
#include "library/DatabaseBackend.h"
#include "utils/Variant.h"


namespace KODI::MEDIA
{
namespace
{
constexpr char PROPERTY_TYPE[] = "library.type";
constexpr char PROPERTY_ID[] = "library.id";
constexpr char PROPERTY_EXTERNAL_IDS[] = "library.externalids";
constexpr char PROPERTY_HOLDERS[] = "library.holders";
} // namespace

std::optional<ItemReference> ReferenceOf(const CFileItem& item)
{
  if (item.HasProperty(PROPERTY_BACKEND))
  {
    ItemReference reference{item.GetProperty(PROPERTY_BACKEND).asString(),
                            MediaType::Of(item.GetProperty(PROPERTY_TYPE).asString()),
                            item.GetProperty(PROPERTY_ID).asString()};
    if (!reference.backend.empty() && !reference.id.empty())
      return reference;
  }

  return LIBRARIES::CDatabaseBackend::ReferenceOf(item);
}

void SetReference(CFileItem& item, const ItemReference& reference)
{
  item.SetProperty(PROPERTY_BACKEND, reference.backend);
  item.SetProperty(PROPERTY_TYPE, NameOf(reference.type));
  item.SetProperty(PROPERTY_ID, reference.id);
}

std::vector<ItemReference> HoldersOf(const CFileItem& item)
{
  std::vector<ItemReference> holders;
  const CVariant& property{item.GetProperty(PROPERTY_HOLDERS)};
  for (auto it = property.begin_array(); it != property.end_array(); ++it)
    holders.push_back({(*it)["backend"].asString(), MediaType::Of((*it)["type"].asString()),
                       (*it)["id"].asString()});
  return holders;
}

void SetHolders(CFileItem& item, const std::vector<ItemReference>& holders)
{
  if (holders.empty())
  {
    item.ClearProperty(PROPERTY_HOLDERS);
    return;
  }
  CVariant property{CVariant::VariantTypeArray};
  for (const ItemReference& holder : holders)
  {
    CVariant entry{CVariant::VariantTypeObject};
    entry["backend"] = holder.backend;
    entry["type"] = NameOf(holder.type);
    entry["id"] = holder.id;
    property.push_back(entry);
  }
  item.SetProperty(PROPERTY_HOLDERS, property);
}

ExternalIds ExternalIdsOf(const CFileItem& item)
{
  ExternalIds ids;
  const CVariant& property{item.GetProperty(PROPERTY_EXTERNAL_IDS)};
  for (auto it = property.begin_map(); it != property.end_map(); ++it)
    ids.emplace(it->first, it->second.asString());
  return ids;
}

void SetExternalIds(CFileItem& item, const ExternalIds& ids)
{
  if (ids.empty())
  {
    item.ClearProperty(PROPERTY_EXTERNAL_IDS);
    return;
  }
  CVariant property{CVariant::VariantTypeObject};
  for (const auto& [name, id] : ids)
    property[name] = id;
  item.SetProperty(PROPERTY_EXTERNAL_IDS, property);
}

} // namespace KODI::MEDIA

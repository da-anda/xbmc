/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "LibraryRelated.h"

#include "FileItem.h"
#include "FileItemList.h"
#include "ServiceBroker.h"
#include "library/LibraryNode.h"
#include "library/LibraryVariants.h"
#include "media/LibraryItemReference.h"
#include "media/MediaType.h"
#include "resources/LocalizeStrings.h"
#include "resources/ResourcesComponent.h"
#include "utils/Variant.h"
#include "utils/log.h"

#include <algorithm>
#include <array>
#include <memory>
#include <vector>

namespace KODI::LIBRARIES
{
namespace
{
constexpr char PROPERTY_HAS_EXTRAS[] = "library.hasextras";
constexpr char PROPERTY_HAS_RELATED[] = "library.hasrelated";
constexpr char PROPERTY_RELATED_TYPE[] = "library.related.type";
constexpr char PROPERTY_RELATED_POSITION[] = "library.related.position";
constexpr char PROPERTY_RELATION[] = "library.relation";

//! Kodi's related types, until they move into the system type add-on. Each end of a link has its
//! own type, such as sequel and prequel: a backend names a link from the item it is asked for.
constexpr std::array<RelatedTypeInfo, 9> RELATED_TYPES{{
    {RELATED::EXTRA, 40874, true}, // Extra
    {RELATED::TRAILER, 20410, true}, // Trailer
    {"sequel", 40875, false}, // Sequel
    {"prequel", 40876, false}, // Prequel
    {"soundtrack", 40877, false}, // Soundtrack
    {"soundtrackof", 40878, false}, // Soundtrack of
    {"spinoff", 40879, false}, // Spin-off
    {"spunofffrom", 40880, false}, // Spin-off of
    {RELATED::DISCOGRAPHY, 21888, false}, // Discography
}};

void SetFlag(CFileItem& item, const char* property, bool set)
{
  if (set)
    item.SetProperty(property, true);
  else
    item.ClearProperty(property);
}

int PositionOf(const CFileItem& item)
{
  return item.HasProperty(PROPERTY_RELATED_POSITION)
             ? item.GetProperty(PROPERTY_RELATED_POSITION).asInteger32(-1)
             : -1;
}

bool IsExtra(MEDIA::TYPE type)
{
  return type == MEDIA::TYPE::EXTRA || type == MEDIA::TYPE::EXTRA_FOLDER;
}
} // namespace

const RelatedTypeInfo* FindRelatedType(std::string_view type)
{
  const auto it{std::ranges::find(RELATED_TYPES, type, &RelatedTypeInfo::type)};
  return it != RELATED_TYPES.end() ? &*it : nullptr;
}

std::optional<std::string> RelationOf(const CFileItem& item)
{
  if (!item.HasProperty(PROPERTY_RELATION))
    return std::nullopt;
  return item.GetProperty(PROPERTY_RELATION).asString();
}

void SetRelation(CFileItem& item, const std::string& relation)
{
  item.SetProperty(PROPERTY_RELATION, relation);
}

bool HasRelations(const CFileItem& item, const std::vector<std::string>& filter /* = {} */)
{
  const std::vector<MEDIA::ItemReference> holders{MEDIA::HoldersOf(item)};
  if (filter.empty())
    return !holders.empty() || HasVariants(item) || HasExtras(item) || HasRelated(item);

  return std::ranges::any_of(filter,
                             [&item, &holders](std::string_view relation)
                             {
                               if (relation == RELATIONS::VARIANTS)
                                 return HasVariants(item);
                               if (relation == RELATIONS::EXTRAS)
                                 return HasExtras(item);
                               if (relation == RELATIONS::RELATED)
                                 return HasRelated(item);
                               if (const RelatedTypeInfo* type{FindRelatedType(relation)})
                                 return type->owned ? HasExtras(item) : HasRelated(item);
                               return std::ranges::any_of(
                                   holders, [relation](const MEDIA::ItemReference& holder)
                                   { return MEDIA::NameOf(holder.type) == relation; });
                             });
}

bool HasExtras(const CFileItem& item)
{
  return item.GetProperty(PROPERTY_HAS_EXTRAS).asBoolean();
}

void SetHasExtras(CFileItem& item, bool hasExtras)
{
  SetFlag(item, PROPERTY_HAS_EXTRAS, hasExtras);
}

bool HasRelated(const CFileItem& item)
{
  return item.GetProperty(PROPERTY_HAS_RELATED).asBoolean();
}

void SetHasRelated(CFileItem& item, bool hasRelated)
{
  SetFlag(item, PROPERTY_HAS_RELATED, hasRelated);
}

std::optional<std::string> RelatedTypeOf(const CFileItem& item)
{
  if (!item.HasProperty(PROPERTY_RELATED_TYPE))
    return std::nullopt;
  return item.GetProperty(PROPERTY_RELATED_TYPE).asString();
}

void SetRelatedType(CFileItem& item, const std::string& type, int position)
{
  item.SetProperty(PROPERTY_RELATED_TYPE, type);
  if (position >= 0)
    item.SetProperty(PROPERTY_RELATED_POSITION, position);
  else
    item.ClearProperty(PROPERTY_RELATED_POSITION);
}

void KeepRelated(CFileItemList& items, const Relation& relation)
{
  std::vector<std::shared_ptr<CFileItem>> kept;
  for (const auto& item : items)
  {
    const std::optional<std::string> type{RelatedTypeOf(*item)};
    const RelatedTypeInfo* info{type ? FindRelatedType(*type) : nullptr};
    const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(*item)};
    // An item nobody resolves, such as an album in no library, is kept if it is marked unavailable
    const bool fits{reference ? IsExtra(reference->type) == relation.owned
                              : !relation.owned &&
                                    item->GetProperty(MEDIA::PROPERTY_UNAVAILABLE).asBoolean()};
    if (!info || info->owned != relation.owned ||
        (!relation.type.empty() && *type != relation.type) || !fits)
    {
      CLog::LogF(LOGDEBUG, "{} listed as {} isn't one of the item's {}, left out", item->GetLabel(),
                 type.value_or(""), relation.owned ? "extras" : "related items");
      continue;
    }
    item->SetLabel2(CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(info->label));
    kept.push_back(item);
  }
  if (relation.owned)
    std::ranges::stable_sort(kept,
                             [](const auto& a, const auto& b)
                             {
                               const int first{PositionOf(*a)};
                               const int second{PositionOf(*b)};
                               return first >= 0 && (second < 0 || first < second);
                             });
  items.ClearItems();
  for (const auto& item : kept)
    items.Add(item);
}

} // namespace KODI::LIBRARIES

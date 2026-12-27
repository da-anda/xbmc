/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "LibraryVariants.h"

#include "FileItem.h"
#include "FileItemList.h"
#include "library/MediaPath.h"
#include "media/LibraryItemReference.h"
#include "utils/StringUtils.h"
#include "utils/Variant.h"
#include "video/VideoInfoTag.h"
#include "video/VideoManagerTypes.h"

#include <memory>
#include <vector>

namespace KODI::LIBRARIES
{
namespace
{
constexpr char PROPERTY_HAS_VARIANTS[] = "library.hasvariants";
constexpr char PROPERTY_VARIANT_OF[] = "library.variantof";
constexpr char PROPERTY_LABELS[] = "library.variantlabels";
constexpr char PROPERTY_DEFAULT[] = "library.defaultvariant";
//! The labels as shown, where a listing shows other than all of them
constexpr char PROPERTY_SHOWN[] = "library.variantlabelsshown";

//! The labels of the types the variant's content type declares, in its order, but \p except
std::string JoinedLabels(const CFileItem& variant, std::string_view except)
{
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(variant)};
  const VariantLabels labels{LabelsOf(variant)};
  std::vector<std::string> shown;
  for (const std::string_view type : CMediaPath::SubtypesOf(
           reference ? CMediaPath::SectionOf(reference->type) : "", Facet::VARIANT))
  {
    if (const auto label{labels.find(type)}; type != except && label != labels.end())
      shown.push_back(label->second);
  }
  return StringUtils::Join(shown, " · ");
}

/*!
 * \brief A video variant's values, with its item's where the variant has none. Its play state is
 * its own, even when it has none.
 * \todo Generic with the library model's records, for every media type.
 */
void FillVideoOf(CFileItem& result, const CFileItem& variant)
{
  if (!result.HasVideoInfoTag() || !variant.HasVideoInfoTag())
    return;
  CVideoInfoTag& tag{*result.GetVideoInfoTag()};
  CVideoInfoTag own{*variant.GetVideoInfoTag()};
  tag.Merge(own);
  tag.SetPlayCount(own.GetPlayCount());
  tag.m_lastPlayed = own.m_lastPlayed;
  tag.SetResumePoint(own.GetResumePoint());
  // A variant with its own file (as local versions are) keeps its version info
  if (!own.m_strFileNameAndPath.empty())
  {
    tag.GetAssetInfo() = own.GetAssetInfo();
    tag.SetIsDefaultVideoVersion(own.IsDefaultVideoVersion());
    result.SetDynPath(own.m_strFileNameAndPath);
  }
  result.SetOverlayImage(own.GetPlayCount() > 0 ? CGUIListItem::ICON_OVERLAY_WATCHED
                                                : CGUIListItem::ICON_OVERLAY_UNWATCHED);
}
} // namespace

std::shared_ptr<CFileItem> CompleteVariant(const CFileItem& item, const CFileItem& variant)
{
  auto result{std::make_shared<CFileItem>(item)};
  if (!variant.GetLabel().empty())
    result->SetLabel(variant.GetLabel());
  // The reference, the source, the labels and the mark of the variant
  result->AppendProperties(variant);
  SetHasVariants(*result, false);
  for (const auto& [type, url] : variant.GetArt())
    result->SetArt(type, url);
  if (!variant.GetMimeType().empty())
    result->SetMimeType(variant.GetMimeType());
  FillVideoOf(*result, variant);
  return result;
}

bool HasVariants(const CFileItem& item)
{
  return item.GetProperty(PROPERTY_HAS_VARIANTS).asBoolean();
}

void SetHasVariants(CFileItem& item, bool hasVariants)
{
  if (hasVariants)
    item.SetProperty(PROPERTY_HAS_VARIANTS, true);
  else
    item.ClearProperty(PROPERTY_HAS_VARIANTS);
}

std::optional<std::string> VariantOf(const CFileItem& item)
{
  // Variants are one level deep: an item with variants of its own is no variant
  if (!item.HasProperty(PROPERTY_VARIANT_OF) || HasVariants(item))
    return std::nullopt;
  return item.GetProperty(PROPERTY_VARIANT_OF).asString();
}

void SetVariantOf(CFileItem& variant, const std::string& itemId)
{
  variant.SetProperty(PROPERTY_VARIANT_OF, itemId);
}

std::optional<MEDIA::ItemReference> ItemWithVariantsOf(const CFileItem& item)
{
  std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  if (const std::optional<std::string> of{VariantOf(item)}; reference && of)
    reference->id = *of;
  return reference;
}

VariantLabels LabelsOf(const CFileItem& variant)
{
  VariantLabels labels;
  const CVariant& property{variant.GetProperty(PROPERTY_LABELS)};
  for (auto it = property.begin_map(); it != property.end_map(); ++it)
    labels.emplace(it->first, it->second.asString());
  return labels;
}

void SetLabels(CFileItem& variant, const VariantLabels& labels)
{
  CVariant property{CVariant::VariantTypeObject};
  for (const auto& [type, label] : labels)
  {
    if (!type.empty() && !label.empty())
      property[type] = label;
  }
  variant.SetProperty(PROPERTY_LABELS, property);
}

bool IsDefaultVariant(const CFileItem& variant)
{
  return variant.GetProperty(PROPERTY_DEFAULT).asBoolean();
}

void SetDefaultVariant(CFileItem& variant, bool isDefault)
{
  variant.SetProperty(PROPERTY_DEFAULT, isDefault);
}

void ListVariantsInPlace(CFileItemList& items)
{
  std::map<std::string, std::vector<std::shared_ptr<CFileItem>>, std::less<>> variantsOf;
  for (const auto& item : items)
  {
    if (const std::optional<std::string> of{VariantOf(*item)})
      variantsOf[*of].push_back(item);
  }
  if (variantsOf.empty())
    return;

  std::vector<std::shared_ptr<CFileItem>> listed;
  for (const auto& item : items)
  {
    // A variant whose item isn't in the answer is left out with it
    if (VariantOf(*item))
      continue;
    const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(*item)};
    const auto variants{reference ? variantsOf.find(reference->id) : variantsOf.end()};
    if (variants == variantsOf.end())
    {
      listed.push_back(item);
      continue;
    }
    for (const auto& variant : variants->second)
      listed.push_back(CompleteVariant(*item, *variant));
  }
  items.ClearItems();
  for (const auto& item : listed)
    items.Add(item);
}

void KeepVariantsLabelled(CFileItemList& items, std::string_view type, std::string_view label)
{
  std::vector<std::shared_ptr<CFileItem>> kept;
  for (const auto& item : items)
  {
    if (!VariantOf(*item))
      continue;
    const VariantLabels labels{LabelsOf(*item)};
    if (const auto it{labels.find(type)}; it != labels.end() && it->second == label)
      kept.push_back(item);
  }
  items.ClearItems();
  for (const auto& item : kept)
    items.Add(item);
}

std::string ShownLabelsOf(const CFileItem& variant)
{
  if (variant.HasProperty(PROPERTY_SHOWN))
    return variant.GetProperty(PROPERTY_SHOWN).asString();
  return JoinedLabels(variant, {});
}

void ShowLabelsWithout(CFileItem& variant, std::string_view type)
{
  variant.SetProperty(PROPERTY_SHOWN, JoinedLabels(variant, type));
  ShowVariantData(variant);
}

void ShowVariantData(CFileItem& item)
{
  // Skins read it from the video tag; other media types show it once their skins do
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  const std::string_view section{reference ? CMediaPath::SectionOf(reference->type) : ""};
  if (CMediaPath::GroupOf(section) != MediaGroup::VIDEO)
    return;
  CVideoInfoTag& tag{*item.GetVideoInfoTag()};
  tag.SetHasVideoVersions(HasVariants(item));
  if (!VariantOf(item) && !item.HasProperty(PROPERTY_LABELS))
    return;

  const bool isDefault{IsDefaultVariant(item)};
  tag.GetAssetInfo().SetTitle(ShownLabelsOf(item));
  tag.GetAssetInfo().SetType(VideoAssetType::VERSION);
  tag.GetAssetInfo().SetId(isDefault ? VIDEO_VERSION_ID_DEFAULT : -1);
  tag.SetIsDefaultVideoVersion(isDefault);
}

} // namespace KODI::LIBRARIES

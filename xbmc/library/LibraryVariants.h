/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "media/LibraryItemReference.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class CFileItem;
class CFileItemList;

namespace KODI::LIBRARIES
{

//! \brief The labels of a variant by type, such as {"edition": "Director's Cut"}.
using VariantLabels = std::map<std::string, std::string, std::less<>>;

//! \brief Whether an item has variants, as its backend tells with every listing.
bool HasVariants(const CFileItem& item);
void SetHasVariants(CFileItem& item, bool hasVariants);

/*!
 * \brief The id of the item a variant is of, as its backend gave it after the item in an answer
 * asking for the variants detail; nullopt for anything else, also for an item that has variants of
 * its own.
 */
std::optional<std::string> VariantOf(const CFileItem& item);
void SetVariantOf(CFileItem& variant, const std::string& itemId);

/*!
 * \brief The item to list variants for: the movie for a variant, otherwise the item itself.
 */
std::optional<MEDIA::ItemReference> ItemWithVariantsOf(const CFileItem& item);

//! \brief The labels of a variant by type, as its backend gave them.
VariantLabels LabelsOf(const CFileItem& variant);
void SetLabels(CFileItem& variant, const VariantLabels& labels);

//! \brief Whether a variant is the one its item plays.
bool IsDefaultVariant(const CFileItem& variant);
void SetDefaultVariant(CFileItem& variant, bool isDefault);

/*!
 * \brief A variant as Kodi shows it: what its backend gave for it, with its item's values where it
 * left them out. Its play state is its own.
 */
std::shared_ptr<CFileItem> CompleteVariant(const CFileItem& item, const CFileItem& variant);

/*!
 * \brief Lists the variants of a backend's answer in place of their item, each completed by its
 * item (CompleteVariant()). Items without variants stay as they are.
 */
void ListVariantsInPlace(CFileItemList& items);

/*!
 * \brief Shows on an item the progress of its variants as one. Variants with the same edition label
 * are one edition; those without one are one edition together. The item is watched when every
 * edition is, and an edition is watched when any of its variants is. It resumes the variant in
 * progress that was played last. Like a set, it tells how many editions there are, how many are
 * watched and how many variants are in progress.
 */
void ShowProgressOfVariants(CFileItem& item,
                            const std::vector<std::shared_ptr<CFileItem>>& variants);

/*!
 * \brief Keeps of a listing the variants with a label of a type, such as the edition
 * "Director's Cut"; the items and other variants are left out.
 */
void KeepVariantsLabelled(CFileItemList& items, std::string_view type, std::string_view label);

/*!
 * \brief A variant's labels of the types its content type declares, joined in declared order, such
 * as "Director's Cut · Blu-ray Remux", as it is shown; empty if it has none.
 */
std::string ShownLabelsOf(const CFileItem& variant);

/*!
 * \brief Shows a variant's labels without the label of a type, such as in the listing of an
 * edition, which every variant listed there has: "Blu-ray Remux" for "Director's Cut · Blu-ray
 * Remux".
 */
void ShowLabelsWithout(CFileItem& variant, std::string_view type);

/*!
 * \brief Shows an item's variant data where skins read it: for videos, whether it has variants,
 * and of a variant its labels of the types its content type declares, joined in declared order,
 * and whether it is the default.
 */
void ShowVariantData(CFileItem& item);

} // namespace KODI::LIBRARIES

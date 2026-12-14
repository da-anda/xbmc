/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <memory>
#include <string>

class CFileItem;
class CFileItemList;

namespace KODI::UTILS
{

/*!
 * \brief An "All ..." item, such as "All seasons": a folder listing \p path that isn't queued. Its
 * label stays as it is, whatever the listing is sorted by.
 */
std::shared_ptr<CFileItem> CreateAllItem(const std::string& label, const std::string& path);

/*!
 * \brief Adds an "All ..." item, such as "All seasons", to a listing. It sorts above or below the
 * listed items, and is added at the front, after the parent folder item, or at the end, so it is
 * in place in a listing that isn't sorted, too.
 * \param items The listing
 * \param item The "All ..." item
 * \param onBottom Whether it goes below the listed items
 */
void AddAllItem(CFileItemList& items, const std::shared_ptr<CFileItem>& item, bool onBottom);

} // namespace KODI::UTILS

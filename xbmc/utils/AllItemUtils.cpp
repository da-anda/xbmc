/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "AllItemUtils.h"

#include "FileItem.h"
#include "FileItemList.h"

namespace KODI::UTILS
{

std::shared_ptr<CFileItem> CreateAllItem(const std::string& label, const std::string& path)
{
  auto item{std::make_shared<CFileItem>(label)};
  item->SetPath(path);
  item->SetFolder(true);
  item->SetCanQueue(false);
  item->SetLabelPreformatted(true);
  return item;
}

void AddAllItem(CFileItemList& items, const std::shared_ptr<CFileItem>& item, bool onBottom)
{
  item->SetSpecialSort(onBottom ? SortSpecial::BOTTOM : SortSpecial::TOP);
  if (onBottom)
    items.Add(item);
  else
    items.AddFront(item, (items.Size() > 0 && items[0]->IsParentFolder()) ? 1 : 0);
}

} // namespace KODI::UTILS

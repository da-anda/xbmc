/*
 *  Copyright (C) 2027 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "ItemFolder.h"

#include "FileItem.h"
#include "library/MediaPath.h"
#include "media/LibraryItemReference.h"
#include "utils/ItemProperties.h"
#include "utils/URIUtils.h"
#include "utils/Variant.h"

#include <optional>

namespace KODI::MEDIA
{
std::string FolderOf(const CFileItem& item)
{
  if (std::string listing{item.GetProperty(ITEM::PROPERTY::PARENT_PATH).asString()};
      !listing.empty())
    return listing;

  using LIBRARIES::CMediaPath;
  const std::optional<CMediaPath> path{CMediaPath::Parse(item.GetPath())};
  if (path && path->GetLevel() == CMediaPath::Level::ITEM)
  {
    if (const std::optional<ItemReference> reference{ReferenceOf(item)})
    {
      if (std::string holder{CMediaPath::HolderPathOf(*reference, HoldersOf(item))};
          !holder.empty())
        return holder;
    }
    // A section would hold far more than the item's siblings
    const std::optional<CMediaPath> parent{path->Parent()};
    return parent && parent->GetLevel() == CMediaPath::Level::NODE ? parent->ToString()
                                                                   : std::string{};
  }

  std::string parent;
  URIUtils::GetParentPath(item.GetPath(), parent);
  return parent;
}
} // namespace KODI::MEDIA

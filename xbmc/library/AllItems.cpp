/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "AllItems.h"

#include "FileItemList.h"
#include "library/MediaPath.h"
#include "media/LibraryItemReference.h"
#include "utils/ContentNames.h"

#include <array>
#include <string_view>

namespace KODI::LIBRARIES
{
namespace
{
struct Row
{
  MEDIA::TYPE node;
  //! The content of the listing of its children
  std::string_view children;
  MEDIA::TYPE within;
  int label;
  MEDIA::MediaSection section;
};

// clang-format off
constexpr std::array ROWS{
  Row{MEDIA::TYPE::TV_SHOW, MEDIA::CONTENT::SEASONS, MEDIA::TYPE::EPISODE, 20366, // All seasons
      MEDIA::MediaSection::VIDEO},
  Row{MEDIA::TYPE::PERSON, MEDIA::CONTENT::ALBUMS, MEDIA::TYPE::SONG, 15102, // All albums
      MEDIA::MediaSection::MUSIC},
};
// clang-format on
} // namespace

std::optional<AllItem> AllItemOf(const CFileItemList& children)
{
  const std::optional<MEDIA::ItemReference> node{MEDIA::ReferenceOf(children)};
  if (!node || node->IsLocal())
    return std::nullopt;
  for (const Row& row : ROWS)
  {
    if (node->type == row.node && children.GetContent() == row.children)
      return AllItem{CMediaPath::WithinPath(*node, row.within), row.within, row.label, row.section};
  }
  return std::nullopt;
}

} // namespace KODI::LIBRARIES

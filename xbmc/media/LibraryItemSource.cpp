/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "LibraryItemSource.h"

#include "FileItem.h"
#include "utils/Variant.h"

#include <algorithm>
#include <array>
#include <utility>

namespace KODI::MEDIA
{
namespace
{
constexpr char PROPERTY_ID[] = "library.source.id";
constexpr char PROPERTY_KIND[] = "library.source.kind";
constexpr char PROPERTY_MIME_TYPE[] = "library.source.mimetype";

constexpr std::array<std::pair<SourceKind, std::string_view>, 4> KIND_NAMES{{
    {SourceKind::FILE, "file"},
    {SourceKind::DISC_IMAGE, "discimage"},
    {SourceKind::DISC_FOLDER, "discfolder"},
    {SourceKind::STREAM, "stream"},
}};
} // namespace

std::string_view NameOf(SourceKind kind)
{
  return std::ranges::find(KIND_NAMES, kind, &std::pair<SourceKind, std::string_view>::first)
      ->second;
}

std::optional<SourceKind> SourceKindFromName(std::string_view name)
{
  const auto it{
      std::ranges::find(KIND_NAMES, name, &std::pair<SourceKind, std::string_view>::second)};
  return it != KIND_NAMES.end() ? std::optional{it->first} : std::nullopt;
}

std::optional<ItemSource> SourceOf(const CFileItem& item)
{
  const std::string id{item.GetProperty(PROPERTY_ID).asString()};
  if (id.empty())
    return std::nullopt;
  return ItemSource{
      id, SourceKindFromName(item.GetProperty(PROPERTY_KIND).asString()).value_or(SourceKind::FILE),
      item.GetProperty(PROPERTY_MIME_TYPE).asString()};
}

void SetSource(CFileItem& item, const ItemSource& source)
{
  item.SetProperty(PROPERTY_ID, source.id);
  item.SetProperty(PROPERTY_KIND, std::string{NameOf(source.kind)});
  item.SetProperty(PROPERTY_MIME_TYPE, source.mimeType);
}

} // namespace KODI::MEDIA

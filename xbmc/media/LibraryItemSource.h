/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <optional>
#include <string>
#include <string_view>

class CFileItem;

namespace KODI::MEDIA
{

//! \brief What a source of a library item is.
enum class SourceKind
{
  FILE,
  DISC_IMAGE,
  DISC_FOLDER,
  STREAM,
};

//! \brief The name of a source kind: "file", "discimage", "discfolder" or "stream".
std::string_view NameOf(SourceKind kind);

//! \brief The source kind of a name; nullopt for a name Kodi doesn't know.
std::optional<SourceKind> SourceKindFromName(std::string_view name);

/*!
 * \brief Where a library item of a backend is played from, as its backend lists it. The URL isn't
 * part of it: the backend gives that when playback starts.
 */
struct ItemSource
{
  //! The backend's id of the source, which it is asked to resolve by
  std::string id;
  SourceKind kind{SourceKind::FILE};
  //! Empty if the backend didn't name one
  std::string mimeType;

  bool operator==(const ItemSource&) const = default;
};

//! \brief The source \p item is played from; nullopt if its backend listed none.
std::optional<ItemSource> SourceOf(const CFileItem& item);

/*!
 * \brief Sets the source \p item is played from. Kept in list item properties, so it stays with
 * copies of the item.
 */
void SetSource(CFileItem& item, const ItemSource& source);

} // namespace KODI::MEDIA

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <string_view>

class CFileItem;

namespace KODI::LIBRARIES
{
struct ListRequest;

/*!
 * \brief Shows an item of a backend's listing as the local library shows its items of that kind,
 * which the windows, dialogs and skins go by: people of music as artists, people of videos as the
 * video library's people of their role, albums with the album cover as icon, and the variant data
 * of an item.
 * \todo The decorators of the items of library listings, with the library model's records.
 */
void ShowAsLocalLibrary(CFileItem& item, const ListRequest& request);

/*!
 * \brief Shows a person of a backend as the music library shows an artist: an item of its own with
 * a music tag of the type artist, the artist icon, and no video tag, which skins would read
 * first. Its reference stays that of the person.
 */
void ShowAsArtist(CFileItem& person);

/*!
 * \brief Shows a person of a backend as the video library shows its people of a role: its video tag
 * of the role's type (actor, director, writer), a person of any role as an actor, as the video
 * library lists its cast, an artist of music videos as the actor the video library lists it as,
 * shown as an artist, its icon, and its total as its appearances.
 */
void ShowAsVideoPerson(CFileItem& person, std::string_view role);

//! \brief Whether an item of a backend is a person shown as an artist.
bool IsShownAsArtist(const CFileItem& item);

/*!
 * \brief Whether views show the totals of the values a request lists, so it asks for them: the
 * people of video sections, as the video library shows its people's appearances.
 */
bool ShowsTotals(const ListRequest& request);

} // namespace KODI::LIBRARIES

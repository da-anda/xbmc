/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "media/MediaSection.h"
#include "media/MediaType.h"

#include <optional>
#include <string>

class CFileItemList;

namespace KODI::LIBRARIES
{

/*!
 * \brief The "All ..." item of a library backend's listing of a node's children, such as "All
 * seasons" of a TV show's seasons: it lists the nodes of a kind anywhere within the node, such as
 * the show's episodes.
 */
struct AllItem
{
  //! The path listing the nodes within the node
  std::string path;
  //! The type of the nodes it lists
  MEDIA::TYPE within{MEDIA::TYPE::NONE};
  //! The id of its localized label
  int label{0};
  //! The section whose settings show and place it
  MEDIA::MediaSection section{MEDIA::MediaSection::VIDEO};
};

/*!
 * \brief The "All ..." item of a listing: of a TV show's seasons, all of its episodes; of an
 * artist's albums, all of its songs.
 * \param children A listing, which names the node it lists the children of by its reference
 * \return nullopt for a listing without one, such as one of the local libraries
 */
std::optional<AllItem> AllItemOf(const CFileItemList& children);

} // namespace KODI::LIBRARIES

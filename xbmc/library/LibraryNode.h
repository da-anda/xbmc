/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "media/MediaType.h"
#include "utils/SortUtils.h"

/*!
 * \brief The browse model of the library backends. Every listing is "the children of a node, of a
 * kind, narrowed by a query"; special listings such as the items added last are such listings
 * with an order and a limit.
 */
namespace KODI::LIBRARIES
{

//! \brief What a listing asks a backend for.
struct ListRequest
{
  //! What is listed
  MEDIA::MediaType type{MEDIA::TYPE::NONE};
  //! The order and the page (limitStart, limitEnd) of the listing
  SortDescription sorting;
};

} // namespace KODI::LIBRARIES

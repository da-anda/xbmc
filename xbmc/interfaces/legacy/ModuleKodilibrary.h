/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "AddonString.h"
#include "LibraryBackend.h"

namespace XBMCAddon
{
namespace kodilibrary
{
/*!
 * \brief Serves the add-on's library backend with \p backend, as the instance \p instanceId: an id
 * of what it connects to, such as the server's id plus the user ([a-z0-9._-], not only digits).
 * Kodi remembers it, so paths naming the instance survive setting the add-on up again.
 * \return false if the add-on is no enabled library backend add-on or the id is invalid
 */
bool register_(Backend* backend, const String& instanceId);
} // namespace kodilibrary
} // namespace XBMCAddon

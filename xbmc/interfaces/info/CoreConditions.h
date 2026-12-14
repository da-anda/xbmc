/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <optional>
#include <string_view>

namespace INFO::CORE_CONDITIONS
{

/*!
 * \brief Whether a condition about Kodi's state holds, answered without the GUI, in the syntax
 * skins use: "System.GetBool(<setting>)", optionally negated with "!".
 * \return nullopt for a condition it doesn't answer
 */
std::optional<bool> Holds(std::string_view condition);

} // namespace INFO::CORE_CONDITIONS

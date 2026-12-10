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

class CFileItem;

namespace KODI::ART
{
/*!
 * \brief Lets the user choose the image of an art type of a library item from what its backend
 * offers, or an image file if the backend stores such files, and stores the choice with the
 * backend.
 * \return the chosen image, empty for none; nullopt if cancelled, kept or not stored
 */
std::optional<std::string> ChooseArt(const CFileItem& item, const std::string& artType);
} // namespace KODI::ART

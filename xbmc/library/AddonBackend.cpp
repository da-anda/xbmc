/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "AddonBackend.h"

namespace KODI::LIBRARIES
{

CAddonBackend::CAddonBackend(const std::string& addonId,
                             const std::string& instance,
                             std::string name,
                             std::vector<std::string> contentTypes)
  : m_id(addonId + "/" + instance),
    m_name(std::move(name)),
    m_contentTypes(std::move(contentTypes))
{
}

} // namespace KODI::LIBRARIES

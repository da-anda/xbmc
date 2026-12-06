/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "ModuleKodilibrary.h"

namespace XBMCAddon
{
namespace kodilibrary
{
bool register_(Backend* backend, const String& instanceId)
{
  return backend && backend->Register(instanceId);
}
} // namespace kodilibrary
} // namespace XBMCAddon

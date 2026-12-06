/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "AddonBackends.h"

#include "addons/Addon.h"
#include "addons/AddonEvents.h"
#include "addons/AddonManager.h"
#include "addons/IAddon.h"
#include "addons/addoninfo/AddonInfo.h"
#include "addons/addoninfo/AddonType.h"
#include "library/AddonBackend.h"
#include "library/LibraryManager.h"
#include "library/MediaPath.h"
#include "utils/StringUtils.h"
#include "utils/Variant.h"
#include "utils/log.h"

#include <algorithm>
#include <mutex>
#include <vector>

namespace KODI::LIBRARIES
{
namespace
{
constexpr char DEFAULT_INSTANCE[] = "0";

//! The content types an add-on serves, as its extension's "content" attribute names them
std::vector<std::string> DeclaredContentTypes(const ADDON::IAddon& addon)
{
  const auto* info{dynamic_cast<const ADDON::CAddon*>(&addon)};
  const ADDON::CAddonType* type{info ? info->Type(ADDON::AddonType::LIBRARY_BACKEND) : nullptr};
  const std::string declared{type ? type->GetValue("@content").asString() : ""};
  std::vector<std::string> unknown;
  std::vector<std::string> types{CAddonBackends::ContentTypesOf(declared, unknown)};
  if (!unknown.empty())
    CLog::Log(LOGWARNING, "Library backend {} declares content types Kodi doesn't know: {}",
              addon.ID(), StringUtils::Join(unknown, " "));
  if (types.empty())
    CLog::Log(LOGWARNING, "Library backend {} declares no content type it serves", addon.ID());
  return types;
}
} // namespace

std::vector<std::string> CAddonBackends::ContentTypesOf(std::string_view declared,
                                                        std::vector<std::string>& unknown)
{
  std::vector<std::string> types;
  for (const std::string& name : StringUtils::Split(std::string{declared}, ' '))
  {
    if (name.empty() || std::ranges::find(types, name) != types.end())
      continue;
    if (std::ranges::find(CMediaPath::Sections(), name) != CMediaPath::Sections().end())
      types.push_back(name);
    else
      unknown.push_back(name);
  }
  return types;
}

CAddonBackends::CAddonBackends(ADDON::CAddonMgr& addonMgr, CLibraryManager& manager)
  : m_addonMgr(addonMgr),
    m_manager(manager)
{
}

CAddonBackends::~CAddonBackends()
{
  m_addonMgr.Events().Unsubscribe(this);
  std::unique_lock lock(m_lock);
  for (const auto& [addonId, backendId] : m_backends)
    m_manager.Unregister(backendId);
}

void CAddonBackends::Start()
{
  m_addonMgr.Events().Subscribe(this, [this](const ADDON::AddonEvent& event) { OnEvent(event); });

  ADDON::VECADDONS addons;
  m_addonMgr.GetAddons(addons, ADDON::AddonType::LIBRARY_BACKEND);
  for (const auto& addon : addons)
    Add(addon);
}

void CAddonBackends::OnEvent(const ADDON::AddonEvent& event)
{
  if (typeid(event) == typeid(ADDON::AddonEvents::Enabled) ||
      typeid(event) == typeid(ADDON::AddonEvents::ReInstalled))
  {
    ADDON::AddonPtr addon;
    if (m_addonMgr.GetAddon(event.addonId, addon, ADDON::AddonType::LIBRARY_BACKEND,
                            ADDON::OnlyEnabled::CHOICE_YES))
      Add(addon);
  }
  else if (typeid(event) == typeid(ADDON::AddonEvents::Disabled) ||
           typeid(event) == typeid(ADDON::AddonEvents::UnInstalled))
  {
    Remove(event.addonId);
  }
}

void CAddonBackends::Add(const std::shared_ptr<ADDON::IAddon>& addon)
{
  auto backend{std::make_shared<CAddonBackend>(addon->ID(), DEFAULT_INSTANCE, addon->Name(),
                                               DeclaredContentTypes(*addon))};
  {
    std::unique_lock lock(m_lock);
    if (const auto it{m_backends.find(addon->ID())}; it != m_backends.end())
      m_manager.Unregister(it->second);
    m_backends[addon->ID()] = backend->GetId();
  }
  m_manager.Register(backend);
}

void CAddonBackends::Remove(const std::string& addonId)
{
  std::unique_lock lock(m_lock);
  if (const auto it{m_backends.find(addonId)}; it != m_backends.end())
  {
    m_manager.Unregister(it->second);
    m_backends.erase(it);
  }
}

} // namespace KODI::LIBRARIES

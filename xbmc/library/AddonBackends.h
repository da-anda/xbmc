/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "threads/CriticalSection.h"

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ADDON
{
class CAddonMgr;
class IAddon;
struct AddonEvent;
} // namespace ADDON

namespace KODI::LIBRARIES
{
class CLibraryManager;

/*!
 * \brief Registers a library backend for every enabled library backend add-on, and keeps them in
 * step with the add-ons being enabled, disabled and uninstalled.
 */
class CAddonBackends
{
public:
  CAddonBackends(ADDON::CAddonMgr& addonMgr, CLibraryManager& manager);
  ~CAddonBackends();

  //! \brief Registers the enabled add-ons and follows add-on events from then on.
  void Start();

  /*!
   * \brief The content types Kodi knows of an extension's space-separated "content" attribute
   * ("movies tvshows musicvideos music"), each once. Others go to \p unknown.
   */
  static std::vector<std::string> ContentTypesOf(std::string_view declared,
                                                 std::vector<std::string>& unknown);

private:
  void OnEvent(const ADDON::AddonEvent& event);
  void Add(const std::shared_ptr<ADDON::IAddon>& addon);
  void Remove(const std::string& addonId);

  ADDON::CAddonMgr& m_addonMgr;
  CLibraryManager& m_manager;
  mutable CCriticalSection m_lock;
  //! The backend id of each add-on's registered backend
  std::map<std::string, std::string, std::less<>> m_backends;
};

} // namespace KODI::LIBRARIES

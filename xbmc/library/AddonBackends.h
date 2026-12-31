/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "interfaces/IAnnouncer.h"
#include "media/ItemCapabilities.h"
#include "media/MediaType.h"
#include "threads/CriticalSection.h"

#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace ADDON
{
class CAddonExtensions;
class CAddonMgr;
class IAddon;
struct AddonEvent;
} // namespace ADDON

class CTimer;

namespace KODI::LIBRARIES
{
class CAddonBackend;
class CLibraryManager;
struct ArtOptions;
class IAddonBackendConnection;

/*!
 * \brief Registers a library backend for every enabled library backend add-on, and keeps them in
 * step with the add-ons being enabled, disabled and uninstalled.
 *
 * A backend's instance id is the one its add-on declares when it connects, so that paths naming
 * it (favourites, library nodes, smart playlists) keep working when the add-on is reinstalled.
 * Kodi remembers the declared id, so these paths resolve while the add-on isn't connected, e.g.
 * while its server is offline. Until an add-on has declared one, the instance id is "0".
 */
class CAddonBackends : private ANNOUNCEMENT::IAnnouncer
{
public:
  CAddonBackends(ADDON::CAddonMgr& addonMgr, CLibraryManager& manager);
  ~CAddonBackends() override;

  //! \brief Registers the enabled add-ons and follows add-on events, and Kodi quitting, from then
  //! on.
  void Start();

  /*!
   * \brief The content types Kodi knows of an extension's space-separated "content" attribute
   * ("movies tvshows musicvideos music"), each once. Others go to \p unknown.
   */
  static std::vector<std::string> ContentTypesOf(std::string_view declared,
                                                 std::vector<std::string>& unknown);

  /*!
   * \brief What an extension's capability elements (<capability type="progress"/>) declare the
   * add-on stores itself, of what Kodi can ask add-ons to store. Other types go to \p ignored.
   */
  static std::set<MEDIA::Capability> StoredOf(const ADDON::CAddonExtensions& extension,
                                              std::vector<std::string>& ignored);

  /*!
   * \brief What an extension's "chooseart" capability element declares the add-on does with art
   * besides storing an image it offers: <capability type="chooseart" upload="true"
   * addarttype="true"/>.
   */
  static ArtOptions ArtOptionsOf(const ADDON::CAddonExtensions& extension);

  /*!
   * \brief The holder types an extension's "progress" capability element declares the add-on marks
   * watched or unwatched as a whole: <capability type="progress" holders="tvshow season"/>.
   */
  static std::vector<MEDIA::MediaType> HoldersOf(const ADDON::CAddonExtensions& extension);

  /*!
   * \brief An add-on serves its backend from now on, as the instance it declares.
   * \return false if the add-on isn't an enabled library backend add-on, or the id is invalid
   */
  bool Connect(const std::string& addonId,
               const std::string& instanceId,
               std::shared_ptr<IAddonBackendConnection> connection);

  //! \brief The add-on no longer serves its backend through \p connection.
  void Disconnect(const std::string& addonId, const IAddonBackendConnection& connection);

  //! \brief The add-on serving through \p connection reports whether its backend is available.
  void SetOnline(const std::string& addonId,
                 const IAddonBackendConnection& connection,
                 bool online);

  /*!
   * \brief Whether an add-on may declare \p id as its instance id: [a-z0-9._-], at most 64
   * characters and not only digits, so it can't clash with a numbered instance.
   */
  static bool IsValidInstanceId(std::string_view id);

private:
  void OnEvent(const ADDON::AddonEvent& event);
  void OnSystemEvent(const ANNOUNCEMENT::SystemEvent& event) override;
  void Add(const std::shared_ptr<ADDON::IAddon>& addon);
  void Remove(const std::string& addonId);

  ADDON::CAddonMgr& m_addonMgr;
  CLibraryManager& m_manager;
  mutable CCriticalSection m_lock;
  struct Registered
  {
    std::shared_ptr<CAddonBackend> backend;
    std::string name;
    std::shared_ptr<IAddonBackendConnection> connection;
    //! Makes the backend available if learning what it has takes too long, or, when Kodi
    //! remembers what it has, starts learning it again after the listings at startup
    std::unique_ptr<CTimer> contentTimeLimit;
  };
  //! The backend of each enabled add-on
  std::map<std::string, Registered, std::less<>> m_backends;
};

} // namespace KODI::LIBRARIES

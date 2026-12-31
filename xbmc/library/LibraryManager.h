/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "library/ILibraryBackend.h"
#include "threads/CriticalSection.h"
#include "utils/EventStream.h"

#include <atomic>
#include <chrono>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

class CFileItem;

namespace ADDON
{
class CAddonMgr;
}

namespace KODI::LIBRARIES
{
class CAddonBackends;
class CLibraryChanges;
class IAddonBackendConnection;

/*!
 * \brief What the backends serve may have changed: one was added or removed, came online or went
 * offline, or learned what it has.
 */
struct BackendsChanged
{
};

/*!
 * \brief Knows the library backends and asks them on behalf of the rest of Kodi.
 */
class CLibraryManager
{
public:
  CLibraryManager();
  ~CLibraryManager();

  /*!
   * \brief Adds a backend, replacing one with the same id.
   */
  void Register(const std::shared_ptr<ILibraryBackend>& backend);

  void Unregister(std::string_view id);

  //! \brief Registers the library backend add-ons, and follows them being enabled and disabled.
  void StartAddonBackends(ADDON::CAddonMgr& addonMgr);
  void StopAddonBackends();

  /*!
   * \brief A library backend add-on serves its backend from now on, as the instance it declares.
   * \return false if it isn't an enabled library backend add-on, or the instance id is invalid
   */
  bool ConnectAddonBackend(const std::string& addonId,
                           const std::string& instanceId,
                           std::shared_ptr<IAddonBackendConnection> connection);

  //! \brief A library backend add-on no longer serves its backend through \p connection.
  void DisconnectAddonBackend(const std::string& addonId,
                              const IAddonBackendConnection& connection);

  /*!
   * \brief A library backend add-on serving through \p connection reports whether its backend is
   * available, such as whether its server can be reached.
   */
  void SetAddonBackendOnline(const std::string& addonId,
                             const IAddonBackendConnection& connection,
                             bool online);

  /*!
   * \brief A backend came online, went offline or learned what it has. Listings and conditions
   * that depend on the backends are updated.
   */
  void NotifyBackendChanged();

  /*!
   * \brief Published on every change of what the backends serve. Handlers run on the thread that
   * made the change, and must return quickly.
   */
  CEventStream<BackendsChanged>& Events() { return m_events; }

  //! \brief Counts the changes of what the backends serve; answers kept from before are outdated.
  unsigned int GetChangeCount() const { return m_changes; }

  //! \brief The backend with this id; null if there is none.
  std::shared_ptr<ILibraryBackend> GetBackend(std::string_view id) const;

  std::vector<std::shared_ptr<ILibraryBackend>> GetBackends() const;

  /*!
   * \brief Whether the local library is the only backend serving a content type. Until another one
   * is enabled, the listings of its section report the local library's paths.
   */
  bool IsLocalOnly(std::string_view contentType) const;

  /*!
   * \brief Lists what a request asks for from every backend serving its section that can answer
   * it. The answers of several backends are merged into one listing of the requested order and
   * page; values such as genres or years are merged by name. A parent without a backend is such a
   * value, and narrows each backend's listing by it.
   * \return false if no backend answered
   */
  bool List(const ListRequest& request, CFileItemList& items) const;

  /*!
   * \brief One item of a backend, with the details asked for. Waits for the backend.
   * It has no play state if the backend doesn't store it.
   * \return null if there is no such backend, or it doesn't have the item
   */
  std::shared_ptr<CFileItem> GetItem(const MEDIA::ItemReference& reference,
                                     const std::set<Detail>& details = {}) const;

  /*!
   * \brief Lists what a request asks for from one backend. Its items have no play state if the
   * backend doesn't store it. A recursive request the backend doesn't answer is listed level by
   * level with requests for immediate children.
   * \return false if the backend didn't answer
   */
  bool ListFrom(ILibraryBackend& backend, const ListRequest& request, CFileItemList& items) const;

  /*!
   * \brief Whether nodes of a kind are merged by name across backends: values such as genres or
   * years are; nodes with an identity and people aren't.
   */
  static bool MergesByName(const Kind& kind);

  /*!
   * \brief Whether an item is one of a library, the local ones included, whether or not its
   * backend is there now. Its library reports its changes; an item of no library, such as a file
   * in a source, is updated by whoever changed it.
   */
  static bool IsLibraryItem(const CFileItem& item);

  /*!
   * \brief The path listing an item's children in its library, whatever listing the item is in:
   * a TV show's seasons, a season's episodes, a set's movies, an artist's albums or an album's
   * songs. The local library's own path until another backend serves the item's section, as for
   * the section's listings (IsLocalOnly()); the library's path of the item otherwise.
   * \return empty for an item without children, or of no library
   */
  std::string ChildrenPathOf(const CFileItem& item) const;

  /*!
   * \brief Whether any backend has content of a kind.
   * \return nullopt if no backend could tell
   */
  std::optional<bool> HasContent(Content content) const;

  /*!
   * \brief Whether any backend has people in a role on items of a type, such as composers of
   * songs, asked as the listing of one person in that role.
   * \return nullopt if no backend answered
   */
  std::optional<bool> HasPeopleInRole(const std::string& role, MEDIA::TYPE of) const;

  /*!
   * \brief Lists the people credited on an item of a backend in a role, such as the album artists
   * of an album, or in any role for an empty one.
   */
  bool ListPeopleOf(const MEDIA::ItemReference& item,
                    std::string_view role,
                    CFileItemList& people) const;

  /*!
   * \brief Where backends report changes of their content: changed, added and removed items, a
   * changed content type. The rest of Kodi learns of them from library announcements.
   */
  CLibraryChanges& Changes() { return *m_reports; }
  //! \brief Changes(), for a reporter that may outlive the manager.
  std::weak_ptr<CLibraryChanges> ChangesWhileAlive() const { return m_reports; }

  /*!
   * \brief Whether an item is one of a backend other than the local library. Changes to it go
   * through UpdateItem().
   */
  static bool IsBackendItem(const CFileItem& item);

  /*!
   * \brief Whether an item supports a capability: the library's rules, the same for every
   * backend, then the item's backend. A locked profile changes nothing, an item without a backend
   * (a value merged by name) can't be changed, a change still waiting for the backend isn't made
   * again, and an item lists versions if it has variants. Items without a reference are answered
   * by what Kodi supports by their path (MEDIA::CanByPath()).
   */
  bool Can(const CFileItem& item, MEDIA::Capability capability) const;

  //! \brief As Can(), for a user who may or may not write to the databases.
  bool Can(const CFileItem& item, MEDIA::Capability capability, bool userCanWrite) const;

  /*!
   * \brief Stores a change to an item of a backend with the backend.
   * \return false if the item has no such backend, the change isn't allowed (see Can()), or
   * storing failed
   */
  bool UpdateItem(const CFileItem& item, const ItemChanges& changes) const;

  /*!
   * \brief Whether an item is a holder whose backend applies a change of a capability to what it
   * holds itself (ILibraryBackend::HandlesAsWhole()), so one update of the holder is enough.
   */
  bool HandlesAsWhole(const CFileItem& item, MEDIA::Capability capability) const;

  /*!
   * \brief The art types the backend of an item keeps for it, for the user to choose images of.
   * Waits for the backend.
   */
  std::vector<std::string> GetArtTypes(const CFileItem& item) const;

  /*!
   * \brief What the backend of an item can do with an art type of it besides storing an image it
   * offers.
   * \param artType empty before the user chose an art type; only ArtOptions::addArtType applies then
   */
  ArtOptions GetArtOptions(const CFileItem& item, const std::string& artType) const;

  /*!
   * \brief Lists what the backend of an item offers to choose from for an art type of it, as
   * ILibraryBackend::GetArtChoices() does. Waits for the backend.
   * \return false if the item has no such backend, or the backend failed
   */
  bool GetArtChoices(const MEDIA::ItemReference& reference,
                     const std::string& artType,
                     const std::string& folder,
                     CFileItemList& choices) const;

  /*!
   * \brief The ways a source of an item of a backend can be played, as the backend gives them when
   * playback starts, in the order it prefers them. Waits for the backend.
   * \return none if the item has no such backend, or the backend can't resolve it
   */
  std::vector<PlaybackOption> ResolveSource(const MEDIA::ItemReference& reference,
                                            const std::string& sourceId) const;

  /*!
   * \brief How a backend's server is reached, for the images it gives relative to the server.
   * Asked of the backend when first needed, then kept in memory until its add-on connects anew,
   * disconnects or reports a change of state, or the backend reports its access changed.
   * \return nullopt if there is no such backend, it is unavailable, or it gives none
   */
  std::optional<Access> GetAccess(std::string_view backend) const;

  /*!
   * \brief Asks a backend again how its server is reached, after the server refused what
   * \p refused describes; if the backend was asked again since, that answer.
   */
  std::optional<Access> RenewAccess(std::string_view backend, const Access& refused) const;

  //! \brief Forgets how a backend's server is reached, such as after its token changed.
  void ForgetAccess(std::string_view backend);

  /*!
   * \brief The URL of an image relative to a backend's server, as \p access reaches it; the
   * headers are its protocol options.
   */
  static std::string ArtUrlOf(const Access& access, std::string_view relativePath);

  /*!
   * \brief Asks the backend of an item to look up its information again.
   * \return false if the item has no such backend, it isn't allowed (see Can()), or the backend
   * failed
   */
  bool RefreshItem(const CFileItem& item) const;

  /*!
   * \brief Asks the backend of an item to remove it from its library.
   * \return false if the item has no such backend, it isn't allowed (see Can()), or the backend
   * failed
   */
  bool RemoveItem(const CFileItem& item) const;

  /*!
   * \brief Whether a change of an aspect of an item of a backend, such as its play state, has been
   * waiting for its backend for at least \p after: written, but not reported changed yet.
   */
  bool IsUpdating(const CFileItem& item,
                  MEDIA::Capability aspect,
                  std::chrono::milliseconds after = std::chrono::milliseconds{0}) const;

private:
  //! Can(), but for a change still waiting for the backend, which a write doesn't wait for
  bool Allows(const CFileItem& item, MEDIA::Capability capability, bool userCanWrite) const;
  //! Whether the current profile may change the library
  static bool UserCanWrite();

  //! Forgets how the servers of an add-on's backends are reached
  void ForgetAccessOfAddon(std::string_view addonId);
  std::optional<Access> AskAccess(std::string_view backend) const;

  mutable CCriticalSection m_lock;
  //! Held while a backend is asked how its server is reached, so it is asked once
  mutable CCriticalSection m_accessLock;
  mutable std::map<std::string, Access, std::less<>> m_access;
  std::vector<std::shared_ptr<ILibraryBackend>> m_backends;
  std::atomic<unsigned int> m_changes{0};
  CBlockingEventSource<BackendsChanged> m_events;
  //! Late, as it unregisters its backends when it goes
  std::unique_ptr<CAddonBackends> m_addonBackends;
  //! Last, as it stops handling reports, which use the rest, when it goes
  std::shared_ptr<CLibraryChanges> m_reports;
};

} // namespace KODI::LIBRARIES

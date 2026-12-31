/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "media/ItemCapabilities.h"
#include "media/LibraryItemReference.h"
#include "threads/CriticalSection.h"
#include "threads/Event.h"
#include "threads/Thread.h"

#include <chrono>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

class CFileItemList;

namespace ANNOUNCEMENT
{
struct Announcement;
}

namespace KODI::LIBRARIES
{
class CLibraryManager;
class ILibraryBackend;

/*!
 * \brief Takes what backends report about changes of their content, and tells the rest of Kodi:
 * changed items are listed again and announced with their new state, a replaced item is listed and
 * announced as the item it replaces, added and removed items make listings of their content type
 * refresh, and the backend is asked again what it has.
 *
 * Reports are combined for a while, so a burst of them (a server's scan) is handled once. They are
 * handled on a thread of its own, never on the reporting thread.
 *
 * It also knows which items are being written: from the write until the backend reports the item
 * changed, the item is busy with what the write changes. An item the backend doesn't report within
 * a few seconds is listed again.
 */
class CLibraryChanges : private CThread
{
public:
  using Announce = std::function<void(const ANNOUNCEMENT::Announcement&)>;

  /*!
   * \param delay how long reports are combined at most; they're handled as soon as they pause
   * \param announce announces the library events; null for the announcement manager
   * \param writeTimeout how long a written item waits for its backend's report
   */
  CLibraryChanges(CLibraryManager& manager,
                  std::chrono::milliseconds delay = std::chrono::seconds{1},
                  Announce announce = {},
                  std::chrono::milliseconds writeTimeout = std::chrono::seconds{5});
  ~CLibraryChanges() override;

  //! \brief Handles reports on a thread of its own from now on; without, only Flush() does.
  void Start();

  /*!
   * \brief Items of a backend changed: their play state, details or art.
   * \param aspects what changed of them, if the backend tells; empty for anything. Writes of other
   * aspects keep the items busy.
   */
  void ItemsChanged(const std::string& backend,
                    const std::vector<MEDIA::ItemReference>& items,
                    const std::set<MEDIA::Capability>& aspects = {});
  //! \brief A backend has new items.
  void ItemsAdded(const std::string& backend, const std::vector<MEDIA::ItemReference>& items);
  //! \brief Items of a backend are gone.
  void ItemsRemoved(const std::string& backend, const std::vector<MEDIA::ItemReference>& items);
  /*!
   * \brief Items of a backend got a new identity, such as a new id after a refresh: each pair is
   * the old item and the item it is now. A pair naming the same item twice is a changed item.
   */
  void ItemsReplaced(
      const std::string& backend,
      const std::vector<std::pair<MEDIA::ItemReference, MEDIA::ItemReference>>& items);
  //! \brief Much of a content type of a backend changed, such as after a scan on its server.
  void ContentChanged(const std::string& backend, const std::string& contentType);

  //! \brief Handles what was reported so far, and lists written items that timed out again, now.
  void Flush();

  //! \brief A write of what \p aspects change of an item begins.
  void BeginWrite(const MEDIA::ItemReference& item, const std::set<MEDIA::Capability>& aspects);
  //! \brief A write of an item failed, so it is no longer busy with what it changes.
  void EndWrite(const MEDIA::ItemReference& item, const std::set<MEDIA::Capability>& aspects);
  //! \brief Whether an item has been busy with an aspect for at least \p after.
  bool IsWriting(const MEDIA::ItemReference& item,
                 MEDIA::Capability aspect,
                 std::chrono::milliseconds after = std::chrono::milliseconds{0}) const;

private:
  struct Pending
  {
    std::vector<MEDIA::ItemReference> changed;
    //! What changed of the changed items, as reported; empty aspects for anything
    std::vector<std::pair<MEDIA::ItemReference, std::set<MEDIA::Capability>>> changedAspects;
    std::vector<MEDIA::ItemReference> added;
    std::vector<MEDIA::ItemReference> removed;
    //! The old item and the item it is now
    std::vector<std::pair<MEDIA::ItemReference, MEDIA::ItemReference>> replaced;
    std::set<std::string> contentTypes;
  };

  struct Write
  {
    MEDIA::ItemReference item;
    std::set<MEDIA::Capability> aspects;
    std::chrono::steady_clock::time_point since;
  };

  void Process() override;
  void Report(const std::string& backend, const std::function<void(Pending&)>& add);
  void Handle(const std::string& backend, const Pending& pending);
  /*!
   * Lists changed items of one type again: one through a call of its own, which the backend can
   * answer from its cache, several by their ids. False if the backend didn't answer.
   */
  bool ListAgain(ILibraryBackend& backend,
                 const MEDIA::MediaType& type,
                 const std::vector<MEDIA::ItemReference>& references,
                 CFileItemList& items) const;
  void EndWrites(const std::vector<MEDIA::ItemReference>& items);
  //! Reports the items whose writes timed out as changed, so they are listed again
  void ReloadTimedOutWrites();

  CLibraryManager& m_manager;
  const std::chrono::milliseconds m_delay;
  Announce m_announce;
  const std::chrono::milliseconds m_writeTimeout;
  mutable CCriticalSection m_lock;
  std::map<std::string, Pending> m_pending;
  std::vector<Write> m_writes;
  CEvent m_reported;
};

} // namespace KODI::LIBRARIES

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "media/LibraryItemReference.h"
#include "threads/CriticalSection.h"
#include "threads/Event.h"
#include "threads/Thread.h"

#include <chrono>
#include <functional>
#include <map>
#include <set>
#include <string>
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
 * changed items are listed again and announced with their new state, added and removed items
 * make listings of their content type refresh, and the backend is asked again what it has.
 *
 * Reports are combined for a while, so a burst of them (a server's scan) is handled once. They are
 * handled on a thread of its own, never on the reporting thread.
 */
class CLibraryChanges : private CThread
{
public:
  using Announce = std::function<void(const ANNOUNCEMENT::Announcement&)>;

  /*!
   * \param delay how long reports are combined at most; they're handled as soon as they pause
   * \param announce announces the library events; null for the announcement manager
   */
  CLibraryChanges(CLibraryManager& manager,
                  std::chrono::milliseconds delay = std::chrono::seconds{1},
                  Announce announce = {});
  ~CLibraryChanges() override;

  //! \brief Handles reports on a thread of its own from now on; without, only Flush() does.
  void Start();

  //! \brief Items of a backend changed: their play state, details or art.
  void ItemsChanged(const std::string& backend, const std::vector<MEDIA::ItemReference>& items);
  //! \brief A backend has new items.
  void ItemsAdded(const std::string& backend, const std::vector<MEDIA::ItemReference>& items);
  //! \brief Items of a backend are gone.
  void ItemsRemoved(const std::string& backend, const std::vector<MEDIA::ItemReference>& items);
  //! \brief Much of a content type of a backend changed, such as after a scan on its server.
  void ContentChanged(const std::string& backend, const std::string& contentType);

  //! \brief Handles what was reported so far, now.
  void Flush();

private:
  struct Pending
  {
    std::vector<MEDIA::ItemReference> changed;
    std::vector<MEDIA::ItemReference> added;
    std::vector<MEDIA::ItemReference> removed;
    std::set<std::string> contentTypes;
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

  CLibraryManager& m_manager;
  const std::chrono::milliseconds m_delay;
  Announce m_announce;
  CCriticalSection m_lock;
  std::map<std::string, Pending> m_pending;
  CEvent m_reported;
};

} // namespace KODI::LIBRARIES

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "LibraryItemUpdateJob.h"

#include "FileItem.h"
#include "ServiceBroker.h"
#include "dialogs/GUIDialogBusy.h"
#include "jobs/JobManager.h"
#include "library/LibraryManager.h"
#include "threads/IRunnable.h"
#include "utils/SaveFileStateJob.h"

#include <functional>
#include <utility>

namespace KODI::LIBRARIES
{
bool UpdateItemInBackground(const CFileItem& item, const ItemChanges& changes)
{
  if (!CLibraryManager::IsBackendItem(item))
    return false;
  CServiceBroker::GetJobManager()->Submit(
      [item = CFileItem{item}, changes]
      {
        if (!CServiceBroker::GetLibraryManager().UpdateItem(item, changes))
          CSaveFileState::ReportNotStored(item);
      });
  return true;
}

namespace
{
//! Runs a write to a library backend while the busy dialog shows, and tells the user if it fails
class CWrite : public IRunnable
{
public:
  explicit CWrite(std::function<bool()> write) : m_write(std::move(write)) {}

  void Run() override { m_done = m_write(); }

  bool Wait(const CFileItem& item)
  {
    CGUIDialogBusy::Wait(this, 100, false);
    if (!m_done)
      CSaveFileState::ReportNotStored(item);
    return m_done;
  }

private:
  std::function<bool()> m_write;
  bool m_done{false};
};
} // namespace

bool UpdateItemWaiting(const CFileItem& item, const ItemChanges& changes)
{
  if (!CLibraryManager::IsBackendItem(item))
    return false;
  return CWrite{[&item, &changes]
                { return CServiceBroker::GetLibraryManager().UpdateItem(item, changes); }}
      .Wait(item);
}

bool RefreshItemWaiting(const CFileItem& item)
{
  if (!CLibraryManager::IsBackendItem(item))
    return false;
  return CWrite{[&item] { return CServiceBroker::GetLibraryManager().RefreshItem(item); }}.Wait(
      item);
}

bool RemoveItemWaiting(const CFileItem& item)
{
  if (!CLibraryManager::IsBackendItem(item))
    return false;
  return CWrite{[&item] { return CServiceBroker::GetLibraryManager().RemoveItem(item); }}.Wait(
      item);
}
} // namespace KODI::LIBRARIES

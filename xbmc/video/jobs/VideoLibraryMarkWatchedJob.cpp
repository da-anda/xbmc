/*
 *  Copyright (C) 2014-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "VideoLibraryMarkWatchedJob.h"

#include "FileItem.h"
#include "FileItemList.h"
#include "ServiceBroker.h"
#include "Util.h"
#include "filesystem/Directory.h"
#include "library/LibraryManager.h"
#include "media/LibraryItemReference.h"
#include "messaging/ApplicationMessenger.h"
#ifdef HAS_UPNP
#include "network/upnp/UPnP.h"
#endif
#include "profiles/ProfileManager.h"
#include "pvr/PVRManager.h"
#include "pvr/recordings/PVRRecordings.h"
#include "settings/SettingsComponent.h"
#include "utils/ItemProperties.h"
#include "utils/SaveFileStateJob.h"
#include "utils/URIUtils.h"
#include "video/VideoDatabase.h"
#include "video/VideoUtils.h"

#include <algorithm>
#include <memory>
#include <vector>

CVideoLibraryMarkWatchedJob::CVideoLibraryMarkWatchedJob(const std::shared_ptr<CFileItem>& item,
                                                         bool mark)
  : m_item(item), m_mark(mark)
{ }

CVideoLibraryMarkWatchedJob::~CVideoLibraryMarkWatchedJob() = default;

bool CVideoLibraryMarkWatchedJob::Equals(const CJob* job) const
{
  if (strcmp(job->GetType(), GetType()) != 0)
    return false;

  const CVideoLibraryMarkWatchedJob* markJob = dynamic_cast<const CVideoLibraryMarkWatchedJob*>(job);
  if (markJob == NULL)
    return false;

  return m_item->IsSamePath(markJob->m_item.get()) && markJob->m_mark == m_mark;
}

bool CVideoLibraryMarkWatchedJob::Work(CVideoDatabase &db)
{
  // For the items of no library; the library manager answers for library items
  const bool canWriteDatabases{CServiceBroker::GetSettingsComponent()
                                   ->GetProfileManager()
                                   ->GetCurrentProfile()
                                   .canWriteDatabases()};

  const auto& libraries{CServiceBroker::GetLibraryManager()};
  CFileItemList items;
  items.Add(std::make_shared<CFileItem>(*m_item));

  if (m_item->IsFolder() && !libraries.HandlesAsWhole(*m_item, KODI::MEDIA::Capability::PROGRESS))
    CUtil::GetRecursiveListing(m_item->GetPath(), items, "", XFILE::DIR_FLAG_NO_FILE_INFO);

  bool notStored{false};
  m_reportsItsChanges = true;
  // The holders marked as a whole, and the holders listed within them
  std::vector<KODI::MEDIA::ItemReference> marked;
  std::vector<CFileItemPtr> markItems;
  for (int i = 0; i < items.Size(); i++)
  {
    CFileItemPtr item = items.Get(i);
    // A listed folder can hold items that deny the change
    if (!KODI::VIDEO::UTILS::CanMarkWatched(*item, m_mark))
      continue;

    // A holder counts as watched once all it holds is, so it may still hold watched items
    const bool asWhole{libraries.HandlesAsWhole(*item, KODI::MEDIA::Capability::PROGRESS)};
    if (item->HasVideoInfoTag() && m_mark == (item->GetVideoInfoTag()->GetPlayCount() > 0) &&
        (m_mark || !asWhole))
      continue;

    // A library item's backend marks it, with its resume point reset; a holder is marked through
    // the items it holds, by Kodi unless the backend handles it as a whole
    if (KODI::LIBRARIES::CLibraryManager::IsLibraryItem(*item))
    {
      const KODI::MEDIA::ItemReference reference{*KODI::MEDIA::ReferenceOf(*item)};
      if (std::ranges::any_of(KODI::MEDIA::HoldersOf(*item),
                              [&marked](const KODI::MEDIA::ItemReference& holder)
                              { return std::ranges::find(marked, holder) != marked.end(); }))
      {
        if (KODI::MEDIA::IsContainer(reference.type))
          marked.push_back(reference);
        continue;
      }
      if ((KODI::MEDIA::IsContainer(reference.type) && !asWhole) || notStored)
        continue;
      KODI::LIBRARIES::ItemChanges changes;
      if (asWhole)
      {
        marked.push_back(reference);
        changes.playCount = m_mark ? 1 : 0;
      }
      else
        changes.playCount = m_mark ? item->GetVideoInfoTag()->GetPlayCount() + 1 : 0;
      if (m_mark)
        changes.lastPlayed = CDateTime::GetCurrentDateTime();
      changes.resume.emplace();
      if (!libraries.UpdateItem(*item, changes))
      {
        notStored = true;
        CSaveFileState::ReportNotStored(*item);
      }
      continue;
    }
    m_reportsItsChanges = false;

    if (!canWriteDatabases)
      continue;

#ifdef HAS_UPNP
    if (URIUtils::IsUPnP(item->GetPath()) && UPNP::CUPnP::MarkWatched(*item, m_mark))
      continue;
#endif

    if (item->IsPVRRecording() && CServiceBroker::GetPVRManager().Recordings()->MarkWatched(
                                      item->GetPVRRecordingInfoTag(), m_mark))
    {
      CDateTime newLastPlayed;
      if (m_mark)
        newLastPlayed = db.IncrementPlayCount(*item);
      else
        newLastPlayed = db.SetPlayCount(*item, 0);

      if (newLastPlayed.IsValid())
        item->GetVideoInfoTag()->m_lastPlayed = newLastPlayed;

      if (m_mark)
      {
        auto file{std::make_unique<CFileItem>(*item)};
        file->SetProperty(KODI::ITEM::PROPERTY::PLAYCOUNT_INCREMENTED, CVariant{true});
        CServiceBroker::GetAppMessenger()->SendMsg(TMSG_PROCESS_DELETE_AFTER_WATCH, -1, -1,
                                                   static_cast<void*>(file.release()));
      }

      continue;
    }

    markItems.push_back(item);
  }

  if (markItems.empty())
    return true;

  db.BeginTransaction();

  for (std::vector<CFileItemPtr>::const_iterator iter = markItems.begin(); iter != markItems.end(); ++iter)
  {
    const CFileItemPtr& item = *iter;

    std::string path(item->GetPath());
    if (item->HasVideoInfoTag() && !item->GetVideoInfoTag()->GetPath().empty())
      path = item->GetVideoInfoTag()->GetPath();

    // With both mark as watched and unwatched we want the resume bookmarks to be reset
    db.ClearBookMarksOfFile(path, CBookmark::RESUME,
                            item->HasVideoInfoTag() &&
                                item->GetVideoInfoTag()->GetResumePoint().IsPartWay());

    CDateTime newLastPlayed;
    if (m_mark)
      newLastPlayed = db.IncrementPlayCount(*item);
    else
      newLastPlayed = db.SetPlayCount(*item, 0);

    if (newLastPlayed.IsValid() && item->HasVideoInfoTag())
      item->GetVideoInfoTag()->m_lastPlayed = newLastPlayed;
  }

  db.CommitTransaction();
  db.Close();

  return true;
}

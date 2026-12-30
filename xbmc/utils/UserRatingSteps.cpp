/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "UserRatingSteps.h"

#include "FileItem.h"
#include "ServiceBroker.h"
#include "library/LibraryManager.h"
#include "media/ItemCapabilities.h"
#include "music/tags/MusicInfoTag.h"
#include "utils/LibraryItemUpdateJob.h"
#include "video/VideoInfoTag.h"

#include <algorithm>
#include <mutex>
#include <utility>

namespace KODI::UTILS
{
namespace
{
int UserRatingOf(const CFileItem& item)
{
  if (item.HasVideoInfoTag())
    return item.GetVideoInfoTag()->m_iUserRating;
  if (item.HasMusicInfoTag())
    return item.GetMusicInfoTag()->GetUserrating();
  return 0;
}
} // namespace

CUserRatingSteps& CUserRatingSteps::GetInstance()
{
  static CUserRatingSteps steps;
  return steps;
}

CUserRatingSteps::CUserRatingSteps(std::chrono::milliseconds pause, Store store)
  : m_pause(pause),
    m_store(store ? std::move(store) : Store{LIBRARIES::UpdateItemInBackground}),
    m_timer([this] { OnPause(); })
{
}

CUserRatingSteps::~CUserRatingSteps()
{
  m_timer.Stop(true);
}

void CUserRatingSteps::ChangeBy(const CFileItem& item, int steps)
{
  // While a rating is stored the item can't be rated, but further steps build on that rating
  const bool storing{
      CServiceBroker::GetLibraryManager().IsUpdating(item, MEDIA::Capability::USER_RATING)};
  if (!storing && !MEDIA::Can(item, MEDIA::Capability::USER_RATING))
    return;
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};

  std::unique_lock lock(m_lock);
  // Steps of another item end those of the item before
  if (m_item && MEDIA::ReferenceOf(*m_item) != reference)
    StoreSteps();
  if (!m_item)
  {
    m_item = std::make_unique<CFileItem>(item);
    m_from = storing && m_stored == reference ? m_storedRating : UserRatingOf(item);
    m_rating = m_from;
  }
  m_rating = std::clamp(m_rating + steps, 0, 10);
  if (!m_timer.Start(m_pause))
    m_timer.RestartAsync(m_pause);
}

void CUserRatingSteps::OnPause()
{
  std::unique_lock lock(m_lock);
  StoreSteps();
}

void CUserRatingSteps::StoreSteps()
{
  if (!m_item)
    return;
  const std::unique_ptr<CFileItem> item{std::move(m_item)};
  if (m_rating == m_from)
    return;
  LIBRARIES::ItemChanges changes;
  changes.userRating = m_rating;
  if (m_store(*item, changes))
  {
    m_stored = MEDIA::ReferenceOf(*item);
    m_storedRating = m_rating;
  }
}
} // namespace KODI::UTILS

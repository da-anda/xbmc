/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "ServiceBroker.h"
#include "library/ILibraryBackend.h"
#include "library/LibraryChanges.h"
#include "library/LibraryManager.h"
#include "library/test/FakeLibraryBackend.h"
#include "media/LibraryItemReference.h"
#include "threads/Event.h"
#include "utils/UserRatingSteps.h"
#include "video/VideoInfoTag.h"

#include <chrono>
#include <memory>
#include <vector>

#include <gtest/gtest.h>

using namespace KODI;
using KODI::LIBRARIES::TEST::CFakeLibraryBackend;

namespace
{
constexpr auto BACKEND = "library.backend.fake/srv1";

class TestUserRatingSteps : public ::testing::Test
{
protected:
  TestUserRatingSteps()
  {
    m_backend->stored = {MEDIA::Capability::USER_RATING};
    m_backend->capabilities = {MEDIA::Capability::USER_RATING};
    MEDIA::SetReference(m_movie, {BACKEND, MEDIA::TYPE::MOVIE, "m1"});
    m_movie.GetVideoInfoTag()->SetMediaType(MEDIA::TYPE::MOVIE);
    m_movie.GetVideoInfoTag()->SetUserrating(5);
  }
  void SetUp() override { CServiceBroker::GetLibraryManager().Register(m_backend); }
  void TearDown() override
  {
    // The backend reports nothing, so the items would stay busy with the ratings stored
    auto& manager{CServiceBroker::GetLibraryManager()};
    for (const char* id : {"m1", "m2"})
      manager.Changes().EndWrite({BACKEND, MEDIA::TYPE::MOVIE, id},
                                 {MEDIA::Capability::USER_RATING});
    manager.Unregister(BACKEND);
  }

  //! Waits until the steps so far are stored; false if they aren't within a second
  bool WaitForStore()
  {
    const bool stored{m_stored.Wait(std::chrono::seconds{1})};
    m_stored.Reset();
    return stored;
  }

  std::shared_ptr<CFakeLibraryBackend> m_backend{std::make_shared<CFakeLibraryBackend>(BACKEND)};
  CFileItem m_movie{"media://backends/library.backend.fake/srv1/items/movie/m1", false};
  CEvent m_stored;
  // The library stores the rating at once, so the test sees it once the event is set
  UTILS::CUserRatingSteps m_steps{
      std::chrono::milliseconds{20},
      [this](const CFileItem& item, const LIBRARIES::ItemChanges& changes)
      {
        const bool sent{CServiceBroker::GetLibraryManager().UpdateItem(item, changes)};
        m_stored.Set();
        return sent;
      }};
};
} // namespace

TEST_F(TestUserRatingSteps, StepsThatFollowEachOtherAreStoredOnce)
{
  m_steps.ChangeBy(m_movie, 1);
  m_steps.ChangeBy(m_movie, 1);
  m_steps.ChangeBy(m_movie, 1);
  ASSERT_TRUE(WaitForStore());
  ASSERT_EQ(1u, m_backend->updates.size());
  EXPECT_EQ(8, m_backend->updates[0].second.userRating);
}

TEST_F(TestUserRatingSteps, TheRatingStaysWithinZeroAndTen)
{
  m_steps.ChangeBy(m_movie, 20);
  ASSERT_TRUE(WaitForStore());
  ASSERT_EQ(1u, m_backend->updates.size());
  EXPECT_EQ(10, m_backend->updates[0].second.userRating);

  CFileItem other{m_movie};
  MEDIA::SetReference(other, {BACKEND, MEDIA::TYPE::MOVIE, "m2"});
  m_steps.ChangeBy(other, -20);
  ASSERT_TRUE(WaitForStore());
  ASSERT_EQ(2u, m_backend->updates.size());
  EXPECT_EQ(0, m_backend->updates[1].second.userRating);
}

TEST_F(TestUserRatingSteps, StepsBeforeTheStoredRatingIsReportedBuildOnIt)
{
  m_steps.ChangeBy(m_movie, 1);
  ASSERT_TRUE(WaitForStore());
  // The backend hasn't reported the rating, so the item still has the old one
  m_steps.ChangeBy(m_movie, 1);
  ASSERT_TRUE(WaitForStore());
  ASSERT_EQ(2u, m_backend->updates.size());
  EXPECT_EQ(7, m_backend->updates[1].second.userRating);
}

TEST_F(TestUserRatingSteps, StepsThatChangeNothingStoreNothing)
{
  m_steps.ChangeBy(m_movie, 1);
  m_steps.ChangeBy(m_movie, -1);
  EXPECT_FALSE(WaitForStore());
  EXPECT_TRUE(m_backend->updates.empty());
}

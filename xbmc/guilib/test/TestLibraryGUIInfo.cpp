/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "ServiceBroker.h"
#include "guilib/guiinfo/GUIInfoLabels.h"
#include "guilib/guiinfo/LibraryGUIInfo.h"
#include "library/LibraryManager.h"
#include "library/test/FakeLibraryBackend.h"

#include <gtest/gtest.h>

using namespace KODI;
using namespace KODI::GUILIB::GUIINFO;

// An answer is kept until a database write or a change of the backends
TEST(TestLibraryGUIInfo, AnAnswerIsKeptUntilTheLibraryChanges)
{
  auto& manager{CServiceBroker::GetLibraryManager()};
  const auto backend{
      std::make_shared<LIBRARIES::TEST::CFakeLibraryBackend>("library.backend.fake/1")};
  backend->hasContent = true;
  manager.Register(backend);

  CLibraryGUIInfo info;
  const bool asked{info.GetLibraryBool(LIBRARY_HAS_MOVIES)};
  backend->hasContent = false;
  const bool kept{info.GetLibraryBool(LIBRARY_HAS_MOVIES)};
  backend->hasContent = true;
  info.ResetLibraryBool(LIBRARY_HAS_MOVIES);
  const bool afterWrite{info.GetLibraryBool(LIBRARY_HAS_MOVIES)};
  backend->hasContent = false;
  manager.NotifyBackendChanged();
  const bool afterChange{info.GetLibraryBool(LIBRARY_HAS_MOVIES)};
  manager.Unregister("library.backend.fake/1");

  EXPECT_TRUE(asked);
  EXPECT_TRUE(kept);
  EXPECT_TRUE(afterWrite);
  EXPECT_FALSE(afterChange);
}

TEST(TestLibraryGUIInfo, VideoIsPresentWhenOnlyTvShowsAre)
{
  auto& manager{CServiceBroker::GetLibraryManager()};
  const auto backend{
      std::make_shared<LIBRARIES::TEST::CFakeLibraryBackend>("library.backend.fake/1")};
  backend->hasContent = false;
  backend->hasContentOf[LIBRARIES::Content::TV_SHOWS] = true;
  manager.Register(backend);

  CLibraryGUIInfo info;
  const bool hasVideo{info.GetLibraryBool(LIBRARY_HAS_VIDEO)};
  manager.Unregister("library.backend.fake/1");

  EXPECT_TRUE(hasVideo);
}

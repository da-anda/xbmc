/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "library/LibraryManager.h"
#include "library/test/FakeLibraryBackend.h"

#include <gtest/gtest.h>

using namespace KODI;
using namespace KODI::LIBRARIES;
using KODI::LIBRARIES::TEST::CFakeLibraryBackend;

TEST(TestLibraryManager, RegisteringTheSameIdReplaces)
{
  CLibraryManager manager;
  manager.Register(std::make_shared<CFakeLibraryBackend>("provider/1"));
  const auto replacement{std::make_shared<CFakeLibraryBackend>("provider/1")};
  manager.Register(replacement);

  const auto backends{manager.GetBackends()};
  ASSERT_EQ(1u, backends.size());
  EXPECT_EQ(replacement, backends[0]);
}

TEST(TestLibraryManager, HasContentIfAnyBackendHas)
{
  CLibraryManager manager;
  EXPECT_FALSE(manager.HasContent(Content::MOVIES));

  const auto empty{std::make_shared<CFakeLibraryBackend>("database/video")};
  empty->hasContent = false;
  manager.Register(empty);
  EXPECT_EQ(false, manager.HasContent(Content::MOVIES));

  const auto full{std::make_shared<CFakeLibraryBackend>("provider/1")};
  full->hasContent = true;
  manager.Register(full);
  EXPECT_EQ(true, manager.HasContent(Content::MOVIES));
}

TEST(TestLibraryManager, CountsArtistsInRoleOverBackends)
{
  CLibraryManager manager;
  const auto noRoles{std::make_shared<CFakeLibraryBackend>("provider/1")};
  manager.Register(noRoles);
  EXPECT_FALSE(manager.CountArtistsInRole("Composer"));

  const auto database{std::make_shared<CFakeLibraryBackend>("database/video")};
  database->artists = 3;
  manager.Register(database);
  EXPECT_EQ(3, manager.CountArtistsInRole("Composer"));
}

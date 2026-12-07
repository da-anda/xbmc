/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "ServiceBroker.h"
#include "guilib/guiinfo/GUIInfo.h"
#include "guilib/guiinfo/GUIInfoLabels.h"
#include "guilib/guiinfo/LibraryGUIInfo.h"
#include "library/LibraryManager.h"
#include "library/test/FakeLibraryBackend.h"
#include "media/LibraryItemReference.h"
#include "video/VideoInfoTag.h"

#include <gtest/gtest.h>

using namespace KODI;
using KODI::GUILIB::GUIINFO::CGUIInfo;
using KODI::GUILIB::GUIINFO::CLibraryGUIInfo;

namespace
{
std::string Label(const CFileItem& item, int info)
{
  std::string value{"unset"};
  EXPECT_TRUE(CLibraryGUIInfo{}.GetLabel(value, &item, 0, CGUIInfo(info), nullptr));
  return value;
}
} // namespace

TEST(TestListItemBackend, ABackendItemNamesItsBackend)
{
  auto& manager{CServiceBroker::GetLibraryManager()};
  manager.Register(
      std::make_shared<LIBRARIES::TEST::CFakeLibraryBackend>("library.backend.fake/1"));

  CFileItem item{"http://server/movie.mkv", false};
  MEDIA::SetReference(item, {"library.backend.fake/1", MEDIA::TYPE::MOVIE, "m1"});
  const std::string name{Label(item, LISTITEM_BACKEND_NAME)};
  manager.Unregister("library.backend.fake/1");

  EXPECT_EQ("library.backend.fake/1", Label(item, LISTITEM_BACKEND));
  EXPECT_EQ("library.backend.fake", Label(item, LISTITEM_BACKEND_PROVIDER));
  EXPECT_EQ("Fake library.backend.fake/1", name);
}

TEST(TestListItemBackend, ABackendsItemHasItsIcon)
{
  auto& manager{CServiceBroker::GetLibraryManager()};
  const auto backend{
      std::make_shared<LIBRARIES::TEST::CFakeLibraryBackend>("library.backend.fake/2")};
  backend->icon = "special://home/addons/fake/icon.png";
  manager.Register(backend);

  CFileItem item{"", false};
  MEDIA::SetReference(item, {"library.backend.fake/2", MEDIA::TYPE::MOVIE, "m1"});
  const std::string icon{Label(item, LISTITEM_BACKEND_ICON)};
  manager.Unregister("library.backend.fake/2");

  EXPECT_EQ("special://home/addons/fake/icon.png", icon);
}

TEST(TestListItemBackend, ALocalItemIsOfTheDatabase)
{
  CFileItem item{"videodb://movies/titles/1", false};
  item.GetVideoInfoTag()->SetMediaType(MEDIA::TYPE::MOVIE);
  item.GetVideoInfoTag()->m_iDbId = 1;
  EXPECT_EQ("database/video", Label(item, LISTITEM_BACKEND));
  EXPECT_EQ("database", Label(item, LISTITEM_BACKEND_PROVIDER));
}

TEST(TestListItemBackend, AnItemOfNoLibraryHasNone)
{
  const CFileItem item{"/movies/a.mkv", false};
  EXPECT_EQ("", Label(item, LISTITEM_BACKEND));
  EXPECT_EQ("", Label(item, LISTITEM_BACKEND_NAME));
}

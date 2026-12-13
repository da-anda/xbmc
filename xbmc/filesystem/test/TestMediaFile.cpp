/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "ServiceBroker.h"
#include "filesystem/File.h"
#include "library/LibraryManager.h"
#include "library/MediaPath.h"
#include "library/test/FakeLibraryBackend.h"

#include <string>
#include <vector>

#include <gtest/gtest.h>

using namespace KODI;
using KODI::LIBRARIES::CMediaPath;
using KODI::LIBRARIES::TEST::CFakeLibraryBackend;

namespace
{
constexpr auto BACKEND = "library.backend.fake/srv1";
constexpr auto IMAGE = "special://temp/TestMediaFile-poster.txt";

class TestMediaFile : public ::testing::Test
{
protected:
  void SetUp() override
  {
    XFILE::CFile file;
    ASSERT_TRUE(file.OpenForWrite(IMAGE, true));
    file.Write("poster", 6);
    file.Close();
    CServiceBroker::GetLibraryManager().Register(m_backend);
  }
  void TearDown() override
  {
    CServiceBroker::GetLibraryManager().Unregister(BACKEND);
    XFILE::CFile::Delete(IMAGE);
  }

  std::shared_ptr<CFakeLibraryBackend> m_backend{std::make_shared<CFakeLibraryBackend>(BACKEND)};
};
} // namespace

TEST_F(TestMediaFile, ReadsAnImageFromTheServerItsBackendDescribes)
{
  m_backend->access = LIBRARIES::Access{"special://temp/", {}, {}};
  const std::string path{CMediaPath::ArtPath(BACKEND, "TestMediaFile-poster.txt")};

  std::vector<uint8_t> content;
  XFILE::CFile file;
  ASSERT_EQ(6, file.LoadFile(path, content));
  EXPECT_EQ("poster", std::string(content.begin(), content.end()));
  EXPECT_TRUE(XFILE::CFile::Exists(path));
  EXPECT_EQ(1, m_backend->accessAsked) << "kept for the session";
}

TEST_F(TestMediaFile, NothingWithoutAnAccessDescription)
{
  const std::string path{CMediaPath::ArtPath(BACKEND, "TestMediaFile-poster.txt")};
  XFILE::CFile file;
  EXPECT_FALSE(file.Open(path));
  EXPECT_FALSE(file.Open("media://backends/library.backend.fake/srv1/items/movie/m1"));
}

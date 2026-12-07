/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "FileItemList.h"
#include "ServiceBroker.h"
#include "filesystem/Directory.h"
#include "filesystem/File.h"
#include "filesystem/IDirectory.h"
#include "profiles/ProfileManager.h"
#include "settings/SettingsComponent.h"
#include "utils/URIUtils.h"

#include <string>
#include <vector>

#include <gtest/gtest.h>

using namespace XFILE;

namespace
{
//! Library nodes of their own, in the profile's library folder under library://<host>/
class TestLibraryDirectory : public ::testing::Test
{
protected:
  void SetUp() override
  {
    const auto& profileManager{*CServiceBroker::GetSettingsComponent()->GetProfileManager()};
    IDirectory::RegisterProfileManager(profileManager);
    m_folder = URIUtils::AddFileToFolder(profileManager.GetLibraryFolder(), HOST);
    CDirectory::Create(m_folder);
  }
  void TearDown() override { CDirectory::RemoveRecursive(m_folder); }

  void Write(const std::string& file, const std::string& xml)
  {
    const std::string path{URIUtils::AddFileToFolder(m_folder, file)};
    CDirectory::Create(URIUtils::GetDirectory(path));
    CFile out;
    ASSERT_TRUE(out.OpenForWrite(path, true));
    out.Write(xml.data(), xml.size());
  }

  static std::vector<std::string> Paths(const CFileItemList& items)
  {
    std::vector<std::string> paths;
    for (const auto& item : items)
      paths.push_back(item->GetPath());
    return paths;
  }

  static constexpr const char* HOST{"test-library-directory"};
  std::string m_folder;
};
} // namespace

TEST_F(TestLibraryDirectory, AnInlineNodeFolderShowsItsNodesInItsPlace)
{
  Write("first.xml", R"(<node order="10" type="folder"><label>First</label></node>)");
  Write("inlined/index.xml", R"(<node order="20" inline="true"><label>Inlined</label></node>)");
  Write("inlined/b.xml", R"(<node order="2" type="folder"><label>B</label></node>)");
  Write("inlined/a.xml", R"(<node order="1" type="folder"><label>A</label></node>)");
  Write("last/index.xml", R"(<node order="30"><label>Last</label></node>)");

  CFileItemList items;
  ASSERT_TRUE(
      CDirectory::GetDirectory("library://test-library-directory/", items, "", DIR_FLAG_DEFAULTS));
  EXPECT_EQ((std::vector<std::string>{"library://test-library-directory/first.xml/",
                                      "library://test-library-directory/inlined/a.xml/",
                                      "library://test-library-directory/inlined/b.xml/",
                                      "library://test-library-directory/last/"}),
            Paths(items));
}

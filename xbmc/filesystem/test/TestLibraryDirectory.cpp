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
#include "library/LibraryManager.h"
#include "library/test/FakeLibraryBackend.h"
#include "media/LibraryItemReference.h"
#include "profiles/ProfileManager.h"
#include "settings/SettingsComponent.h"
#include "utils/URIUtils.h"
#include "utils/Variant.h"

#include <string>
#include <vector>

#include <gtest/gtest.h>

using namespace XFILE;
using KODI::LIBRARIES::TEST::CFakeLibraryBackend;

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

namespace
{
class TestBackendsNode : public TestLibraryDirectory
{
protected:
  void SetUp() override
  {
    TestLibraryDirectory::SetUp();
    auto& manager{CServiceBroker::GetLibraryManager()};
    manager.Register(std::make_shared<CFakeLibraryBackend>(
        "library.backend.fake/v", std::vector<std::string>{"movies", "tvshows", "music"}));
    manager.Register(std::make_shared<CFakeLibraryBackend>("library.backend.fake/m",
                                                           std::vector<std::string>{"movies"}));
    manager.Register(std::make_shared<CFakeLibraryBackend>("library.backend.fake/a",
                                                           std::vector<std::string>{"music"}));
  }
  void TearDown() override
  {
    auto& manager{CServiceBroker::GetLibraryManager()};
    for (const char* id :
         {"library.backend.fake/v", "library.backend.fake/m", "library.backend.fake/a"})
      manager.Unregister(id);
    TestLibraryDirectory::TearDown();
  }

  static std::vector<std::string> List(const std::string& path)
  {
    CFileItemList items;
    CDirectory::GetDirectory(path, items, "", DIR_FLAG_DEFAULTS);
    return Paths(items);
  }
};
} // namespace

TEST_F(TestBackendsNode, ListsTheBackendsOfItsGroup)
{
  Write("backends.xml",
        R"(<node order="10" type="backends" group="video"><label>B</label></node>)");

  // A backend with one content type of the group opens it directly
  EXPECT_EQ((std::vector<std::string>{
                "library://test-library-directory/backends.xml/library.backend.fake/v/",
                "media://backends/library.backend.fake/m/content/movies/"}),
            (List("library://test-library-directory/backends.xml/")));
  EXPECT_EQ((std::vector<std::string>{"media://backends/library.backend.fake/v/content/movies/",
                                      "media://backends/library.backend.fake/v/content/tvshows/"}),
            (List("library://test-library-directory/backends.xml/library.backend.fake/v/")));
  EXPECT_EQ((std::vector<std::string>{"library://test-library-directory/backends.xml/"}),
            (List("library://test-library-directory/")));

  CFileItemList items;
  CDirectory::GetDirectory("library://test-library-directory/backends.xml/", items, "",
                           DIR_FLAG_DEFAULTS);
  ASSERT_EQ(2, items.Size());
  EXPECT_EQ("library.backend.fake/v",
            items[0]->GetProperty(KODI::MEDIA::PROPERTY_BACKEND).asString());
  EXPECT_EQ("library.backend.fake/m",
            items[1]->GetProperty(KODI::MEDIA::PROPERTY_BACKEND).asString());
}

TEST_F(TestBackendsNode, AnInlineNodeListsTheBackendsInItsPlace)
{
  Write("first.xml", R"(<node order="10" type="folder"><label>First</label></node>)");
  Write("backends.xml",
        R"(<node order="20" type="backends" group="audio" inline="true"><label>B</label></node>)");

  EXPECT_EQ((std::vector<std::string>{"library://test-library-directory/first.xml/",
                                      "media://backends/library.backend.fake/v/content/music/",
                                      "media://backends/library.backend.fake/a/content/music/"}),
            (List("library://test-library-directory/")));
}

TEST_F(TestBackendsNode, APinnedBackendListsItsContentTypes)
{
  Write(
      "server.xml",
      R"(<node order="10" type="backends" group="video" backend="library.backend.fake/v"><label>S</label></node>)");

  EXPECT_EQ((std::vector<std::string>{"media://backends/library.backend.fake/v/content/movies/",
                                      "media://backends/library.backend.fake/v/content/tvshows/"}),
            (List("library://test-library-directory/server.xml/")));
}

TEST_F(TestBackendsNode, ABackendShowsOnlyTheContentTypesItHasContentOf)
{
  const auto some{std::make_shared<CFakeLibraryBackend>(
      "library.backend.fake/some", std::vector<std::string>{"movies", "tvshows", "music"})};
  some->hasContentOf[KODI::LIBRARIES::Content::TV_SHOWS] = false;
  some->hasContentOf[KODI::LIBRARIES::Content::SONGS] = false;
  auto& manager{CServiceBroker::GetLibraryManager()};
  manager.Register(some);
  Write("video.xml", R"(<node order="10" type="backends" group="video"><label>V</label></node>)");
  Write("audio.xml", R"(<node order="20" type="backends" group="audio"><label>A</label></node>)");
  const std::vector<std::string> video{List("library://test-library-directory/video.xml/")};
  const std::vector<std::string> audio{List("library://test-library-directory/audio.xml/")};
  manager.Unregister("library.backend.fake/some");

  EXPECT_EQ((std::vector<std::string>{
                "library://test-library-directory/video.xml/library.backend.fake/v/",
                "media://backends/library.backend.fake/m/content/movies/",
                "media://backends/library.backend.fake/some/content/movies/"}),
            video);
  EXPECT_EQ((std::vector<std::string>{"media://backends/library.backend.fake/v/content/music/",
                                      "media://backends/library.backend.fake/a/content/music/"}),
            audio);
}

TEST_F(TestBackendsNode, ANodeWithoutBackendsIsLeftOut)
{
  Write("first.xml", R"(<node order="10" type="folder"><label>First</label></node>)");
  Write(
      "backends.xml",
      R"(<node order="20" type="backends" group="video" backend="library.backend.fake/none"><label>B</label></node>)");

  EXPECT_EQ((std::vector<std::string>{"library://test-library-directory/first.xml/"}),
            (List("library://test-library-directory/")));
}

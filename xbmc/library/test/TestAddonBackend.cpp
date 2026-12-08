/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "FileItemList.h"
#include "library/AddonBackend.h"
#include "library/AddonBackends.h"

#include <gtest/gtest.h>

using namespace KODI;
using namespace KODI::LIBRARIES;

namespace
{
class CFakeConnection : public IAddonBackendConnection
{
public:
  bool List(const std::string& backendId, const ListRequest& request, CFileItemList& items) override
  {
    asked.push_back(backendId);
    items.Add(std::make_shared<CFileItem>("item"));
    return true;
  }
  std::shared_ptr<CFileItem> GetItem(const std::string& backendId,
                                     const MEDIA::ItemReference& reference,
                                     const std::set<Detail>& details) override
  {
    asked.push_back(backendId);
    return std::make_shared<CFileItem>(reference.id);
  }

  std::vector<std::string> asked;
};

//! Has movies only
class CMoviesConnection : public IAddonBackendConnection
{
public:
  bool List(const std::string& backendId, const ListRequest& request, CFileItemList& items) override
  {
    requests.push_back(request);
    if (request.kind.type == MEDIA::TYPE::MOVIE)
      items.Add(std::make_shared<CFileItem>("movie"));
    return true;
  }
  std::shared_ptr<CFileItem> GetItem(const std::string& backendId,
                                     const MEDIA::ItemReference& reference,
                                     const std::set<Detail>& details) override
  {
    return nullptr;
  }

  std::vector<ListRequest> requests;
};
} // namespace

TEST(TestAddonBackend, AnswersOnlyWhileConnected)
{
  CAddonBackend backend{"library.backend.test", "srv1", "Test", "", {"movies"}};
  EXPECT_EQ("library.backend.test/srv1", backend.GetId());

  CFileItemList items;
  EXPECT_FALSE(backend.List({}, items));

  const auto connection{std::make_shared<CFakeConnection>()};
  backend.Connect(connection);
  EXPECT_TRUE(backend.List({}, items));
  EXPECT_EQ(1, items.Size());
  EXPECT_EQ((std::vector<std::string>{"library.backend.test/srv1"}), connection->asked);

  const MEDIA::ItemReference movie{"library.backend.test/srv1", MEDIA::TYPE::MOVIE, "m1"};
  const auto item{backend.GetItem(movie, {})};
  ASSERT_TRUE(item);
  EXPECT_EQ("m1", item->GetLabel());

  backend.Connect(nullptr);
  EXPECT_FALSE(backend.List({}, items));
  EXPECT_FALSE(backend.GetItem(movie, {}));
}

TEST(TestAddonBackend, ShowsItsAddonsNameAndIcon)
{
  const CAddonBackend backend{
      "library.backend.test", "srv1", "Server", "special://home/addons/test/icon.png", {"movies"}};
  EXPECT_EQ("Server", backend.GetName());
  EXPECT_EQ("special://home/addons/test/icon.png", backend.GetIcon());
}

TEST(TestAddonBackend, ContentTypesKodiKnows)
{
  std::vector<std::string> unknown;
  EXPECT_EQ((std::vector<std::string>{"movies", "music"}),
            CAddonBackends::ContentTypesOf(" movies  homevideos music movies", unknown));
  EXPECT_EQ((std::vector<std::string>{"homevideos"}), unknown);
}

TEST(TestAddonBackend, LearnsWhatItHasWhileConnected)
{
  CAddonBackend backend{"library.backend.test", "srv1", "Test", "", {"movies", "tvshows"}};
  const auto connection{std::make_shared<CMoviesConnection>()};
  backend.Connect(connection);
  EXPECT_EQ(std::nullopt, backend.HasContent(Content::MOVIES));

  backend.LearnContent();
  EXPECT_EQ(true, backend.HasContent(Content::MOVIES));
  EXPECT_EQ(false, backend.HasContent(Content::TV_SHOWS));
  // Not of its content types, or not asked
  EXPECT_EQ(std::nullopt, backend.HasContent(Content::MUSIC_VIDEOS));
  EXPECT_EQ(std::nullopt, backend.HasContent(Content::SONGS));
  EXPECT_EQ(std::nullopt, backend.HasContent(Content::SINGLES));
  ASSERT_FALSE(connection->requests.empty());
  for (const auto& request : connection->requests)
    EXPECT_EQ(1, request.sorting.limitEnd);

  backend.Connect(nullptr);
  EXPECT_EQ(std::nullopt, backend.HasContent(Content::MOVIES));
}

TEST(TestAddonBackend, ValidInstanceIds)
{
  EXPECT_TRUE(CAddonBackends::IsValidInstanceId("server-1.user_2"));
  EXPECT_FALSE(CAddonBackends::IsValidInstanceId(""));
  EXPECT_FALSE(CAddonBackends::IsValidInstanceId("123"));
  EXPECT_FALSE(CAddonBackends::IsValidInstanceId("Server"));
  EXPECT_FALSE(CAddonBackends::IsValidInstanceId("a/b"));
  EXPECT_FALSE(CAddonBackends::IsValidInstanceId(std::string(65, 'a')));
}

TEST(TestAddonBackend, IsAvailableWhileConnectedAndOnline)
{
  CAddonBackend backend{"library.backend.test", "srv1", "Test", "", {"movies"}};
  EXPECT_FALSE(backend.IsAvailable());
  backend.Connect(std::make_shared<CFakeConnection>());
  EXPECT_TRUE(backend.IsAvailable());

  EXPECT_TRUE(backend.SetOnline(false));
  EXPECT_FALSE(backend.SetOnline(false));
  EXPECT_FALSE(backend.IsAvailable());
  EXPECT_TRUE(backend.SetOnline(true));
  EXPECT_TRUE(backend.IsAvailable());

  backend.SetOnline(false);
  backend.Connect(std::make_shared<CFakeConnection>());
  EXPECT_TRUE(backend.IsAvailable()) << "registering again starts online";
}

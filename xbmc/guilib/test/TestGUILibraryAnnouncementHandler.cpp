/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "GUIUserMessages.h"
#include "guilib/GUIMessage.h"
#include "guilib/handlers/library/GUILibraryAnnouncementHandler.h"
#include "media/ItemCapabilities.h"
#include "media/LibraryItemReference.h"

#include <memory>
#include <set>
#include <string>

#include <gtest/gtest.h>

using namespace KODI;

namespace
{
const std::string BACKEND{"library.backend.fake/srv1"};

std::shared_ptr<CFileItem> Movie(const std::string& id)
{
  auto item{
      std::make_shared<CFileItem>("media://backends/" + BACKEND + "/items/movie/" + id, false)};
  MEDIA::SetReference(*item, {BACKEND, MEDIA::TYPE::MOVIE, id});
  return item;
}

CGUIMessage Replaced(const std::shared_ptr<CFileItem>& item, const std::string& oldId)
{
  CGUIMessage message(GUI_MSG_NOTIFY_ALL, 0, 0, GUI_MSG_ITEM_REPLACED, 0, item);
  message.SetStringParams({BACKEND, "movie", oldId});
  return message;
}
} // namespace

TEST(TestGUILibraryAnnouncementHandler, ADialogTakesAChangeOfTheItemItShows)
{
  CGUIMessage message(GUI_MSG_NOTIFY_ALL, 0, 0, GUI_MSG_UPDATE_ITEM, 0, Movie("m1"));
  message.SetStringParams({"progress"});
  EXPECT_NE(nullptr, CGUILibraryAnnouncementHandler::LibraryChangeOf(message, *Movie("m1")));
  EXPECT_EQ(nullptr, CGUILibraryAnnouncementHandler::LibraryChangeOf(message, *Movie("m2")));
  EXPECT_EQ(std::set{MEDIA::Capability::PROGRESS},
            CGUILibraryAnnouncementHandler::ChangedAspectsOf(message));
}

TEST(TestGUILibraryAnnouncementHandler, ADialogFollowsTheItemItShowsToTheOneReplacingIt)
{
  const CGUIMessage message{Replaced(Movie("m2"), "m1")};
  const auto changed{CGUILibraryAnnouncementHandler::LibraryChangeOf(message, *Movie("m1"))};
  ASSERT_NE(nullptr, changed);
  EXPECT_EQ((MEDIA::ItemReference{BACKEND, MEDIA::TYPE::MOVIE, "m2"}),
            MEDIA::ReferenceOf(*changed));
  EXPECT_EQ(nullptr, CGUILibraryAnnouncementHandler::LibraryChangeOf(message, *Movie("m2")));
  EXPECT_TRUE(CGUILibraryAnnouncementHandler::ChangedAspectsOf(message).empty());
}

TEST(TestGUILibraryAnnouncementHandler, AnItemOfNoLibraryTakesNoLibraryChange)
{
  const CFileItem file{"/movies/a.mkv", false};
  CGUIMessage message(GUI_MSG_NOTIFY_ALL, 0, 0, GUI_MSG_UPDATE_ITEM, 0,
                      std::make_shared<CFileItem>(file));
  EXPECT_EQ(nullptr, CGUILibraryAnnouncementHandler::LibraryChangeOf(message, file));
}

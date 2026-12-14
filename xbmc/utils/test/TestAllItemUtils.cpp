/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "FileItemList.h"
#include "utils/AllItemUtils.h"

#include <memory>

#include <gtest/gtest.h>

namespace
{
void Fill(CFileItemList& items)
{
  auto parent{std::make_shared<CFileItem>("..")};
  parent->SetFolder(true);
  items.Add(parent);
  items.Add(std::make_shared<CFileItem>("a"));
  items.Add(std::make_shared<CFileItem>("b"));
}
} // namespace

TEST(TestAllItemUtils, AnAllItemIsAFolderWithAPreformattedLabel)
{
  const auto all{KODI::UTILS::CreateAllItem("All", "videodb://tvshows/titles/1/-1/")};
  EXPECT_EQ("All", all->GetLabel());
  EXPECT_EQ("videodb://tvshows/titles/1/-1/", all->GetPath());
  EXPECT_TRUE(all->IsFolder());
  EXPECT_FALSE(all->CanQueue());
  EXPECT_TRUE(all->IsLabelPreformatted());
}

TEST(TestAllItemUtils, AnAllItemOnTopGoesAfterTheParentFolder)
{
  CFileItemList items;
  Fill(items);
  const auto all{KODI::UTILS::CreateAllItem("All", "a/-1/")};
  KODI::UTILS::AddAllItem(items, all, false);

  ASSERT_EQ(4, items.Size());
  EXPECT_EQ(all, items[1]);
  EXPECT_TRUE(all->SortsOnTop());
}

TEST(TestAllItemUtils, AnAllItemOnTheBottomGoesLast)
{
  CFileItemList items;
  Fill(items);
  const auto all{KODI::UTILS::CreateAllItem("All", "a/-1/")};
  KODI::UTILS::AddAllItem(items, all, true);

  ASSERT_EQ(4, items.Size());
  EXPECT_EQ(all, items[3]);
  EXPECT_TRUE(all->SortsOnBottom());
}

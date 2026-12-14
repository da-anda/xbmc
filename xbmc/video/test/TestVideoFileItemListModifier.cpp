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
#include "media/LibraryItemReference.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "utils/ContentNames.h"
#include "utils/ItemProperties.h"
#include "video/VideoInfoTag.h"
#include "video/windows/VideoFileItemListModifier.h"

#include <memory>
#include <string>

#include <gtest/gtest.h>

using namespace KODI;

namespace
{
constexpr const char* SHOW{"media://backends/p/i/items/tvshow/s1/"};

std::shared_ptr<CFileItem> Season(int number, int watched, int unwatched)
{
  auto season{std::make_shared<CFileItem>("Season " + std::to_string(number))};
  season->SetFolder(true);
  season->GetVideoInfoTag()->SetMediaType(MEDIA::TYPE::SEASON);
  season->GetVideoInfoTag()->m_iSeason = number;
  season->SetProperty(ITEM::PROPERTY::WATCHED_EPISODES, watched);
  season->SetProperty(ITEM::PROPERTY::UNWATCHED_EPISODES, unwatched);
  return season;
}
} // namespace

TEST(TestVideoFileItemListModifier, TheSeasonsOfABackendsShowGetAnAllSeasonsItem)
{
  const auto settings{CServiceBroker::GetSettingsComponent()->GetSettings()};
  const bool showAllItems{settings->GetBool(CSettings::SETTING_VIDEOLIBRARY_SHOWALLITEMS)};
  settings->SetBool(CSettings::SETTING_VIDEOLIBRARY_SHOWALLITEMS, true);

  CFileItemList items{SHOW};
  MEDIA::SetReference(items, {"p/i", MEDIA::TYPE::TV_SHOW, "s1"});
  items.SetContent(MEDIA::CONTENT::SEASONS);
  items.SetArt("poster", "show-poster.jpg");
  items.Add(Season(1, 2, 1));
  items.Add(Season(2, 0, 3));

  CVideoFileItemListModifier modifier;
  ASSERT_TRUE(modifier.CanModify(items));
  modifier.Modify(items);

  ASSERT_EQ(3, items.Size());
  std::shared_ptr<CFileItem> allSeasons;
  for (const auto& item : items)
  {
    if (item->GetVideoInfoTag()->m_iSeason == -1)
      allSeasons = item;
  }
  ASSERT_TRUE(allSeasons);
  EXPECT_EQ("media://backends/p/i/items/tvshow/s1/within/episode/", allSeasons->GetPath());
  EXPECT_TRUE(allSeasons->IsFolder());
  EXPECT_EQ(-1, allSeasons->GetVideoInfoTag()->m_iSeason);
  EXPECT_EQ(2, allSeasons->GetProperty(ITEM::PROPERTY::WATCHED_EPISODES).asInteger());
  EXPECT_EQ(4, allSeasons->GetProperty(ITEM::PROPERTY::UNWATCHED_EPISODES).asInteger());
  EXPECT_EQ("show-poster.jpg", allSeasons->GetArt("poster"));

  settings->SetBool(CSettings::SETTING_VIDEOLIBRARY_SHOWALLITEMS, showAllItems);
}

TEST(TestVideoFileItemListModifier, OnlyTheSeasonsOfABackendsShowGetAnAllSeasonsItem)
{
  CVideoFileItemListModifier modifier;
  CFileItemList episodes{"media://backends/p/i/items/season/se1/"};
  MEDIA::SetReference(episodes, {"p/i", MEDIA::TYPE::SEASON, "se1"});
  episodes.SetContent(MEDIA::CONTENT::EPISODES);
  EXPECT_FALSE(modifier.CanModify(episodes));

  CFileItemList allEpisodes{"media://backends/p/i/items/tvshow/s1/within/episode/"};
  MEDIA::SetReference(allEpisodes, {"p/i", MEDIA::TYPE::TV_SHOW, "s1"});
  allEpisodes.SetContent(MEDIA::CONTENT::EPISODES);
  EXPECT_FALSE(modifier.CanModify(allEpisodes));

  EXPECT_FALSE(modifier.CanModify(CFileItemList{"media://backends/p/i/content/tvshows/titles/"}));
}

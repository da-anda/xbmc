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
#include "music/windows/MusicFileItemListModifier.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "utils/ContentNames.h"

#include <memory>

#include <gtest/gtest.h>

using namespace KODI;

TEST(TestMusicFileItemListModifier, TheAlbumsOfABackendsPersonGetAnAllAlbumsItem)
{
  const auto settings{CServiceBroker::GetSettingsComponent()->GetSettings()};
  const bool showAllItems{settings->GetBool(CSettings::SETTING_MUSICLIBRARY_SHOWALLITEMS)};
  settings->SetBool(CSettings::SETTING_MUSICLIBRARY_SHOWALLITEMS, true);

  CFileItemList items{"media://backends/p/i/content/music/person/a1/"};
  MEDIA::SetReference(items, {"p/i", MEDIA::TYPE::PERSON, "a1"});
  items.SetContent(MEDIA::CONTENT::ALBUMS);
  items.Add(std::make_shared<CFileItem>("Album 1"));
  items.Add(std::make_shared<CFileItem>("Album 2"));

  CMusicFileItemListModifier modifier;
  ASSERT_TRUE(modifier.CanModify(items));
  modifier.Modify(items);

  ASSERT_EQ(3, items.Size());
  bool found{false};
  for (const auto& item : items)
  {
    if (item->GetPath() == "media://backends/p/i/items/person/a1/within/song/")
    {
      found = true;
      EXPECT_TRUE(item->IsFolder());
    }
  }
  EXPECT_TRUE(found);

  CFileItemList songs{"media://backends/p/i/items/album/al1/"};
  MEDIA::SetReference(songs, {"p/i", MEDIA::TYPE::ALBUM, "al1"});
  songs.SetContent(MEDIA::CONTENT::SONGS);
  EXPECT_FALSE(modifier.CanModify(songs));

  settings->SetBool(CSettings::SETTING_MUSICLIBRARY_SHOWALLITEMS, showAllItems);
}

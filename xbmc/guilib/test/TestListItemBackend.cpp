/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "GUIInfoManager.h"
#include "ServiceBroker.h"
#include "guilib/guiinfo/GUIInfo.h"
#include "guilib/guiinfo/GUIInfoLabels.h"
#include "guilib/guiinfo/LibraryGUIInfo.h"
#include "library/DatabaseBackend.h"
#include "library/LibraryManager.h"
#include "library/LibraryVariants.h"
#include "library/test/FakeLibraryBackend.h"
#include "media/LibraryItemReference.h"
#include "music/tags/MusicInfoTag.h"
#include "video/VideoInfoTag.h"
#include "video/VideoManagerTypes.h"

#include <chrono>
#include <memory>
#include <string>
#include <thread>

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

bool Condition(const CFileItem& item, int info, const std::string& parameter = {})
{
  bool value{false};
  EXPECT_TRUE(CLibraryGUIInfo{}.GetBool(value, &item, 0, CGUIInfo(info, parameter)));
  return value;
}

std::string Label(const CFileItem& item, int info, const std::string& parameter)
{
  std::string value{"unset"};
  EXPECT_TRUE(CLibraryGUIInfo{}.GetLabel(value, &item, 0, CGUIInfo(info, parameter), nullptr));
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
  LIBRARIES::CDatabaseBackend::NameItem(item);
  EXPECT_EQ("database/video", Label(item, LISTITEM_BACKEND));
  EXPECT_EQ("database", Label(item, LISTITEM_BACKEND_PROVIDER));
}

TEST(TestListItemBackend, AnItemOfNoLibraryHasNone)
{
  const CFileItem item{"/movies/a.mkv", false};
  EXPECT_EQ("", Label(item, LISTITEM_BACKEND));
  EXPECT_EQ("", Label(item, LISTITEM_BACKEND_NAME));
}

TEST(TestListItemBackend, TheLibraryPathListsALocalItemsChildren)
{
  CFileItem show{"videodb://inprogresstvshows/7/", true};
  show.GetVideoInfoTag()->SetMediaType(MEDIA::TYPE::TV_SHOW);
  show.GetVideoInfoTag()->m_iDbId = 7;
  LIBRARIES::CDatabaseBackend::NameItem(show);
  EXPECT_EQ("videodb://tvshows/titles/7/", Label(show, LISTITEM_LIBRARY_PATH));

  CFileItem season{"videodb://tvshows/titles/7/2/", true};
  season.GetVideoInfoTag()->SetMediaType(MEDIA::TYPE::SEASON);
  season.GetVideoInfoTag()->m_iDbId = 30;
  season.GetVideoInfoTag()->m_iIdShow = 7;
  season.GetVideoInfoTag()->m_iSeason = 2;
  LIBRARIES::CDatabaseBackend::NameItem(season);
  EXPECT_EQ("videodb://tvshows/titles/7/2/", Label(season, LISTITEM_LIBRARY_PATH));

  CFileItem album{"special://skin/playlists/random_albums.xsp/12/", true};
  album.GetMusicInfoTag()->SetDatabaseId(12, MEDIA::TYPE::ALBUM);
  LIBRARIES::CDatabaseBackend::NameItem(album);
  EXPECT_EQ("musicdb://albums/12/", Label(album, LISTITEM_LIBRARY_PATH));

  CFileItem movie{"videodb://movies/titles/1", false};
  movie.GetVideoInfoTag()->SetMediaType(MEDIA::TYPE::MOVIE);
  movie.GetVideoInfoTag()->m_iDbId = 1;
  LIBRARIES::CDatabaseBackend::NameItem(movie);
  EXPECT_EQ("", Label(movie, LISTITEM_LIBRARY_PATH));
}

TEST(TestListItemBackend, TheLibraryPathOfABackendItemIsItsIdentity)
{
  CFileItem set{"media://movies/set/", true};
  MEDIA::SetReference(set, {"library.backend.fake/1", MEDIA::TYPE::VIDEO_COLLECTION, "s1"});
  EXPECT_EQ("media://backends/library.backend.fake/1/items/set/s1/",
            Label(set, LISTITEM_LIBRARY_PATH));
}

TEST(TestListItemBackend, AnItemShowsItIsUpdatingOnlyOnceItTakes)
{
  auto& manager{CServiceBroker::GetLibraryManager()};
  const auto backend{
      std::make_shared<LIBRARIES::TEST::CFakeLibraryBackend>("library.backend.fake/3")};
  backend->capabilities = {MEDIA::Capability::USER_RATING};
  manager.Register(backend);
  const auto item{
      std::make_shared<CFileItem>("media://backends/library.backend.fake/3/items/movie/m1", false)};
  MEDIA::SetReference(*item, {"library.backend.fake/3", MEDIA::TYPE::MOVIE, "m1"});
  LIBRARIES::ItemChanges changes;
  changes.userRating = 7;
  ASSERT_TRUE(manager.UpdateItem(*item, changes));

  CGUIInfoManager infoManager;
  const auto isUpdating{[&infoManager, &item](const std::string& aspect)
                        {
                          return infoManager.EvaluateBool("ListItem.IsUpdating(" + aspect + ")",
                                                          0, item);
                        }};
  EXPECT_FALSE(isUpdating("userrating")) << "not before a quarter of a second";
  std::this_thread::sleep_for(std::chrono::milliseconds{300});
  const bool rating{isUpdating("userrating")};
  const bool art{isUpdating("chooseart")};
  manager.Unregister("library.backend.fake/3");

  EXPECT_TRUE(rating);
  EXPECT_FALSE(art);
}

TEST(TestListItemBackend, AVariantOfAnyTypeShowsItsLabelsAndWhetherItIsTheDefault)
{
  CFileItem song{"media://backends/library.backend.fake/1/items/song/s1/variant/s1-flac", false};
  MEDIA::SetReference(song, {"library.backend.fake/1", MEDIA::TYPE::SONG, "s1-flac"});
  LIBRARIES::SetVariantOf(song, "s1");
  LIBRARIES::SetLabels(song, {{"release", "Vinyl"}, {"edition", "Remaster"}});
  LIBRARIES::SetDefaultVariant(song, true);
  EXPECT_EQ("Remaster · Vinyl", Label(song, LISTITEM_VARIANT_NAME)) << "in declared order";
  EXPECT_TRUE(Condition(song, LISTITEM_IS_DEFAULT_VARIANT));
  EXPECT_FALSE(Condition(song, LISTITEM_HAS_RELATIONS, "variants"));

  CFileItem album{"media://backends/library.backend.fake/1/items/album/a1/", true};
  MEDIA::SetReference(album, {"library.backend.fake/1", MEDIA::TYPE::ALBUM, "a1"});
  LIBRARIES::SetHasVariants(album, true);
  EXPECT_TRUE(Condition(album, LISTITEM_HAS_RELATIONS, "variants"));
  EXPECT_EQ("", Label(album, LISTITEM_VARIANT_NAME));
}

TEST(TestListItemBackend, ALocalVersionShowsAsAVariant)
{
  CFileItem version{"videodb://movies/titles/1/1/5", false};
  CVideoInfoTag& tag{*version.GetVideoInfoTag()};
  tag.SetMediaType(MEDIA::TYPE::MOVIE);
  tag.GetAssetInfo().SetTitle("Extended Edition");
  tag.GetAssetInfo().SetType(VideoAssetType::VERSION);
  tag.GetAssetInfo().SetId(VIDEO_VERSION_ID_DEFAULT);
  tag.SetHasVideoVersions(true);
  EXPECT_EQ("Extended Edition", Label(version, LISTITEM_VARIANT_NAME));
  EXPECT_TRUE(Condition(version, LISTITEM_IS_DEFAULT_VARIANT));
}

TEST(TestListItemBackend, AnItemTellsItsRelations)
{
  CFileItem movie{"media://backends/library.backend.fake/1/items/movie/m1", false};
  MEDIA::SetReference(movie, {"library.backend.fake/1", MEDIA::TYPE::MOVIE, "m1"});
  EXPECT_FALSE(Condition(movie, LISTITEM_HAS_RELATIONS, "set"));
  EXPECT_FALSE(Condition(movie, LISTITEM_HAS_RELATIONS));

  MEDIA::SetHolders(movie, {{"library.backend.fake/1", MEDIA::TYPE::VIDEO_COLLECTION, "c1"}});
  EXPECT_TRUE(Condition(movie, LISTITEM_HAS_RELATIONS, "set"));
  EXPECT_TRUE(Condition(movie, LISTITEM_HAS_RELATIONS, "sequel,set"));
  EXPECT_TRUE(Condition(movie, LISTITEM_HAS_RELATIONS));
  EXPECT_EQ("media://backends/library.backend.fake/1/items/movie/m1/relations/?relation=set",
            Label(movie, LISTITEM_RELATIONS, "set"));
  EXPECT_EQ("media://backends/library.backend.fake/1/items/movie/m1/relations/",
            Label(movie, LISTITEM_RELATIONS, ""));

  EXPECT_EQ("", Label(CFileItem{"/movies/a.mkv", false}, LISTITEM_RELATIONS, "set"))
      << "an item of no library has none";
}

TEST(TestListItemBackend, ASkinAsksForTheRelationsItNames)
{
  const auto season{std::make_shared<CFileItem>(
      "media://backends/library.backend.fake/1/items/season/s1", true)};
  MEDIA::SetReference(*season, {"library.backend.fake/1", MEDIA::TYPE::SEASON, "s1"});
  MEDIA::SetHolders(*season, {{"library.backend.fake/1", MEDIA::TYPE::TV_SHOW, "t1"}});

  CGUIInfoManager infoManager;
  EXPECT_TRUE(infoManager.EvaluateBool("ListItem.HasRelations(tvshow)", 0, season));
  EXPECT_FALSE(infoManager.EvaluateBool("ListItem.HasRelations(set)", 0, season));
}

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "FileItemList.h"
#include "library/LibraryVariants.h"
#include "media/LibraryItemReference.h"
#include "media/LibraryItemSource.h"
#include "video/VideoInfoTag.h"
#include "video/VideoManagerTypes.h"

#include <memory>
#include <string>

#include <gtest/gtest.h>

using namespace KODI;
using namespace KODI::LIBRARIES;

namespace
{
constexpr char BACKEND[]{"library.backend.fake/srv1"};

std::shared_ptr<CFileItem> Movie(const std::string& id)
{
  auto item{std::make_shared<CFileItem>("First Contact")};
  MEDIA::SetReference(*item, {BACKEND, MEDIA::TYPE::MOVIE, id});
  CVideoInfoTag& tag{*item->GetVideoInfoTag()};
  tag.SetMediaType(MEDIA::TYPE::MOVIE);
  tag.SetTitle("First Contact");
  tag.SetPlot("The Borg");
  tag.SetDuration(6000);
  SetHasVariants(*item, true);
  item->SetArt("poster", "poster.jpg");
  item->SetArt("fanart", "fanart.jpg");
  MEDIA::SetSource(*item, {"src-" + id, MEDIA::SourceKind::FILE, ""});
  return item;
}

std::shared_ptr<CFileItem> Variant(const std::string& itemId,
                                   const std::string& id,
                                   const std::string& edition)
{
  auto variant{std::make_shared<CFileItem>()};
  MEDIA::SetReference(*variant, {BACKEND, MEDIA::TYPE::MOVIE, id});
  SetVariantOf(*variant, itemId);
  MEDIA::SetSource(*variant, {"src-" + id, MEDIA::SourceKind::FILE, ""});
  SetLabels(*variant, {{"edition", edition}});
  return variant;
}
} // namespace

TEST(TestLibraryVariants, AVariantIsListedInPlaceOfItsItem)
{
  CFileItemList items;
  items.Add(Movie("m1"));
  auto theatrical{Variant("m1", "m1-th", "Theatrical")};
  SetDefaultVariant(*theatrical, true);
  items.Add(theatrical);
  auto cut{Variant("m1", "m1-dc", "Director's Cut")};
  cut->GetVideoInfoTag()->SetDuration(6600);
  cut->GetVideoInfoTag()->SetPlayCount(2);
  cut->GetVideoInfoTag()->SetMPAARating("R");
  cut->SetArt("poster", "dc-poster.jpg");
  items.Add(cut);
  auto other{Movie("m2")};
  SetHasVariants(*other, false);
  items.Add(other);

  ListVariantsInPlace(items);
  ASSERT_EQ(3, items.Size()) << "the variants of m1 in its place, m2 as it is";
  EXPECT_EQ("m1-th", MEDIA::ReferenceOf(*items[0])->id);
  EXPECT_EQ("m1-dc", MEDIA::ReferenceOf(*items[1])->id);
  EXPECT_EQ("m2", MEDIA::ReferenceOf(*items[2])->id);

  const CFileItem& dc{*items[1]};
  const CVideoInfoTag& tag{*dc.GetVideoInfoTag()};
  EXPECT_EQ("First Contact", dc.GetLabel()) << "taken from its item";
  EXPECT_EQ("First Contact", tag.m_strTitle);
  EXPECT_EQ("The Borg", tag.m_strPlot);
  EXPECT_EQ("R", tag.m_strMPAARating) << "its own";
  EXPECT_EQ("m1", VariantOf(dc));
  EXPECT_EQ("src-m1-dc", MEDIA::SourceOf(dc)->id) << "its own";
  EXPECT_EQ(6600u, tag.GetDuration());
  EXPECT_EQ(2, tag.GetPlayCount());
  EXPECT_EQ("dc-poster.jpg", dc.GetArt("poster"));
  EXPECT_EQ("fanart.jpg", dc.GetArt("fanart"));
  EXPECT_EQ((VariantLabels{{"edition", "Director's Cut"}}), LabelsOf(dc));
  EXPECT_FALSE(HasVariants(dc)) << "a variant has no variants";
  EXPECT_FALSE(IsDefaultVariant(dc));

  const CVideoInfoTag& th{*items[0]->GetVideoInfoTag()};
  EXPECT_EQ(6000u, th.GetDuration()) << "its item's runtime, having none of its own";
  EXPECT_EQ(0, th.GetPlayCount()) << "its own play state, not its item's";
  EXPECT_TRUE(IsDefaultVariant(*items[0]));
}

TEST(TestLibraryVariants, AnItemWithVariantsIsNoVariant)
{
  // A backend naming an item with variants of its own as a variant of another
  CFileItemList items;
  auto movie{Movie("m1")};
  SetVariantOf(*movie, "m1-4k");
  items.Add(movie);
  items.Add(Variant("m1", "m1-th", "Theatrical"));
  items.Add(Variant("m1", "m1-4k", "Theatrical"));

  EXPECT_FALSE(VariantOf(*movie));
  ListVariantsInPlace(items);
  EXPECT_EQ(2, items.Size()) << "its variants are listed, not left out with it";
}

TEST(TestLibraryVariants, SkinsSeeTheDeclaredLabelsInOrderAndTheDefault)
{
  CFileItem variant{*Variant("m1", "m1-dc", "Director's Cut")};
  SetLabels(variant,
            {{"release", "Blu-ray Remux"}, {"edition", "Director's Cut"}, {"region", "EU"}});
  ShowVariantData(variant);
  const CVideoInfoTag& tag{*variant.GetVideoInfoTag()};
  EXPECT_EQ("Director's Cut · Blu-ray Remux", tag.GetAssetInfo().GetTitle())
      << "the types movies declare, in their order; others left out";
  EXPECT_EQ(VideoAssetType::VERSION, tag.GetAssetInfo().GetType());
  EXPECT_NE(VIDEO_VERSION_ID_DEFAULT, tag.GetAssetInfo().GetId());

  SetDefaultVariant(variant, true);
  ShowVariantData(variant);
  EXPECT_EQ(VIDEO_VERSION_ID_DEFAULT, tag.GetAssetInfo().GetId());
  EXPECT_TRUE(tag.IsDefaultVideoVersion());

  const auto movie{Movie("m1")};
  ShowVariantData(*movie);
  EXPECT_TRUE(movie->GetVideoInfoTag()->HasVideoVersions());
  EXPECT_EQ(VideoAssetType::UNKNOWN, movie->GetVideoInfoTag()->GetAssetInfo().GetType())
      << "an item isn't a version";
}

TEST(TestLibraryVariants, AnAnswerWithoutVariantsStaysAsItIs)
{
  CFileItemList items;
  items.Add(Movie("m1"));
  items.Add(Variant("m9", "m9-dc", "Director's Cut"));
  ListVariantsInPlace(items);
  ASSERT_EQ(1, items.Size()) << "a variant without its item is left out";
  EXPECT_EQ("m1", MEDIA::ReferenceOf(*items[0])->id);
  EXPECT_TRUE(HasVariants(*items[0]));
}

TEST(TestLibraryVariants, AVariantsOwnValuesComeBeforeItsItems)
{
  const auto movie{Movie("m1")};
  auto special{Variant("m1", "m1-se", "Special Edition")};
  special->SetLabel("First Contact: Special Edition");
  CVideoInfoTag& own{*special->GetVideoInfoTag()};
  own.SetTitle("First Contact: Special Edition");
  own.SetPlot("The Borg, with added scenes");
  own.SetPremieredFromDBDate("2001-11-06");

  const auto shown{CompleteVariant(*movie, *special)};
  const CVideoInfoTag& tag{*shown->GetVideoInfoTag()};
  EXPECT_EQ("First Contact: Special Edition", shown->GetLabel());
  EXPECT_EQ("First Contact: Special Edition", tag.m_strTitle);
  EXPECT_EQ("The Borg, with added scenes", tag.m_strPlot);
  EXPECT_EQ(2001, tag.GetYear());
  EXPECT_EQ(6000u, tag.GetDuration()) << "its item's, having none of its own";
}

namespace
{
std::shared_ptr<CFileItem> Played(const std::string& id,
                                  const std::string& edition,
                                  int playCount,
                                  const std::string& lastPlayed = {})
{
  auto variant{Variant("m1", id, edition)};
  if (edition.empty())
    SetLabels(*variant, {});
  CVideoInfoTag& tag{*variant->GetVideoInfoTag()};
  tag.SetPlayCount(playCount);
  if (!lastPlayed.empty())
    tag.m_lastPlayed.SetFromDBDateTime(lastPlayed);
  return variant;
}
} // namespace

TEST(TestLibraryVariants, AnItemIsWatchedWhenAnyCopyOfEachEditionIs)
{
  auto movie{Movie("m1")};
  ShowProgressOfVariants(*movie, {Played("m1-4k", "Theatrical", 0),
                                  Played("m1-hd", "Theatrical", 2, "2026-12-01 20:00:00")});
  const CVideoInfoTag& tag{*movie->GetVideoInfoTag()};
  EXPECT_EQ(2, tag.GetPlayCount()) << "one edition, watched in one of its copies";
  EXPECT_EQ("2026-12-01 20:00:00", tag.m_lastPlayed.GetAsDBDateTime());
  EXPECT_EQ(1, movie->GetProperty("total").asInteger());
  EXPECT_EQ(1, movie->GetProperty("watched").asInteger());
  EXPECT_FALSE(movie->IsResumable());

  auto unlabelled{Movie("m1")};
  ShowProgressOfVariants(*unlabelled, {Played("m1-4k", "", 1), Played("m1-hd", "", 0)});
  EXPECT_EQ(1, unlabelled->GetVideoInfoTag()->GetPlayCount())
      << "variants without an edition are one edition";
}

TEST(TestLibraryVariants, AnItemWithAnEditionNotWatchedIsPartlyWatched)
{
  auto movie{Movie("m1")};
  movie->SetFolder(true);
  ShowProgressOfVariants(*movie,
                         {Played("m1-th", "Theatrical", 1), Played("m1-dc", "Director's Cut", 0)});
  EXPECT_EQ(0, movie->GetVideoInfoTag()->GetPlayCount()) << "as a set, until all are watched";
  EXPECT_EQ(2, movie->GetProperty("total").asInteger());
  EXPECT_EQ(1, movie->GetProperty("watched").asInteger());
  EXPECT_EQ(1, movie->GetProperty("unwatched").asInteger());
  EXPECT_TRUE(movie->IsResumable()) << "partly watched, as a set shows it";
}

TEST(TestLibraryVariants, AnItemResumesTheVariantInProgressPlayedLast)
{
  auto earlier{Played("m1-th", "Theatrical", 0, "2026-12-01 20:00:00")};
  earlier->GetVideoInfoTag()->SetResumePoint(600.0, 6000.0, "");
  auto later{Played("m1-dc", "Director's Cut", 0, "2026-12-02 20:00:00")};
  later->GetVideoInfoTag()->SetResumePoint(1200.0, 6600.0, "");

  auto movie{Movie("m1")};
  movie->GetVideoInfoTag()->SetResumePoint(60.0, 6000.0, "");
  ShowProgressOfVariants(*movie, {earlier, later});
  EXPECT_EQ(1200.0, movie->GetVideoInfoTag()->GetResumePoint().timeInSeconds);
  EXPECT_EQ(2, movie->GetProperty("inprogress").asInteger());

  auto none{Movie("m1")};
  none->GetVideoInfoTag()->SetResumePoint(60.0, 6000.0, "");
  ShowProgressOfVariants(*none, {Played("m1-th", "Theatrical", 1)});
  EXPECT_FALSE(none->GetVideoInfoTag()->GetResumePoint().IsPartWay())
      << "none of its variants is in progress";
}

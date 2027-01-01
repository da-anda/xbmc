/*
 *  Copyright (C) 2027 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "library/LibraryRelated.h"
#include "library/LibraryVariants.h"
#include "media/LibraryItemReference.h"
#include "media/MediaType.h"

#include <gtest/gtest.h>

using namespace KODI;
using namespace KODI::LIBRARIES;

TEST(TestLibraryRelated, ARelationFilterNamesNoItemTypeAsARelatedType)
{
  // Holder types and related types share the filter of an item's relations
  for (int i = static_cast<int>(MEDIA::TYPE::NONE) + 1; i < static_cast<int>(MEDIA::TYPE::CUSTOM);
       ++i)
  {
    const std::string& name{MEDIA::NameOf(static_cast<MEDIA::TYPE>(i))};
    const RelatedTypeInfo* related{FindRelatedType(name)};
    EXPECT_TRUE(!related || related->owned) << name;
  }
}

TEST(TestLibraryRelated, AnItemHasTheRelationsItCarries)
{
  CFileItem episode{"media://backends/p/i/items/episode/e1", false};
  MEDIA::SetReference(episode, {"p/i", MEDIA::TYPE::EPISODE, "e1"});
  EXPECT_FALSE(HasRelations(episode));

  MEDIA::SetHolders(episode, {{"p/i", MEDIA::TYPE::SEASON, "se1"}});
  EXPECT_TRUE(HasRelations(episode));
  EXPECT_TRUE(HasRelations(episode, {"season"}));
  EXPECT_FALSE(HasRelations(episode, {"tvshow"}));
  EXPECT_TRUE(HasRelations(episode, {"tvshow", "season"}));
  EXPECT_FALSE(HasRelations(episode, {"sequel"}));

  SetHasRelated(episode, true);
  EXPECT_TRUE(HasRelations(episode, {"related"}));
  EXPECT_TRUE(HasRelations(episode, {"sequel"})) << "its related items may be sequels";
  EXPECT_FALSE(HasRelations(episode, {"extras"}));
  EXPECT_FALSE(HasRelations(episode, {"trailer"}));

  SetHasExtras(episode, true);
  EXPECT_TRUE(HasRelations(episode, {"extras"}));
  EXPECT_TRUE(HasRelations(episode, {"trailer"}));
  EXPECT_FALSE(HasRelations(episode, {"variants"}));
  SetHasVariants(episode, true);
  EXPECT_TRUE(HasRelations(episode, {"variants"}));
}

TEST(TestLibraryRelated, AnItemListedForARelationTellsIt)
{
  CFileItem set{"media://backends/p/i/items/set/c1/", true};
  EXPECT_FALSE(RelationOf(set));
  SetRelation(set, "set");
  EXPECT_EQ("set", RelationOf(set));
}

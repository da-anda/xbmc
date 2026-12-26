/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "addons/PluginSource.h"
#include "addons/Repository.h"
#include "addons/addoninfo/AddonInfoBuilder.h"
#include "addons/addoninfo/AddonType.h"
#include "utils/XBMCTinyXML2.h"

#include <string>

#include <gtest/gtest.h>

using namespace ADDON;

namespace
{
CPluginSource PluginOf(const std::string& extension)
{
  const std::string xml{R"xml(<addon id="plugin.video.test" name="Test" version="1.0.0"
                                     provider-name="Team Kodi">
  <extension point="xbmc.python.pluginsource" library="default.py">
    <provides>video</provides>)xml" +
                        extension + R"xml(
  </extension>
</addon>)xml"};
  CXBMCTinyXML2 doc;
  EXPECT_TRUE(doc.Parse(xml));
  const AddonInfoPtr info{CAddonInfoBuilder::Generate(doc.RootElement(), RepositoryDirInfo{})};
  return CPluginSource{info, AddonType::PLUGIN};
}
} // namespace

TEST(TestPluginSource, APluginWithoutADeclarationDeclaresNothing)
{
  EXPECT_FALSE(PluginOf("").DeclaredCapabilities().has_value());
}

TEST(TestPluginSource, ACapabilityComesWithItsMembers)
{
  EXPECT_EQ(PluginOf(R"(<capability type="progress"/>)").DeclaredCapabilities(),
            "progress markfinished markunfinished resume clearposition");
}

TEST(TestPluginSource, WithoutRemovesAMember)
{
  EXPECT_EQ(PluginOf(R"(<capability type="progress">
                          <without type="markunfinished"/>
                        </capability>)")
                .DeclaredCapabilities(),
            "progress markfinished resume clearposition");
}

TEST(TestPluginSource, UnknownNamesAreIgnored)
{
  EXPECT_EQ(PluginOf(R"(<capability type="teleport"/>
                        <capability type="progress">
                          <without type="markunknown"/>
                          <with type="markfinished"/>
                        </capability>)")
                .DeclaredCapabilities(),
            "progress markfinished markunfinished resume clearposition");
}

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "ServiceBroker.h"
#include "interfaces/info/CoreConditions.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"

#include <gtest/gtest.h>

using INFO::CORE_CONDITIONS::Holds;

TEST(TestCoreConditions, ABooleanSettingAndItsNegation)
{
  const auto settings{CServiceBroker::GetSettingsComponent()->GetSettings()};
  const bool songArtists{settings->GetBool(CSettings::SETTING_MUSICLIBRARY_SHOWCOMPILATIONARTISTS)};
  for (const bool on : {true, false})
  {
    settings->SetBool(CSettings::SETTING_MUSICLIBRARY_SHOWCOMPILATIONARTISTS, on);
    EXPECT_EQ(on, Holds("System.GetBool(musiclibrary.showcompilationartists)"));
    EXPECT_EQ(!on, Holds(" ! system.getbool( musiclibrary.showcompilationartists ) "));
  }
  settings->SetBool(CSettings::SETTING_MUSICLIBRARY_SHOWCOMPILATIONARTISTS, songArtists);
}

TEST(TestCoreConditions, WhatItDoesntAnswer)
{
  EXPECT_FALSE(Holds("System.GetBool(no.such.setting)"));
  EXPECT_FALSE(Holds("System.GetBool(musiclibrary.albumartistsonly"));
  EXPECT_FALSE(Holds("Window.IsActive(home)"));
  EXPECT_FALSE(Holds(""));
  EXPECT_FALSE(Holds("!"));
}

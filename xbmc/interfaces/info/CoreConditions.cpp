/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "CoreConditions.h"

#include "ServiceBroker.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "settings/lib/Setting.h"
#include "utils/StringUtils.h"

#include <memory>
#include <string>

namespace INFO::CORE_CONDITIONS
{
namespace
{
constexpr std::string_view GET_BOOL{"system.getbool("};

std::optional<bool> SettingIsOn(std::string_view id)
{
  const auto settings{CServiceBroker::GetSettingsComponent()->GetSettings()};
  const std::shared_ptr<const CSetting> setting{settings->GetSetting(std::string{id})};
  if (!setting || setting->GetType() != SettingType::Boolean)
    return std::nullopt;
  return settings->GetBool(std::string{id});
}
} // namespace

std::optional<bool> Holds(std::string_view condition)
{
  std::string trimmed{condition};
  StringUtils::Trim(trimmed);
  const bool negated{!trimmed.empty() && trimmed.front() == '!'};
  if (negated)
  {
    trimmed.erase(0, 1);
    StringUtils::TrimLeft(trimmed);
  }

  if (!StringUtils::StartsWithNoCase(trimmed, GET_BOOL) || trimmed.back() != ')')
    return std::nullopt;
  std::string id{trimmed.substr(GET_BOOL.size(), trimmed.size() - GET_BOOL.size() - 1)};
  StringUtils::Trim(id);
  const std::optional<bool> on{SettingIsOn(id)};
  if (!on)
    return std::nullopt;
  return *on != negated;
}

} // namespace INFO::CORE_CONDITIONS

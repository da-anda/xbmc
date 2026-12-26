/*
 *  Copyright (C) 2005-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "PluginSource.h"

#include "ServiceBroker.h"
#include "URL.h"
#include "addons/AddonManager.h"
#include "addons/addoninfo/AddonInfo.h"
#include "addons/addoninfo/AddonType.h"
#include "media/ItemCapabilities.h"
#include "utils/StringUtils.h"
#include "utils/log.h"

#include <algorithm>
#include <map>
#include <memory>
#include <mutex>
#include <utility>

namespace ADDON
{
namespace
{
std::vector<KODI::MEDIA::CapabilityDeclaration> CapabilitiesOf(const CAddonExtensions& extension)
{
  std::vector<KODI::MEDIA::CapabilityDeclaration> declarations;
  for (const auto& [name, values] : extension.GetValues())
  {
    if (name == "capability")
      declarations.push_back({values.GetValue("capability@type").asString(), {}, {}});
  }
  for (const auto& [_, element] : extension.GetElements("capability"))
  {
    const std::string type{element.GetValue("@type").asString()};
    const auto declaration{
        std::ranges::find(declarations, type, &KODI::MEDIA::CapabilityDeclaration::type)};
    if (declaration == declarations.end())
      continue;
    for (const auto& [name, values] : element.GetValues())
    {
      if (name == "with")
        declaration->with.push_back(values.GetValue("with@type").asString());
      else if (name == "without")
        declaration->without.push_back(values.GetValue("without@type").asString());
    }
  }
  return declarations;
}

//! The capabilities \p extension declares, separated by spaces; empty if it declares none
std::optional<std::string> CapabilitiesDeclaredIn(const CAddonExtensions& extension,
                                                  const std::string& addonId)
{
  const std::vector<KODI::MEDIA::CapabilityDeclaration> declarations{CapabilitiesOf(extension)};
  if (declarations.empty())
    return {};

  std::vector<std::string> ignored;
  std::vector<std::string> names;
  for (const KODI::MEDIA::Capability capability : KODI::MEDIA::Declared(declarations, ignored))
    names.emplace_back(KODI::MEDIA::NameOf(capability));
  if (!ignored.empty())
    CLog::Log(LOGDEBUG, "Plugin {} declares capabilities Kodi doesn't know here: {}", addonId,
              StringUtils::Join(ignored, " "));
  return StringUtils::Join(names, " ");
}
} // namespace

CPluginSource::CPluginSource(const AddonInfoPtr& addonInfo, AddonType addonType)
  : CAddon(addonInfo, addonType)
{
  std::string provides = addonInfo->Type(addonType)->GetValue("provides").asString();

  for (const auto& [name, extensions] : addonInfo->Type(addonType)->GetValues())
  {
    if (name != "medialibraryscanpath")
      continue;

    const std::string url = "plugin://" + ID() + '/';
    const std::string content = extensions.GetValue("medialibraryscanpath@content").asString();
    std::string path = extensions.GetValue("medialibraryscanpath").asString();
    if (!path.empty() && path.front() == '/')
      path.erase(0, 1);
    if (path.compare(0, url.size(), url))
      path.insert(0, url);
    m_mediaLibraryScanPaths[content].emplace_back(CURL(path).GetFileName());
  }

  SetProvides(provides);

  m_capabilities = CapabilitiesDeclaredIn(*addonInfo->Type(addonType), ID());
}

std::optional<std::string> CPluginSource::DeclaredCapabilitiesOf(const std::string& addonId)
{
  const AddonInfoPtr info{CServiceBroker::GetAddonMgr().GetAddonInfo(addonId, AddonType::PLUGIN)};
  if (!info)
    return {};

  struct Declaration
  {
    std::weak_ptr<CAddonInfo> info;
    std::optional<std::string> capabilities;
  };
  static std::mutex lock;
  static std::map<std::string, Declaration, std::less<>> declarations;

  std::unique_lock guard(lock);
  Declaration& declaration{declarations[addonId]};
  // Installing or updating the plugin gives it new add-on info
  if (declaration.info.lock() != info)
    declaration = {info, CapabilitiesDeclaredIn(*info->Type(AddonType::PLUGIN), addonId)};
  return declaration.capabilities;
}

void CPluginSource::SetProvides(const std::string &content)
{
  if (!content.empty())
  {
    const std::vector<std::string> provides = StringUtils::Split(content, ' ');
    for (const auto& i : provides)
    {
      const Content content = Translate(i);
      if (content != Content::UNKNOWN)
        m_providedContent.insert(content);
    }
  }
  if (Type() == AddonType::SCRIPT && m_providedContent.empty())
    m_providedContent.insert(Content::EXECUTABLE);
}

CPluginSource::Content CPluginSource::Translate(std::string_view content)
{
  return ContentOf(CAddonInfo::TranslateSubContent(content));
}

CPluginSource::Content CPluginSource::ContentOf(AddonType type)
{
  using enum ADDON::CPluginSource::Content;
  switch (type)
  {
    case AddonType::AUDIO:
      return AUDIO;
    case AddonType::IMAGE:
      return IMAGE;
    case AddonType::EXECUTABLE:
      return EXECUTABLE;
    case AddonType::VIDEO:
      return VIDEO;
    case AddonType::GAME:
      return GAME;
    default:
      return UNKNOWN;
  }
}

bool CPluginSource::HasType(AddonType type) const
{
  return Provides(ContentOf(type)) || type == CAddon::Type();
}

} /*namespace ADDON*/


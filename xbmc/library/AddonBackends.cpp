/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "AddonBackends.h"

#include "ServiceBroker.h"
#include "addons/Addon.h"
#include "addons/AddonEvents.h"
#include "addons/AddonManager.h"
#include "addons/IAddon.h"
#include "addons/addoninfo/AddonInfo.h"
#include "addons/addoninfo/AddonType.h"
#include "filesystem/File.h"
#include "interfaces/AnnouncementEvents.h"
#include "interfaces/AnnouncementManager.h"
#include "jobs/JobManager.h"
#include "library/AddonBackend.h"
#include "library/LibraryChanges.h"
#include "library/LibraryManager.h"
#include "library/ListingCache.h"
#include "library/MediaPath.h"
#include "threads/Timer.h"
#include "utils/JSONVariantParser.h"
#include "utils/JSONVariantWriter.h"
#include "utils/StringUtils.h"
#include "utils/Variant.h"
#include "utils/log.h"

#include <algorithm>
#include <chrono>
#include <mutex>
#include <variant>
#include <vector>

namespace KODI::LIBRARIES
{
namespace
{
//! How long a connected backend may take to learn what it has before it takes part anyway
constexpr std::chrono::seconds CONTENT_TIME_LIMIT{5};
//! How long a backend whose content Kodi remembers waits before it learns what it has again, so
//! that the listings at startup are answered first
constexpr std::chrono::seconds CONTENT_CHECK_DELAY{5};

//! What Kodi remembers of the backend of each add-on for the next start: the instance id its
//! add-on declared, and what it has
constexpr char REMEMBERED_FILE[] = "special://profile/librarybackends.json";
constexpr char DEFAULT_INSTANCE[] = "0";
constexpr size_t MAX_INSTANCE_ID_LENGTH{64};

//! The content types an add-on serves, as its extension's "content" attribute names them
std::vector<std::string> DeclaredContentTypes(const ADDON::IAddon& addon)
{
  const auto* info{dynamic_cast<const ADDON::CAddon*>(&addon)};
  const ADDON::CAddonType* type{info ? info->Type(ADDON::AddonType::LIBRARY_BACKEND) : nullptr};
  const std::string declared{type ? type->GetValue("@content").asString() : ""};
  std::vector<std::string> unknown;
  std::vector<std::string> types{CAddonBackends::ContentTypesOf(declared, unknown)};
  if (!unknown.empty())
    CLog::Log(LOGWARNING, "Library backend {} declares content types Kodi doesn't know: {}",
              addon.ID(), StringUtils::Join(unknown, " "));
  if (types.empty())
    CLog::Log(LOGWARNING, "Library backend {} declares no content type it serves", addon.ID());
  return types;
}

//! What Kodi asks add-ons to store, if they declare it
const std::set<MEDIA::Capability> STORABLE{
    MEDIA::Capability::PROGRESS,     MEDIA::Capability::USER_RATING, MEDIA::Capability::CHOOSE_ART,
    MEDIA::Capability::EDIT_DETAILS, MEDIA::Capability::REFRESH,     MEDIA::Capability::DELETE};

constexpr char CAPABILITY_ELEMENT[] = "capability";
constexpr char CAPABILITY_TYPE[] = "capability@type";
constexpr char CAPABILITY_UPLOAD[] = "capability@upload";
constexpr char CAPABILITY_ADD_ART_TYPE[] = "capability@addarttype";
constexpr char CAPABILITY_HOLDERS[] = "capability@holders";

//! What an add-on stores itself, as its extension's capability elements declare
std::set<MEDIA::Capability> DeclaredStored(const ADDON::IAddon& addon)
{
  const auto* info{dynamic_cast<const ADDON::CAddon*>(&addon)};
  const ADDON::CAddonType* type{info ? info->Type(ADDON::AddonType::LIBRARY_BACKEND) : nullptr};
  std::vector<std::string> ignored;
  std::set<MEDIA::Capability> stored{type ? CAddonBackends::StoredOf(*type, ignored)
                                          : std::set<MEDIA::Capability>{}};
  if (!ignored.empty())
    CLog::Log(LOGDEBUG, "Library backend {} declares capabilities Kodi doesn't ask it for: {}",
              addon.ID(), StringUtils::Join(ignored, " "));
  return stored;
}

//! What an add-on does with art besides storing an image it offers, as its extension declares
ArtOptions DeclaredArtOptions(const ADDON::IAddon& addon)
{
  const auto* info{dynamic_cast<const ADDON::CAddon*>(&addon)};
  const ADDON::CAddonType* type{info ? info->Type(ADDON::AddonType::LIBRARY_BACKEND) : nullptr};
  return type ? CAddonBackends::ArtOptionsOf(*type) : ArtOptions{};
}

//! The holder types an add-on marks watched or unwatched as a whole, as its extension declares
std::vector<MEDIA::MediaType> DeclaredHolders(const ADDON::IAddon& addon)
{
  const auto* info{dynamic_cast<const ADDON::CAddon*>(&addon)};
  const ADDON::CAddonType* type{info ? info->Type(ADDON::AddonType::LIBRARY_BACKEND) : nullptr};
  return type ? CAddonBackends::HoldersOf(*type) : std::vector<MEDIA::MediaType>{};
}

struct Remembered
{
  std::string instance;
  //! What it has, by item type, as CAddonBackend::GetContent() tells it
  std::map<std::string, bool, std::less<>> content;
};

//! Guards reading and writing the file
CCriticalSection rememberedLock;

std::map<std::string, Remembered, std::less<>> LoadRemembered()
{
  std::map<std::string, Remembered, std::less<>> remembered;
  std::vector<uint8_t> buffer;
  XFILE::CFile file;
  if (!XFILE::CFile::Exists(REMEMBERED_FILE) || file.LoadFile(REMEMBERED_FILE, buffer) <= 0)
    return remembered;

  CVariant json;
  if (!CJSONVariantParser::Parse(std::string(buffer.begin(), buffer.end()), json) ||
      !json.isObject())
    return remembered;
  for (auto it = json.begin_map(); it != json.end_map(); ++it)
  {
    const CVariant& instance{it->second["instance"]};
    if (!instance.isString() || !CAddonBackends::IsValidInstanceId(instance.asString()))
      continue;
    Remembered& backend{remembered[it->first]};
    backend.instance = instance.asString();
    const CVariant& content{it->second["content"]};
    if (!content.isObject())
      continue;
    for (auto type = content.begin_map(); type != content.end_map(); ++type)
    {
      if (type->second.isBoolean())
        backend.content.emplace(type->first, type->second.asBoolean());
    }
  }
  return remembered;
}

void SaveRemembered(const std::map<std::string, Remembered, std::less<>>& remembered)
{
  CVariant json{CVariant::VariantTypeObject};
  for (const auto& [addonId, backend] : remembered)
  {
    CVariant content{CVariant::VariantTypeObject};
    for (const auto& [type, has] : backend.content)
      content[type] = has;
    json[addonId]["instance"] = backend.instance;
    json[addonId]["content"] = content;
  }
  std::string text;
  XFILE::CFile file;
  if (!CJSONVariantWriter::Write(json, text, false) || !file.OpenForWrite(REMEMBERED_FILE, true) ||
      file.Write(text.data(), text.size()) != static_cast<ssize_t>(text.size()))
    CLog::Log(LOGERROR, "Could not save what Kodi remembers of the library backends to {}",
              REMEMBERED_FILE);
}

//! Remembers what a backend has, unless its add-on declared another instance meanwhile
void RememberContent(const std::string& addonId,
                     const std::string& instanceId,
                     const std::map<std::string, bool, std::less<>>& content)
{
  std::unique_lock lock(rememberedLock);
  auto remembered{LoadRemembered()};
  const auto it{remembered.find(addonId)};
  if (it == remembered.end() || it->second.instance != instanceId)
    return;
  it->second.content = content;
  SaveRemembered(remembered);
}
} // namespace

std::vector<std::string> CAddonBackends::ContentTypesOf(std::string_view declared,
                                                        std::vector<std::string>& unknown)
{
  std::vector<std::string> types;
  for (const std::string& name : StringUtils::Split(std::string{declared}, ' '))
  {
    if (name.empty() || std::ranges::find(types, name) != types.end())
      continue;
    if (std::ranges::find(CMediaPath::Sections(), name) != CMediaPath::Sections().end())
      types.push_back(name);
    else
      unknown.push_back(name);
  }
  return types;
}

std::set<MEDIA::Capability> CAddonBackends::StoredOf(const ADDON::CAddonExtensions& extension,
                                                     std::vector<std::string>& ignored)
{
  std::set<MEDIA::Capability> stored;
  for (const auto& [element, values] : extension.GetValues())
  {
    if (element != CAPABILITY_ELEMENT)
      continue;
    const std::string name{values.GetValue(CAPABILITY_TYPE).asString()};
    if (name.empty())
      continue;
    const std::optional<MEDIA::Capability> capability{MEDIA::CapabilityFromName(name)};
    if (capability && STORABLE.contains(*capability))
      stored.insert(*capability);
    else
      ignored.push_back(name);
  }
  return stored;
}

ArtOptions CAddonBackends::ArtOptionsOf(const ADDON::CAddonExtensions& extension)
{
  ArtOptions options;
  for (const auto& [element, values] : extension.GetValues())
  {
    if (element != CAPABILITY_ELEMENT ||
        MEDIA::CapabilityFromName(values.GetValue(CAPABILITY_TYPE).asString()) !=
            MEDIA::Capability::CHOOSE_ART)
      continue;
    options.upload = values.GetValue(CAPABILITY_UPLOAD).asBoolean();
    options.addArtType = values.GetValue(CAPABILITY_ADD_ART_TYPE).asBoolean();
  }
  return options;
}

std::vector<MEDIA::MediaType> CAddonBackends::HoldersOf(const ADDON::CAddonExtensions& extension)
{
  std::vector<MEDIA::MediaType> holders;
  for (const auto& [element, values] : extension.GetValues())
  {
    if (element != CAPABILITY_ELEMENT ||
        MEDIA::CapabilityFromName(values.GetValue(CAPABILITY_TYPE).asString()) !=
            MEDIA::Capability::PROGRESS)
      continue;
    for (const std::string& name :
         StringUtils::Split(values.GetValue(CAPABILITY_HOLDERS).asString(), ' '))
    {
      const MEDIA::MediaType holder{MEDIA::MediaType::Of(name)};
      if (MEDIA::IsContainer(holder) && std::ranges::find(holders, holder) == holders.end())
        holders.push_back(holder);
    }
  }
  return holders;
}

CAddonBackends::CAddonBackends(ADDON::CAddonMgr& addonMgr, CLibraryManager& manager)
  : m_addonMgr(addonMgr),
    m_manager(manager)
{
}

CAddonBackends::~CAddonBackends()
{
  if (const auto announcer{CServiceBroker::GetAnnouncementManager()})
    announcer->RemoveAnnouncer(this);
  m_addonMgr.Events().Unsubscribe(this);
  std::unique_lock lock(m_lock);
  for (const auto& [addonId, registered] : m_backends)
    m_manager.Unregister(registered.backend->GetId());
}

void CAddonBackends::Start()
{
  m_addonMgr.Events().Subscribe(this, [this](const ADDON::AddonEvent& event) { OnEvent(event); });
  if (const auto announcer{CServiceBroker::GetAnnouncementManager()})
    announcer->AddAnnouncer(this, ANNOUNCEMENT::System);

  ADDON::VECADDONS addons;
  m_addonMgr.GetAddons(addons, ADDON::AddonType::LIBRARY_BACKEND);
  for (const auto& addon : addons)
    Add(addon);
}

void CAddonBackends::OnEvent(const ADDON::AddonEvent& event)
{
  if (typeid(event) == typeid(ADDON::AddonEvents::Enabled) ||
      typeid(event) == typeid(ADDON::AddonEvents::ReInstalled))
  {
    ADDON::AddonPtr addon;
    if (m_addonMgr.GetAddon(event.addonId, addon, ADDON::AddonType::LIBRARY_BACKEND,
                            ADDON::OnlyEnabled::CHOICE_YES))
      Add(addon);
  }
  else if (typeid(event) == typeid(ADDON::AddonEvents::Disabled) ||
           typeid(event) == typeid(ADDON::AddonEvents::UnInstalled))
  {
    Remove(event.addonId);
  }
}

void CAddonBackends::OnSystemEvent(const ANNOUNCEMENT::SystemEvent& event)
{
  if (!std::holds_alternative<ANNOUNCEMENT::EVENT::SYSTEM::Quit>(event))
    return;
  std::unique_lock lock(m_lock);
  for (const auto& [addonId, registered] : m_backends)
  {
    if (registered.connection)
      registered.connection->OnQuit();
  }
}

void CAddonBackends::Add(const std::shared_ptr<ADDON::IAddon>& addon)
{
  std::string instance{DEFAULT_INSTANCE};
  {
    std::unique_lock lock(rememberedLock);
    const auto remembered{LoadRemembered()};
    if (const auto known{remembered.find(addon->ID())}; known != remembered.end())
      instance = known->second.instance;
  }
  auto backend{std::make_shared<CAddonBackend>(
      addon->ID(), instance, addon->Name(), addon->Icon(), DeclaredContentTypes(*addon),
      DeclaredStored(*addon), DeclaredArtOptions(*addon), DeclaredHolders(*addon))};
  {
    std::unique_lock lock(m_lock);
    if (const auto it{m_backends.find(addon->ID())}; it != m_backends.end())
      m_manager.Unregister(it->second.backend->GetId());
    m_backends[addon->ID()] = {backend, addon->Name(), nullptr, nullptr};
  }
  m_manager.Register(backend);
}

void CAddonBackends::Remove(const std::string& addonId)
{
  std::unique_lock lock(m_lock);
  if (const auto it{m_backends.find(addonId)}; it != m_backends.end())
  {
    m_manager.Unregister(it->second.backend->GetId());
    m_backends.erase(it);
  }
}

bool CAddonBackends::Connect(const std::string& addonId,
                             const std::string& instanceId,
                             std::shared_ptr<IAddonBackendConnection> connection)
{
  if (!IsValidInstanceId(instanceId))
  {
    CLog::Log(LOGWARNING, "Library backend {} declares the invalid instance id \"{}\"", addonId,
              instanceId);
    return false;
  }

  std::unique_lock lock(m_lock);
  const auto it{m_backends.find(addonId)};
  if (it == m_backends.end())
  {
    CLog::Log(LOGWARNING, "{} is no enabled library backend add-on", addonId);
    return false;
  }

  Registered& registered{it->second};
  std::map<std::string, bool, std::less<>> rememberedContent;
  if (registered.backend->GetId() != addonId + "/" + instanceId)
  {
    std::unique_lock rememberedGuard(rememberedLock);
    auto remembered{LoadRemembered()};
    remembered[addonId] = {instanceId, {}};
    SaveRemembered(remembered);

    m_manager.Unregister(registered.backend->GetId());
    registered.backend = std::make_shared<CAddonBackend>(
        addonId, instanceId, registered.name, registered.backend->GetIcon(),
        registered.backend->GetContentTypes(), registered.backend->GetStored(),
        registered.backend->GetDeclaredArtOptions(), registered.backend->GetDeclaredHolders());
    m_manager.Register(registered.backend);
    CLog::Log(LOGINFO, "Library backend {} declares the instance id {}", addonId, instanceId);
  }
  else
  {
    std::unique_lock rememberedGuard(rememberedLock);
    const auto remembered{LoadRemembered()};
    if (const auto known{remembered.find(addonId)};
        known != remembered.end() && known->second.instance == instanceId)
      rememberedContent = known->second.content;
  }
  registered.connection = connection;
  const IAddonBackendConnection* const connected{connection.get()};
  registered.backend->Connect(std::move(connection));

  // A backend takes part once it is known what it has, so that listings and the content the skins
  // ask for see it at once: what it had when it last connected, else what it learns now. A slow
  // or unreachable server makes it available after a time limit, with what it has unknown.
  const auto makeAvailable{
      [backend = registered.backend, &manager = m_manager, connected]
      {
        if (!backend->MarkContentKnown(connected))
          return false;
        // Listings cached while it wasn't available show it unavailable
        LISTING_CACHE::Clear(LISTING_CACHE::GroupsOf(backend->GetContentTypes()));
        manager.NotifyBackendChanged();
        return true;
      }};
  if (!rememberedContent.empty())
  {
    registered.backend->SetContent(rememberedContent);
    rememberedContent = registered.backend->GetContent();
    makeAvailable();
  }

  // The add-on answers on its own thread, once its script serves
  const auto learnContent = [backend = registered.backend, &manager = m_manager, makeAvailable,
                             addonId, instanceId, rememberedContent]
  {
    backend->LearnContent();
    const auto content{backend->GetContent()};
    const bool changed{content != rememberedContent};
    if (changed && !content.empty())
      RememberContent(addonId, instanceId, content);
    // Available already, with what it had or after the time limit: what it has changed for the
    // skins
    if (!makeAvailable() && changed && backend->IsAvailable())
      manager.NotifyBackendChanged();
  };
  if (!rememberedContent.empty())
  {
    registered.contentTimeLimit = std::make_unique<CTimer>(
        [learnContent] { CServiceBroker::GetJobManager()->Submit(learnContent); });
    registered.contentTimeLimit->Start(CONTENT_CHECK_DELAY);
  }
  else
  {
    registered.contentTimeLimit = std::make_unique<CTimer>([makeAvailable] { makeAvailable(); });
    registered.contentTimeLimit->Start(CONTENT_TIME_LIMIT);
    CServiceBroker::GetJobManager()->Submit(learnContent);
  }
  return true;
}

void CAddonBackends::Disconnect(const std::string& addonId,
                                const IAddonBackendConnection& connection)
{
  std::unique_lock lock(m_lock);
  const auto it{m_backends.find(addonId)};
  if (it == m_backends.end() || it->second.connection.get() != &connection)
    return;
  it->second.connection.reset();
  it->second.backend->Connect(nullptr);
  // Its listings show it unavailable
  m_manager.Changes().ContentChanged(it->second.backend->GetId(), "");
}

void CAddonBackends::SetOnline(const std::string& addonId,
                               const IAddonBackendConnection& connection,
                               bool online)
{
  std::unique_lock lock(m_lock);
  const auto it{m_backends.find(addonId)};
  if (it == m_backends.end() || it->second.connection.get() != &connection ||
      !it->second.backend->SetOnline(online))
    return;
  CLog::Log(LOGINFO, "Library backend {} is {}", it->second.backend->GetId(),
            online ? "online" : "offline");
  // What it has is asked again, and its listings refresh
  m_manager.Changes().ContentChanged(it->second.backend->GetId(), "");
}

bool CAddonBackends::IsValidInstanceId(std::string_view id)
{
  if (id.empty() || id.size() > MAX_INSTANCE_ID_LENGTH)
    return false;
  const auto allowed = [](char c)
  { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-'; };
  return std::ranges::all_of(id, allowed) &&
         !std::ranges::all_of(id, [](char c) { return c >= '0' && c <= '9'; });
}

} // namespace KODI::LIBRARIES

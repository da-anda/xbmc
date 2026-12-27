/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "ItemCapabilities.h"

#include "FileItem.h"
#include "ServiceBroker.h"
#include "URL.h"
#include "addons/PluginSource.h"
#include "media/MediaType.h"
#include "music/tags/MusicInfoTag.h"
#include "profiles/ProfileManager.h"
#include "settings/SettingsComponent.h"
#include "utils/ItemProperties.h"
#include "utils/StringUtils.h"
#include "video/VideoDatabase.h"
#include "video/VideoFileItemClassify.h"
#include "video/VideoInfoTag.h"
#include "video/VideoManagerTypes.h"

#include <array>
#include <initializer_list>
#include <utility>

namespace KODI::MEDIA
{
namespace
{
bool IsOneOf(TYPE type, std::initializer_list<TYPE> types)
{
  for (const TYPE t : types)
  {
    if (t == type)
      return true;
  }
  return false;
}

bool CanVideo(const CFileItem& item, Capability capability)
{
  const CVideoInfoTag& tag{*item.GetVideoInfoTag()};
  const TYPE type{tag.GetMediaType()};
  // A refreshed library item's path is its file, which may be a plugin path
  const bool inLibrary{tag.m_iDbId > 0 &&
                       (!item.IsPlugin() || item.GetPath() == tag.m_strFileNameAndPath)};
  const bool isAsset{VIDEO::IsVideoAssetFile(item)};

  switch (capability)
  {
    case Capability::USER_RATING:
      return inLibrary && IsOneOf(type, {TYPE::MOVIE, TYPE::TV_SHOW, TYPE::SEASON, TYPE::EPISODE,
                                         TYPE::MUSIC_VIDEO});
    case Capability::EDIT_DETAILS:
      return inLibrary && ((type == TYPE::MOVIE && !isAsset) ||
                           IsOneOf(type, {TYPE::VIDEO_COLLECTION, TYPE::TV_SHOW, TYPE::EPISODE,
                                          TYPE::MUSIC_VIDEO}) ||
                           (type == TYPE::SEASON && tag.m_iSeason > 0));
    case Capability::CHOOSE_ART:
      return inLibrary &&
             IsOneOf(type, {TYPE::VIDEO_COLLECTION, TYPE::MOVIE, TYPE::TV_SHOW, TYPE::SEASON,
                            TYPE::EPISODE, TYPE::MUSIC_VIDEO, TYPE::ACTOR});
    case Capability::REFRESH:
      //! @todo add support to refresh movie version information
      return !isAsset && (type == TYPE::VIDEO_COLLECTION ||
                          ((type == TYPE::NONE || (IsMedia(type) && type != TYPE::VIDEO_VERSION)) &&
                           CVideoDatabase::HasFolderScraper(item)));
    case Capability::DELETE:
      // A version other than the default one, or an extra, is removed from its movie
      if (isAsset)
        return inLibrary && !tag.IsDefaultVideoVersion() &&
               (tag.GetAssetInfo().GetType() == VideoAssetType::VERSION ||
                tag.GetAssetInfo().GetType() == VideoAssetType::EXTRA);
      return inLibrary && IsOneOf(type, {TYPE::MOVIE, TYPE::TV_SHOW, TYPE::EPISODE,
                                         TYPE::MUSIC_VIDEO, TYPE::VIDEO_COLLECTION, TYPE::TAG});
    case Capability::MANAGE_SETS:
      return inLibrary && ((type == TYPE::MOVIE && !isAsset) ||
                           (type == TYPE::VIDEO_COLLECTION && item.IsFolder()));
    case Capability::MANAGE_TAGS:
      return inLibrary && type == TYPE::TAG && item.IsFolder();
    case Capability::VARIANTS:
    case Capability::MANAGE_VARIANTS:
    case Capability::MANAGE_EXTRAS:
      return inLibrary && type == TYPE::MOVIE;
    case Capability::EXTRAS:
      // An extra's tag carries its movie's extras flag
      return inLibrary && type == TYPE::MOVIE && tag.HasVideoExtras() &&
             tag.GetAssetInfo().GetType() != VideoAssetType::EXTRA;
    case Capability::LINK_TVSHOW:
      return inLibrary && type == TYPE::MOVIE && !isAsset;
    case Capability::SCAN_NEW_CONTENT:
      return inLibrary && type == TYPE::TV_SHOW;
    default:
      return false;
  }
}

bool CanMusic(const CFileItem& item, Capability capability)
{
  const MUSIC_INFO::CMusicInfoTag& tag{*item.GetMusicInfoTag()};
  const TYPE type{tag.GetMediaType()};
  const bool inLibrary{!item.IsPlugin() && tag.GetDatabaseId() > 0};
  // A song outside the library is rated by its path.
  const bool isSong{type == TYPE::SONG || (type == TYPE::NONE && !item.IsFolder())};

  switch (capability)
  {
    case Capability::USER_RATING:
      return !item.IsPlugin() && (isSong || (inLibrary && type == TYPE::ALBUM));
    // The database stores edited details, though no dialog edits them yet
    case Capability::EDIT_DETAILS:
    case Capability::CHOOSE_ART:
      return inLibrary && IsOneOf(type, {TYPE::ARTIST, TYPE::ALBUM, TYPE::SONG});
    case Capability::REFRESH:
      return inLibrary && IsOneOf(type, {TYPE::ARTIST, TYPE::ALBUM});
    default:
      return false;
  }
}
constexpr std::array<std::pair<std::string_view, Capability>, 18> NAMES{{
    {"progress", Capability::PROGRESS},
    {"markfinished", Capability::MARK_FINISHED},
    {"markunfinished", Capability::MARK_UNFINISHED},
    {"resume", Capability::RESUME},
    {"clearposition", Capability::CLEAR_POSITION},
    {"userrating", Capability::USER_RATING},
    {"editdetails", Capability::EDIT_DETAILS},
    {"chooseart", Capability::CHOOSE_ART},
    {"refresh", Capability::REFRESH},
    {"delete", Capability::DELETE},
    {"managesets", Capability::MANAGE_SETS},
    {"managetags", Capability::MANAGE_TAGS},
    {"variants", Capability::VARIANTS},
    {"managevariants", Capability::MANAGE_VARIANTS},
    {"extras", Capability::EXTRAS},
    {"manageextras", Capability::MANAGE_EXTRAS},
    {"linktvshow", Capability::LINK_TVSHOW},
    {"scannewcontent", Capability::SCAN_NEW_CONTENT},
}};

struct SubCapability
{
  Capability sub;
  Capability main;
  //! A member comes with its main capability; an addition has to be added
  bool member;
};

constexpr std::array<SubCapability, 4> SUB_CAPABILITIES{{
    {Capability::MARK_FINISHED, Capability::PROGRESS, true},
    {Capability::MARK_UNFINISHED, Capability::PROGRESS, true},
    {Capability::RESUME, Capability::PROGRESS, true},
    {Capability::CLEAR_POSITION, Capability::PROGRESS, true},
}};

const SubCapability* SubCapabilityOf(Capability capability)
{
  for (const SubCapability& sub : SUB_CAPABILITIES)
  {
    if (sub.sub == capability)
      return &sub;
  }
  return nullptr;
}

std::set<Capability> NamedIn(std::string_view names)
{
  std::set<Capability> capabilities;
  for (const std::string& name : StringUtils::Split(std::string{names}, ' '))
  {
    if (const std::optional<Capability> capability{CapabilityFromName(name)})
      capabilities.insert(*capability);
  }
  return capabilities;
}

//! What the plugin declares that \p item, rebuilt from its path such as a favourite, comes from
std::optional<std::string> DeclaredByPath(const CFileItem& item)
{
  if (!item.IsPlugin())
    return {};
  // A refreshed library item's path is its file, which may be a plugin path
  if (item.HasVideoInfoTag() && item.GetVideoInfoTag()->m_iDbId > 0 &&
      item.GetPath() == item.GetVideoInfoTag()->m_strFileNameAndPath)
    return {};
  return ADDON::CPluginSource::DeclaredCapabilitiesOf(CURL{item.GetPath()}.GetHostName());
}

//! What the add-on that listed \p item declared, narrowed by the item's own list
bool Allowed(const CFileItem& item, Capability capability)
{
  const std::optional<std::string> declared{
      item.HasProperty(ITEM::PROPERTY::ADDON_CAPABILITIES)
          ? item.GetProperty(ITEM::PROPERTY::ADDON_CAPABILITIES).asString()
          : DeclaredByPath(item)};
  if (!declared && !item.HasProperty(ITEM::PROPERTY::CAPABILITIES))
    return true;

  std::set<Capability> capabilities;
  if (declared)
    capabilities = NamedIn(*declared);
  else
  {
    for (const auto& [_, each] : NAMES)
      capabilities.insert(each);
  }
  return Narrowed(capabilities, item.GetProperty(ITEM::PROPERTY::CAPABILITIES).asString())
      .contains(capability);
}
} // namespace

std::optional<Capability> CapabilityFromName(std::string_view name)
{
  for (const auto& [capabilityName, capability] : NAMES)
  {
    if (StringUtils::EqualsNoCase(name, capabilityName))
      return capability;
  }
  return {};
}

std::optional<Capability> MainOf(Capability capability)
{
  if (const SubCapability* sub{SubCapabilityOf(capability)})
    return sub->main;
  return {};
}

std::string_view NameOf(Capability capability)
{
  for (const auto& [name, each] : NAMES)
  {
    if (each == capability)
      return name;
  }
  return {};
}

std::set<Capability> Declared(const std::vector<CapabilityDeclaration>& declarations,
                              std::vector<std::string>& ignored)
{
  std::set<Capability> declared;
  for (const CapabilityDeclaration& declaration : declarations)
  {
    const std::optional<Capability> main{CapabilityFromName(declaration.type)};
    if (!main || MainOf(*main))
    {
      ignored.push_back(declaration.type);
      continue;
    }
    declared.insert(*main);

    // The sub-capabilities named in <with> (additions) or <without> (members) of this one
    const auto named{[&](const std::vector<std::string>& names, bool members)
                     {
                       std::set<Capability> subs;
                       for (const std::string& name : names)
                       {
                         const std::optional<Capability> capability{CapabilityFromName(name)};
                         const SubCapability* sub{capability ? SubCapabilityOf(*capability)
                                                             : nullptr};
                         if (sub && sub->main == *main && sub->member == members)
                           subs.insert(sub->sub);
                         else
                           ignored.push_back(name);
                       }
                       return subs;
                     }};
    const std::set<Capability> with{named(declaration.with, false)};
    const std::set<Capability> without{named(declaration.without, true)};

    for (const SubCapability& sub : SUB_CAPABILITIES)
    {
      if (sub.main == *main && (sub.member ? !without.contains(sub.sub) : with.contains(sub.sub)))
        declared.insert(sub.sub);
    }
  }
  return declared;
}

std::set<Capability> Narrowed(const std::set<Capability>& capabilities, std::string_view list)
{
  std::set<Capability> kept;
  std::set<Capability> removed;
  bool keepOnlyNamed{false};
  for (std::string name : StringUtils::Split(std::string{list}, ' '))
  {
    const bool remove{name.starts_with('-')};
    if (remove)
      name.erase(0, 1);
    const std::optional<Capability> capability{CapabilityFromName(name)};
    if (!capability)
      continue;
    if (remove)
    {
      removed.insert(*capability);
      continue;
    }
    keepOnlyNamed = true;
    kept.insert(*capability);
    if (const std::optional<Capability> main{MainOf(*capability)})
      kept.insert(*main);
    for (const SubCapability& sub : SUB_CAPABILITIES)
    {
      if (sub.main == *capability)
        kept.insert(sub.sub);
    }
  }

  std::set<Capability> result;
  for (const Capability capability : capabilities)
  {
    const std::optional<Capability> main{MainOf(capability)};
    if ((!keepOnlyNamed || kept.contains(capability)) && !removed.contains(capability) &&
        !(main && removed.contains(*main)))
      result.insert(capability);
  }
  return result;
}

bool Can(const CFileItem& item, Capability capability)
{
  const auto profileManager{CServiceBroker::GetSettingsComponent()->GetProfileManager()};
  return Can(item, capability, profileManager->CanWriteDatabases());
}

bool Can(const CFileItem& item, Capability capability, bool userCanWrite)
{
  if (item.IsParentFolder())
    return false;

  //! @todo Play state is stored in the locked database, so a read-only profile can't keep its
  //! own watched state or resume points.
  if (!userCanWrite && capability != Capability::VARIANTS && capability != Capability::EXTRAS)
    return false;

  if (const std::optional<Capability> main{MainOf(capability)};
      main && !Can(item, *main, userCanWrite))
    return false;

  if (!Allowed(item, capability))
    return false;

  switch (capability)
  {
    case Capability::PROGRESS:
      return !item.IsDeleted() && !(item.IsFolder() && item.IsPlugin());
    case Capability::MARK_FINISHED:
    case Capability::MARK_UNFINISHED:
      return true;
    case Capability::RESUME:
      return !item.IsDeleted() && !item.IsFolder();
    case Capability::CLEAR_POSITION:
      return true;
    default:
      break;
  }

  if (item.HasVideoInfoTag())
    return CanVideo(item, capability);
  if (item.HasMusicInfoTag())
    return CanMusic(item, capability);
  return false;
}

} // namespace KODI::MEDIA

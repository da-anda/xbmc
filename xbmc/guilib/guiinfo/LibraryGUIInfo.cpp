/*
 *  Copyright (C) 2012-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "guilib/guiinfo/LibraryGUIInfo.h"

#include "FileItem.h"
#include "FileItemList.h"
#include "ServiceBroker.h"
#include "URL.h"
#include "filesystem/Directory.h"
#include "guilib/guiinfo/GUIInfo.h"
#include "guilib/guiinfo/GUIInfoHelper.h"
#include "guilib/guiinfo/GUIInfoLabels.h"
#include "library/DatabaseBackend.h"
#include "library/LibraryManager.h"
#include "library/LibraryRelated.h"
#include "library/LibraryTotals.h"
#include "library/LibraryVariants.h"
#include "library/MediaPath.h"
#include "media/ItemCapabilities.h"
#include "media/LibraryItemReference.h"
#include "music/MusicLibraryQueue.h"
#include "profiles/ProfileManager.h"
#include "settings/SettingsComponent.h"
#include "utils/FileUtils.h"
#include "utils/StringUtils.h"
#include "utils/URIUtils.h"
#include "video/VideoInfoTag.h"
#include "video/VideoLibraryQueue.h"
#include "video/VideoManagerTypes.h"
#include "windows/GUIMediaWindow.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace KODI::GUILIB::GUIINFO;
using KODI::LIBRARIES::Content;

namespace
{
//! The relations a label or condition names, such as "set" in ListItem.Relations(set)
std::vector<std::string> RelationsOf(const CGUIInfo& info)
{
  return info.GetData3().empty() ? std::vector<std::string>{}
                                 : StringUtils::Split(info.GetData3(), ",");
}

//! A kind of content a skin can ask whether the library has, and how that is found out
struct LibraryContent
{
  int condition;
  Content content;
};

constexpr std::array CONTENTS{
    LibraryContent{LIBRARY_HAS_MUSIC, Content::SONGS},
    LibraryContent{LIBRARY_HAS_MOVIES, Content::MOVIES},
    LibraryContent{LIBRARY_HAS_MOVIE_SETS, Content::MOVIE_SETS},
    LibraryContent{LIBRARY_HAS_TVSHOWS, Content::TV_SHOWS},
    LibraryContent{LIBRARY_HAS_MUSICVIDEOS, Content::MUSIC_VIDEOS},
    LibraryContent{LIBRARY_HAS_SINGLES, Content::SINGLES},
    LibraryContent{LIBRARY_HAS_COMPILATIONS, Content::COMPILATIONS},
    LibraryContent{LIBRARY_HAS_BOXSETS, Content::BOXSETS},
};

//! The kind of content a condition asks about; nullopt for another condition
std::optional<std::size_t> KindOf(int condition)
{
  const auto found{std::ranges::find(CONTENTS, condition, &LibraryContent::condition)};
  if (found == CONTENTS.end())
    return {};
  return static_cast<std::size_t>(std::distance(CONTENTS.begin(), found));
}

//! What the media window's listing is, in the abstraction's terms, as the media:// directory tells
bool ListingLabel(std::string& value, int contextWindow, uint32_t info)
{
  namespace PROPERTY = KODI::LIBRARIES::LISTING_PROPERTY;
  const CGUIMediaWindow* window{GetMediaWindow(contextWindow)};
  if (!window)
    return false;
  const CFileItemList& listing{window->CurrentDirectory()};
  static const std::map<uint32_t, const char*> properties{
      {CONTAINER_CONTENT_TYPE, PROPERTY::CONTENT_TYPE}, {CONTAINER_KIND, PROPERTY::KIND},
      {CONTAINER_KIND_SUBTYPE, PROPERTY::KIND_SUBTYPE}, {CONTAINER_NODE_TYPE, PROPERTY::NODE_TYPE},
      {CONTAINER_NODE_TITLE, PROPERTY::NODE_TITLE},     {CONTAINER_NODE_PATH, PROPERTY::NODE_PATH},
      {CONTAINER_BACKEND, PROPERTY::BACKEND},
  };
  if (const auto property{properties.find(info)}; property != properties.end())
  {
    value = listing.GetProperty(property->second).asString();
    return true;
  }
  value.clear();
  const std::string backendId{listing.GetProperty(PROPERTY::BACKEND).asString()};
  if (const auto backend{
          backendId.empty() ? nullptr : CServiceBroker::GetLibraryManager().GetBackend(backendId)})
    value = info == CONTAINER_BACKEND_NAME ? backend->GetName() : backend->GetIcon();
  return true;
}
} // namespace

CLibraryGUIInfo::CLibraryGUIInfo()
{
  ResetLibraryBools();
}

bool CLibraryGUIInfo::GetLibraryBool(int condition) const
{
  bool value = false;
  GetBool(value, nullptr, 0, CGUIInfo(condition));
  return value;
}

void CLibraryGUIInfo::ResetLibraryBool(int condition)
{
  if (const std::optional<std::size_t> kind{KindOf(condition)})
    m_libraryHas[*kind] = -1;
}

void CLibraryGUIInfo::ResetLibraryBools()
{
  m_libraryHas.fill(-1);
  m_libraryRoleCounts.clear();
}

void CLibraryGUIInfo::ForgetOutdated() const
{
  const unsigned int changes{CServiceBroker::GetLibraryManager().GetChangeCount()};
  if (changes == m_backendChanges)
    return;
  m_backendChanges = changes;
  m_libraryHas.fill(-1);
  m_libraryRoleCounts.clear();
}

bool CLibraryGUIInfo::HasContent(std::size_t kind) const
{
  static_assert(CONTENTS.size() == std::tuple_size_v<decltype(m_libraryHas)>);

  ForgetOutdated();
  int& has{m_libraryHas[kind]};
  // A library that cannot tell is asked again next time
  if (has < 0)
  {
    if (const std::optional<bool> asked{
            CServiceBroker::GetLibraryManager().HasContent(CONTENTS[kind].content)})
      has = *asked ? 1 : 0;
  }
  return has > 0;
}

bool CLibraryGUIInfo::InitCurrentItem(CFileItem* item)
{
  return false;
}

bool CLibraryGUIInfo::GetLabel(std::string& value,
                               const CFileItem* item,
                               int contextWindow,
                               const CGUIInfo& info,
                               std::string* fallback) const
{
  switch (info.GetInfo())
  {
    case CONTAINER_CONTENT_TYPE:
    case CONTAINER_KIND:
    case CONTAINER_KIND_SUBTYPE:
    case CONTAINER_NODE_TYPE:
    case CONTAINER_NODE_TITLE:
    case CONTAINER_NODE_PATH:
    case CONTAINER_BACKEND:
    case CONTAINER_BACKEND_NAME:
    case CONTAINER_BACKEND_ICON:
      return ListingLabel(value, contextWindow, info.GetInfo());
    case CONTAINER_TOTAL_ITEMS:
    {
      const CGUIMediaWindow* window{GetMediaWindow(contextWindow)};
      if (!window)
        return false;
      const CFileItemList& listing{window->CurrentDirectory()};
      std::optional<int> total{KODI::LIBRARIES::TotalOf(listing)};
      // The local library's own listings
      if (!total)
        total = KODI::LIBRARIES::CDatabaseBackend::TotalOf(listing);
      value = total ? std::to_string(*total) : "";
      return true;
    }
    case LISTITEM_TOTAL_ITEMS:
    {
      std::optional<int> total{item ? KODI::LIBRARIES::TotalOf(*item) : std::nullopt};
      // The local video library's people, by their appearances
      if (!total && item && item->HasVideoInfoTag() && item->GetVideoInfoTag()->m_relevance >= 0)
        total = item->GetVideoInfoTag()->m_relevance;
      value = total ? std::to_string(*total) : "";
      return true;
    }
    case LISTITEM_BACKEND:
    case LISTITEM_BACKEND_PROVIDER:
    case LISTITEM_BACKEND_NAME:
    case LISTITEM_BACKEND_ICON:
      break;
    case LISTITEM_LIBRARY_PATH:
      value = item ? CServiceBroker::GetLibraryManager().ChildrenPathOf(*item) : "";
      return true;
    case LISTITEM_RELATIONS:
    {
      const std::optional<KODI::MEDIA::ItemReference> reference{
          item ? KODI::MEDIA::ReferenceOf(*item) : std::nullopt};
      value = reference ? KODI::LIBRARIES::CMediaPath::RelationsPath(*reference, RelationsOf(info))
                        : "";
      return true;
    }
    case LISTITEM_VARIANT_NAME:
      value = item ? KODI::LIBRARIES::ShownLabelsOf(*item) : "";
      // The local video library's versions, by their name
      if (value.empty() && item && item->HasVideoInfoTag() &&
          item->GetVideoInfoTag()->GetAssetInfo().GetType() == VideoAssetType::VERSION)
        value = item->GetVideoInfoTag()->GetAssetInfo().GetTitle();
      return true;
    default:
      return false;
  }

  value.clear();
  const std::optional<KODI::MEDIA::ItemReference> reference{item ? KODI::MEDIA::ReferenceOf(*item)
                                                                 : std::nullopt};
  if (!reference)
    return true;

  switch (info.GetInfo())
  {
    case LISTITEM_BACKEND:
      value = reference->backend;
      break;
    case LISTITEM_BACKEND_PROVIDER:
      value = reference->backend.substr(0, reference->backend.find('/'));
      break;
    default:
      if (const auto backend{CServiceBroker::GetLibraryManager().GetBackend(reference->backend)})
        value = info.GetInfo() == LISTITEM_BACKEND_NAME ? backend->GetName() : backend->GetIcon();
      break;
  }
  return true;
}

bool CLibraryGUIInfo::GetInt(int& value,
                             const CGUIListItem* gitem,
                             int contextWindow,
                             const CGUIInfo& info) const
{
  return false;
}

bool CLibraryGUIInfo::GetBool(bool& value,
                              const CGUIListItem* gitem,
                              int contextWindow,
                              const CGUIInfo& info) const
{
  if (const std::optional<std::size_t> kind{KindOf(info.GetInfo())})
  {
    value = HasContent(*kind);
    return true;
  }

  switch (info.GetInfo())
  {
    case LISTITEM_HAS_RELATIONS:
      value =
          gitem && gitem->IsFileItem() &&
          KODI::LIBRARIES::HasRelations(*static_cast<const CFileItem*>(gitem), RelationsOf(info));
      return true;
    case LISTITEM_IS_DEFAULT_VARIANT:
    {
      const CFileItem* item{gitem && gitem->IsFileItem() ? static_cast<const CFileItem*>(gitem)
                                                         : nullptr};
      // The local video library's versions, as its labels tell them
      const CVideoInfoTag* tag{item && item->HasVideoInfoTag() ? item->GetVideoInfoTag() : nullptr};
      value = item && (KODI::LIBRARIES::IsDefaultVariant(*item) ||
                       (tag && tag->GetMediaType() == KODI::MEDIA::TYPE::MOVIE &&
                        tag->GetAssetInfo().GetId() == VIDEO_VERSION_ID_DEFAULT));
      return true;
    }
    case LISTITEM_IS_UPDATING:
    {
      // A change answered within this isn't shown, so the local library never shows it
      static constexpr std::chrono::milliseconds SHOWN_AFTER{250};
      const std::optional<KODI::MEDIA::Capability> aspect{
          KODI::MEDIA::CapabilityFromName(info.GetData3())};
      value = aspect && gitem && gitem->IsFileItem() &&
              CServiceBroker::GetLibraryManager().IsUpdating(*static_cast<const CFileItem*>(gitem),
                                                             *aspect, SHOWN_AFTER);
      return true;
    }
    ///////////////////////////////////////////////////////////////////////////////////////////////
    // LIBRARY_*
    ///////////////////////////////////////////////////////////////////////////////////////////////
    case LIBRARY_HAS_VIDEO:
    {
      value = GetLibraryBool(LIBRARY_HAS_MOVIES) || GetLibraryBool(LIBRARY_HAS_TVSHOWS) ||
              GetLibraryBool(LIBRARY_HAS_MUSICVIDEOS);
      return true;
    }
    case LIBRARY_HAS_ROLE:
    {
      std::string strRole = info.GetData3();
      ForgetOutdated();
      // Find value for role if already stored
      int artistcount = -1;
      for (const auto& [role, artists] : m_libraryRoleCounts)
      {
        if (StringUtils::EqualsNoCase(strRole, role))
        {
          artistcount = artists;
          break;
        }
      }
      // Otherwise get from DB and store
      if (artistcount < 0)
      {
        if (const std::optional<bool> has{
                CServiceBroker::GetLibraryManager().HasPeopleInRole(strRole, MEDIA::TYPE::SONG)})
        {
          artistcount = *has ? 1 : 0;
          m_libraryRoleCounts.emplace_back(strRole, artistcount);
        }
      }
      value = artistcount > 0;
      return true;
    }
    case LIBRARY_HAS_NODE:
    {
      const CURL url(info.GetData3());
      const std::shared_ptr<CProfileManager> profileManager =
          CServiceBroker::GetSettingsComponent()->GetProfileManager();
      CFileItemList items;

      std::string libDir = profileManager->GetLibraryFolder();
      XFILE::CDirectory::GetDirectory(libDir, items, "", XFILE::DIR_FLAG_NO_FILE_DIRS);
      if (items.IsEmpty())
        libDir = "special://xbmc/system/library/";

      std::string nodePath = URIUtils::AddFileToFolder(libDir, url.GetHostName() + "/");
      nodePath = URIUtils::AddFileToFolder(nodePath, url.GetFileName());
      value = CFileUtils::Exists(nodePath);
      return true;
    }
    case LIBRARY_IS_SCANNING:
    {
      value = (CMusicLibraryQueue::GetInstance().IsScanningLibrary() ||
               CVideoLibraryQueue::GetInstance().IsScanningLibrary());
      return true;
    }
    case LIBRARY_IS_SCANNING_VIDEO:
    {
      value = CVideoLibraryQueue::GetInstance().IsScanningLibrary();
      return true;
    }
    case LIBRARY_IS_SCANNING_MUSIC:
    {
      value = CMusicLibraryQueue::GetInstance().IsScanningLibrary();
      return true;
    }
    default:
      break;
  }

  return false;
}

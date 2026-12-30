/*
 *  Copyright (C) 2013-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "DirectoryProvider.h"

#include "ContextMenuManager.h"
#include "FileItem.h"
#include "ServiceBroker.h"
#include "addons/AddonEvents.h"
#include "addons/AddonManager.h"
#include "addons/RepositoryUpdater.h"
#include "favourites/FavouritesService.h"
#include "filesystem/Directory.h"
#include "interfaces/AnnouncementManager.h"
#include "interfaces/IAnnouncer.h"
#include "jobs/JobManager.h"
#include "library/LibraryManager.h"
#include "music/MusicFileItemClassify.h"
#include "music/MusicThumbLoader.h"
#include "pictures/PictureThumbLoader.h"
#include "pvr/PVRManager.h"
#include "pvr/PVRThumbLoader.h"
#include "resources/LocalizeStrings.h"
#include "resources/ResourcesComponent.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "utils/ArtTypes.h"
#include "utils/DefaultArt.h"
#include "utils/ExecString.h"
#include "utils/PlayerUtils.h"
#include "utils/SortUtils.h"
#include "utils/StringUtils.h"
#include "utils/URIUtils.h"
#include "utils/Variant.h"
#include "utils/XMLUtils.h"
#include "utils/guilib/GUIBuiltinsUtils.h"
#include "utils/guilib/GUIContentUtils.h"
#include "utils/log.h"
#include "video/VideoFileItemClassify.h"
#include "video/VideoInfoTag.h"
#include "video/VideoThumbLoader.h"
#include "video/guilib/VideoGUIUtils.h"
#include "video/guilib/VideoPlayActionProcessor.h"
#include "video/guilib/VideoSelectActionProcessor.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <iterator>
#include <memory>
#include <mutex>
#include <utility>
#include <variant>

#include <tinyxml2.h>

using namespace XFILE;
using namespace KODI;
using namespace KODI::MESSAGING;
using namespace KODI::UTILS::GUILIB;
using namespace PVR;

class CDirectoryProvider::CSubscriber : public ANNOUNCEMENT::IAnnouncer
{
public:
  explicit CSubscriber(ISubscriberCallback& invalidate) : m_callback(invalidate)
  {
    CServiceBroker::GetAnnouncementManager()->AddAnnouncer(
        this, ANNOUNCEMENT::LibraryBackend | ANNOUNCEMENT::Player | ANNOUNCEMENT::GUI);
  }
  ~CSubscriber() override { CServiceBroker::GetAnnouncementManager()->RemoveAnnouncer(this); }

  virtual bool IsReadyToUse() const { return true; }

protected:
  bool OnEventPublished(Topic topic = Topic::UNSPECIFIED)
  {
    return m_callback.OnEventPublished(topic);
  }

private:
  CSubscriber() = delete;

  // IAnnouncer implementation
  void OnPlayerEvent(const ANNOUNCEMENT::PlayerEvent& event) override
  {
    namespace PLAYER = ANNOUNCEMENT::EVENT::PLAYER;
    if (std::holds_alternative<PLAYER::Play>(event) ||
        std::holds_alternative<PLAYER::Resume>(event) ||
        std::holds_alternative<PLAYER::Stop>(event))
      OnEventPublished(Topic::PLAYER);
  }

  void OnLibraryBackendEvent(const ANNOUNCEMENT::LibraryBackendEvent& event) override
  {
    namespace LIBRARY = ANNOUNCEMENT::EVENT::LIBRARY;
    // A change names the types it affects; none for anything
    const std::vector<KODI::MEDIA::MediaType>* affected{nullptr};
    if (const auto* update = std::get_if<LIBRARY::Update>(&event))
      affected = &update->affected;
    else if (const auto* refresh = std::get_if<LIBRARY::Refresh>(&event))
      affected = &refresh->affected;
    if (affected && !affected->empty() && !m_callback.ListsAnyOf(*affected))
      return;
    OnEventPublished();
  }

  CCriticalSection m_critSection;
  ISubscriberCallback& m_callback;
};

namespace
{
class CAddonsSubscriber : public CDirectoryProvider::CSubscriber
{
public:
  explicit CAddonsSubscriber(ISubscriberCallback& invalidate)
    : CDirectoryProvider::CSubscriber(invalidate)
  {
    CServiceBroker::GetAddonMgr().Events().Subscribe(
        this,
        [this](const ADDON::AddonEvent& event)
        {
          if (typeid(event) == typeid(ADDON::AddonEvents::Enabled) ||
              typeid(event) == typeid(ADDON::AddonEvents::Disabled) ||
              typeid(event) == typeid(ADDON::AddonEvents::ReInstalled) ||
              typeid(event) == typeid(ADDON::AddonEvents::UnInstalled) ||
              typeid(event) == typeid(ADDON::AddonEvents::MetadataChanged) ||
              typeid(event) == typeid(ADDON::AddonEvents::AutoUpdateStateChanged))
          {
            OnEventPublished();
          }
        });

    CServiceBroker::GetRepositoryUpdater().Events().Subscribe(
        this, [this](const ADDON::CRepositoryUpdater::RepositoryUpdated& /*event*/)
        { OnEventPublished(); });
  }
  ~CAddonsSubscriber() override
  {
    CServiceBroker::GetRepositoryUpdater().Events().Unsubscribe(this);
    CServiceBroker::GetAddonMgr().Events().Unsubscribe(this);
  }
};

class CPVRSubscriber : public CDirectoryProvider::CSubscriber
{
public:
  explicit CPVRSubscriber(ISubscriberCallback& invalidate)
    : CDirectoryProvider::CSubscriber(invalidate)
  {
    CServiceBroker::GetPVRManager().Events().Subscribe(
        this,
        [this](const PVR::PVREvent& event)
        {
          if (event == PVR::PVREvent::ManagerStarted)
            m_pvrStarted.test_and_set();
          else if (event == PVR::PVREvent::ManagerStarting ||
                   event == PVR::PVREvent::ManagerStopping ||
                   event == PVR::PVREvent::ManagerStopped)
            m_pvrStarted.clear();

          if (!m_pvrStarted.test())
            return;

          using enum PVR::PVREvent;
          if (event == ManagerStarted || event == ManagerStopped ||
              event == RecordingsInvalidated || event == TimersInvalidated ||
              event == ChannelGroupsInvalidated || event == SavedSearchesInvalidated ||
              event == ClientsInvalidated || event == ClientsPrioritiesInvalidated)
          {
            OnEventPublished();
          }
        });

    if (CServiceBroker::GetPVRManager().IsStarted())
      m_pvrStarted.test_and_set();
  }
  ~CPVRSubscriber() override { CServiceBroker::GetPVRManager().Events().Unsubscribe(this); }

  bool IsReadyToUse() const override { return m_pvrStarted.test(); }

private:
  std::atomic_flag m_pvrStarted{};
};

class CFavouritesSubscriber : public CDirectoryProvider::CSubscriber
{
public:
  explicit CFavouritesSubscriber(ISubscriberCallback& invalidate)
    : CDirectoryProvider::CSubscriber(invalidate)
  {
    CServiceBroker::GetFavouritesService().Events().Subscribe(
        this,
        [this](const CFavouritesService::FavouritesUpdated& /*event*/) { OnEventPublished(); });
  }
  ~CFavouritesSubscriber() override
  {
    CServiceBroker::GetFavouritesService().Events().Unsubscribe(this);
  }
};

//! Lists library content, which changes when a library backend comes online or goes offline
class CLibrarySubscriber : public CDirectoryProvider::CSubscriber
{
public:
  explicit CLibrarySubscriber(ISubscriberCallback& invalidate)
    : CDirectoryProvider::CSubscriber(invalidate)
  {
    CServiceBroker::GetLibraryManager().Events().Subscribe(
        this, [this](const LIBRARIES::BackendsChanged& /*event*/) { OnEventPublished(); });
  }
  ~CLibrarySubscriber() override { CServiceBroker::GetLibraryManager().Events().Unsubscribe(this); }
};

std::unique_ptr<CDirectoryProvider::CSubscriber> GetSubscriber(const std::string& url,
                                                               ISubscriberCallback& invalidate)
{
  if (URIUtils::IsProtocol(url, "addons"))
    return std::make_unique<CAddonsSubscriber>(invalidate);
  else if (URIUtils::IsProtocol(url, "pvr"))
    return std::make_unique<CPVRSubscriber>(invalidate);
  else if (URIUtils::IsProtocol(url, "favourites"))
    return std::make_unique<CFavouritesSubscriber>(invalidate);
  else if (URIUtils::IsProtocol(url, "media") || URIUtils::IsProtocol(url, "library") ||
           URIUtils::HasExtension(url, ".xsp"))
    return std::make_unique<CLibrarySubscriber>(invalidate);
  else
    return std::make_unique<CDirectoryProvider::CSubscriber>(invalidate);
}

constexpr char LOAD_JOB_TYPE[] = "directoryload";

//! The loader of each kind of item, made as needed
using ThumbLoaders = std::map<InfoTagType, std::shared_ptr<CThumbLoader>>;

//! Which loader loads an item
InfoTagType TypeOf(const CFileItem& item)
{
  using enum InfoTagType;

  if (VIDEO::IsVideo(item))
    return VIDEO;
  if (MUSIC::IsAudio(item))
    return AUDIO;
  if (item.IsPicture())
    return PICTURE;
  if (item.IsPVRChannelGroup())
    return PVR;
  return PROGRAM;
}

class CDirectoryJob : public CJob
{
public:
  CDirectoryJob(const std::string& url,
                const std::string& target,
                SortDescription sort,
                int limit,
                CDirectoryProvider::BrowseMode browse,
                int parentID)
    : m_url(url),
      m_targetKey(target),
      m_target(target),
      m_sort(sort),
      m_limit(limit),
      m_browse(browse),
      m_parentID(parentID)
  {
  }
  ~CDirectoryJob() override = default;

  const char* GetType() const override { return "directory"; }
  bool Equals(const CJob* job) const override
  {
    if (strcmp(job->GetType(), GetType()) == 0)
    {
      const auto* dirJob = dynamic_cast<const CDirectoryJob*>(job);
      if (dirJob && dirJob->m_url == m_url && dirJob->m_targetKey == m_targetKey &&
          dirJob->m_sort.sortBy == m_sort.sortBy && dirJob->m_sort.sortOrder == m_sort.sortOrder &&
          dirJob->m_sort.sortAttributes == m_sort.sortAttributes &&
          dirJob->m_sort.limitStart == m_sort.limitStart &&
          dirJob->m_sort.limitEnd == m_sort.limitEnd && dirJob->m_limit == m_limit &&
          dirJob->m_browse == m_browse && dirJob->m_parentID == m_parentID)
        return true;
    }
    return false;
  }

  bool DoWork() override
  {
    CFileItemList items;
    if (CDirectory::GetDirectory(m_url, items, "", DIR_FLAG_DEFAULTS))
    {
      m_content = items.GetContent();
      // sort the items if necessary
      if (m_sort.sortBy != SortBy::NONE)
        items.Sort(m_sort);

      // limit must not exceed the number of items
      int limit = (m_limit == 0) ? items.Size() : std::min(static_cast<int>(m_limit), items.Size());
      if (limit < items.Size())
        m_items.reserve(limit + 1);
      else
        m_items.reserve(limit);

      // What is quick, such as the art of the local libraries, shows with the items; what is slow
      // is loaded once they show (CDirectoryLoadJob)
      for (int i = 0; i < limit; i++)
      {
        auto item{std::make_shared<CGUIStaticItem>(*items[i])};
        if (item->HasProperty("node.visible"))
          item->SetVisibleCondition(item->GetProperty("node.visible").asString(), m_parentID);
        GetThumbLoader(item)->LoadItemCached(item.get());
        m_items.emplace_back(std::move(item));
      }

      if (items.HasProperty("node.target"))
        m_target = items.GetProperty("node.target").asString();

      if ((m_browse == CDirectoryProvider::BrowseMode::ALWAYS && !items.IsEmpty()) ||
          (m_browse == CDirectoryProvider::BrowseMode::AUTO && limit < items.Size()))
      {
        // Add a special item to the end of the list, which can be used to open the
        // full listing containing all items in the given target window.
        if (!m_target.empty())
        {
          CFileItem item(m_url, true);
          item.SetLabel(
              CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(22082)); // More...
          item.SetArt(ART::TYPE::ICON, ART::DEFAULT::FOLDER);
          item.SetProperty("node.target", m_target);
          item.SetProperty("node.type", "target_folder"); // make item identifiable, e.g. by skins

          m_items.emplace_back(std::make_shared<CGUIStaticItem>(item));
        }
        else
          CLog::LogF(LOGWARNING, "Cannot add 'More...' item to list. No target window given.");
      }
    }
    return true;
  }

  const std::vector<CGUIStaticItemPtr>& GetItems() const { return m_items; }
  const std::string& GetTarget() const { return m_target; }
  const std::string& GetContent() const { return m_content; }
  const ThumbLoaders& GetThumbLoaders() const { return m_thumbloaders; }

  std::shared_ptr<CThumbLoader> GetThumbLoader(const std::shared_ptr<CGUIStaticItem>& item)
  {
    using enum InfoTagType;

    const InfoTagType type{TypeOf(*item)};
    switch (type)
    {
      case VIDEO:
        InitThumbLoader<CVideoThumbLoader>(type);
        break;
      case AUDIO:
        InitThumbLoader<CMusicThumbLoader>(type);
        break;
      case PICTURE:
        InitThumbLoader<CPictureThumbLoader>(type);
        break;
      case PVR:
        InitThumbLoader<CPVRThumbLoader>(type);
        break;
      case PROGRAM:
        InitThumbLoader<CProgramThumbLoader>(type);
        break;
    }
    return m_thumbloaders[type];
  }

  template<class CThumbLoaderClass>
  void InitThumbLoader(InfoTagType type)
  {
    if (!m_thumbloaders.contains(type))
    {
      auto thumbLoader{std::make_shared<CThumbLoaderClass>()};
      thumbLoader->OnLoaderStart();
      m_thumbloaders.insert({type, std::move(thumbLoader)});
    }
  }

private:
  std::string m_url;
  std::string m_targetKey;
  std::string m_target;
  std::string m_content;
  SortDescription m_sort;
  unsigned int m_limit{10};
  CDirectoryProvider::BrowseMode m_browse{CDirectoryProvider::BrowseMode::AUTO};
  int m_parentID;
  std::vector<CGUIStaticItemPtr> m_items;
  ThumbLoaders m_thumbloaders;
};

//! Loads the art and details of a widget's items once they show, as a window's loader does
class CDirectoryLoadJob : public CJob
{
public:
  CDirectoryLoadJob(std::vector<CGUIStaticItemPtr> items, ThumbLoaders thumbloaders)
    : m_items(std::move(items)),
      m_thumbloaders(std::move(thumbloaders))
  {
  }

  const char* GetType() const override { return LOAD_JOB_TYPE; }

  bool DoWork() override
  {
    // The details video items lack, in batches, then what else is slow
    std::vector<CFileItem*> videoItems;
    for (const auto& item : m_items)
    {
      if (VIDEO::IsVideo(*item))
        videoItems.push_back(item.get());
    }
    if (const auto video{m_thumbloaders.find(InfoTagType::VIDEO)};
        video != m_thumbloaders.end() && !videoItems.empty())
      static_cast<CVideoThumbLoader&>(*video->second).Prefetch(videoItems);
    for (const auto& item : m_items)
    {
      if (ShouldCancel(0, 0))
        return false;
      if (const auto loader{m_thumbloaders.find(TypeOf(*item))}; loader != m_thumbloaders.end())
        loader->second->LoadItemLookup(item.get());
    }
    return true;
  }

private:
  std::vector<CGUIStaticItemPtr> m_items;
  ThumbLoaders m_thumbloaders;
};
} // unnamed namespace

CDirectoryProvider::CDirectoryProvider(const tinyxml2::XMLElement* element, int parentID)
  : IListProvider(parentID),
    m_nextJobTimer(this)
{
  assert(element);
  if (!element->NoChildren())
  {
    const char* target = element->Attribute("target");
    if (target)
      m_target.SetLabel(target, "", parentID);

    const char* sortMethod = element->Attribute("sortby");
    if (sortMethod)
      m_sortMethod.SetLabel(sortMethod, "", parentID);

    const char* sortOrder = element->Attribute("sortorder");
    if (sortOrder)
      m_sortOrder.SetLabel(sortOrder, "", parentID);

    const char* limit = element->Attribute("limit");
    if (limit)
      m_limit.SetLabel(limit, "", parentID);

    const char* browse = element->Attribute("browse");
    if (browse)
      m_browse.SetLabel(browse, "", parentID);

    m_url.SetLabel(element->FirstChild()->Value(), "", parentID);
  }
}

CDirectoryProvider::CDirectoryProvider(const CDirectoryProvider& other)
  : IListProvider(other),
    m_updateState(UpdateState::INVALIDATED),
    m_nextJobTimer(this),
    m_url(other.m_url),
    m_target(other.m_target),
    m_sortMethod(other.m_sortMethod),
    m_sortOrder(other.m_sortOrder),
    m_limit(other.m_limit),
    m_browse(other.m_browse),
    m_currentUrl(other.m_currentUrl),
    m_currentTarget(other.m_currentTarget),
    m_currentSort(other.m_currentSort),
    m_currentLimit(other.m_currentLimit),
    m_currentBrowse(other.m_currentBrowse)
{
}

CDirectoryProvider::~CDirectoryProvider()
{
  Reset();
}

std::unique_ptr<IListProvider> CDirectoryProvider::Clone()
{
  return std::make_unique<CDirectoryProvider>(*this);
}

void CDirectoryProvider::StartDirectoryJob()
{
  std::unique_lock lock(m_section);
  m_jobPending = false;
  m_lastJobStartedAt = std::chrono::system_clock::now();
  m_nextJobTimer.Stop();

  CLog::Log(LOGDEBUG, "CDirectoryProvider[{}]: refreshing...", m_currentUrl);
  m_jobID = CServiceBroker::GetJobManager()->AddJob(
      new CDirectoryJob(m_currentUrl, m_target.GetLabel(GetParentId(), false), m_currentSort,
                        m_currentLimit, m_currentBrowse, GetParentId()),
      this);
}

bool CDirectoryProvider::Update(bool forceRefresh)
{
  // we never need to force refresh here
  bool changed = false;
  bool fireJob = false;

  // update the URL & limit and fire off a new job if needed
  fireJob |= UpdateURL();
  fireJob |= UpdateSort();
  fireJob |= UpdateLimit();
  fireJob |= UpdateBrowse();
  fireJob &= !m_currentUrl.empty();

  std::unique_lock lock(m_section);
  if (m_updateState == UpdateState::INVALIDATED)
    fireJob = true;
  else if (m_updateState == UpdateState::DONE)
    changed = true;

  m_updateState = UpdateState::OK;

  if (fireJob)
  {
    if (m_jobID)
    {
      // Ignore update request for now.
      // We will start another update job once the currently running has finished.
      m_jobPending = true;
      changed = false;
    }
    else
    {
      if (m_jobPending)
      {
        // Ignore the update request.
        // We already have scheduled another update job.
        changed = false;
      }
      else
      {
        // Start a new update job.
        StartDirectoryJob();
      }
    }
  }

  if (!changed)
  {
    for (const auto& i : m_items)
      changed |= i->UpdateVisibility(GetParentId());
  }
  return changed; //! @todo Also returned changed if properties are changed (if so, need to update scroll to letter).
}

void CDirectoryProvider::Fetch(std::vector<std::shared_ptr<CGUIListItem>>& items)
{
  std::unique_lock lock(m_section);
  items.clear();
  for (const auto& i : m_items)
  {
    if (i->IsVisible())
      items.push_back(i);
  }
}

void CDirectoryProvider::Reset()
{
  {
    std::unique_lock lock(m_section);
    if (m_jobID)
      CServiceBroker::GetJobManager()->CancelJob(m_jobID);
    m_jobID = 0;
    if (m_loadJobID)
      CServiceBroker::GetJobManager()->CancelJob(m_loadJobID);
    m_loadJobID = 0;
    m_jobPending = false;
    m_lastJobStartedAt = {};
    m_nextJobTimer.Stop();
    m_items.clear();
    m_currentTarget.clear();
    m_currentContent.clear();
    m_currentUrl.clear();
    m_currentSort.sortBy = SortBy::NONE;
    m_currentSort.sortOrder = SortOrder::ASCENDING;
    m_currentLimit = 0;
    m_currentBrowse = BrowseMode::AUTO;
    m_updateState = UpdateState::OK;
  }

  {
    std::unique_lock subscriptionLock(m_subscriptionSection);
    m_subscriber.reset();
  }
}

void CDirectoryProvider::FreeResources(bool immediately)
{
  std::unique_lock lock(m_section);
  for (const auto& item : m_items)
    item->FreeMemory(immediately);
}

void CDirectoryProvider::OnJobComplete(unsigned int jobID, bool success, CJob* job)
{
  std::unique_lock lock(m_section);
  // The items show their art and details as the load job gives them each
  if (strcmp(job->GetType(), LOAD_JOB_TYPE) == 0)
  {
    if (jobID == m_loadJobID)
      m_loadJobID = 0;
    return;
  }

  if (success)
  {
    if (job->GetPendingCallbackCount() > 1)
    {
      // Deep copy items since other callbacks will also receive this job's results,
      // and each container needs independent visibility state and layout
      const auto& sourceItems = static_cast<CDirectoryJob*>(job)->GetItems();
      m_items.clear();
      m_items.reserve(sourceItems.size());
      for (const auto& item : sourceItems)
        m_items.emplace_back(std::make_shared<CGUIStaticItem>(*item));
    }
    else
    {
      m_items = static_cast<CDirectoryJob*>(job)->GetItems();
    }

    m_currentTarget = static_cast<CDirectoryJob*>(job)->GetTarget();
    m_currentContent = static_cast<CDirectoryJob*>(job)->GetContent();
    if (m_updateState == UpdateState::OK)
      m_updateState = UpdateState::DONE;

    // The items show right away; their art and details are loaded after, but not those of the
    // item leading to the full listing
    if (m_loadJobID)
      CServiceBroker::GetJobManager()->CancelJob(m_loadJobID);
    std::vector<CGUIStaticItemPtr> listed;
    std::ranges::copy_if(m_items, std::back_inserter(listed), [](const auto& item)
                         { return item->GetProperty("node.type").asString() != "target_folder"; });
    m_loadJobID = CServiceBroker::GetJobManager()->AddJob(
        new CDirectoryLoadJob(std::move(listed),
                              static_cast<CDirectoryJob*>(job)->GetThumbLoaders()),
        this, CJob::PRIORITY_LOW);
  }
  m_jobID = 0;

  if (m_jobPending)
  {
    // Handle delayed update request(s).

    using namespace std::chrono_literals;
    static constexpr auto JOB_RATE_LIMIT = 1s;
    const auto now{std::chrono::system_clock::now()};
    const auto nextJobAllowedAt{m_lastJobStartedAt + JOB_RATE_LIMIT};

    if (now >= nextJobAllowedAt)
    {
      // Finished job ended after job schedule timeslice was over. Start a new update job now.
      StartDirectoryJob();
    }
    else
    {
      // Finished job ended before job schedule timeslice was over. Start a new update job delayed.
      m_nextJobTimer.Start(
          std::chrono::duration_cast<std::chrono::milliseconds>(nextJobAllowedAt - now));
    }
  }
}

void CDirectoryProvider::OnTimeout()
{
  std::unique_lock lock(m_section);

  if (m_jobPending)
  {
    // Start a new update job.
    StartDirectoryJob();
  }
}

bool CDirectoryProvider::OnEventPublished(Topic topic /*= Topic::UNSPECIFIED*/)
{
  std::unique_lock lock(m_section);
  switch (topic)
  {
    case Topic::UNSPECIFIED:
      // Always invalidate.
      break;
    case Topic::PLAYER:
      // We don't need to do anything if there is no matching sort method.
      if (m_currentSort.sortBy != SortBy::NONE && m_currentSort.sortBy != SortBy::LAST_PLAYED &&
          m_currentSort.sortBy != SortBy::DATE_ADDED && m_currentSort.sortBy != SortBy::PLAYCOUNT &&
          m_currentSort.sortBy != SortBy::LAST_USED)
        return false;
      break;
  }
  m_updateState = UpdateState::INVALIDATED;
  return true;
}

bool CDirectoryProvider::ListsAnyOf(const std::vector<KODI::MEDIA::MediaType>& types) const
{
  std::unique_lock lock(m_section);
  // Values such as genres change with the items they're of; a listing of anything else can't tell
  const KODI::MEDIA::TYPE listed{KODI::MEDIA::MediaTypeFromName(m_currentContent)};
  if (!KODI::MEDIA::IsMedia(listed))
    return true;
  return std::ranges::any_of(types,
                             [this, listed](const KODI::MEDIA::MediaType& type)
                             {
                               return type == listed || (type.IsCustom() &&
                                                         type.Name() == m_currentContent);
                             });
}

std::string CDirectoryProvider::GetTarget(const CFileItem& item) const
{
  std::string target = item.GetProperty("node.target").asString();

  std::unique_lock lock(m_section);
  if (target.empty())
    target = m_currentTarget;
  if (target.empty())
    target = m_target.GetLabel(GetParentId(), false);

  return target;
}

bool CDirectoryProvider::OnClick(const std::shared_ptr<CGUIListItem>& item)
{
  std::shared_ptr<CFileItem> targetItem{std::static_pointer_cast<CFileItem>(item)};

  if (targetItem->IsFavourite())
  {
    targetItem = CServiceBroker::GetFavouritesService().ResolveFavourite(*targetItem);
    if (!targetItem)
      return false;
  }

  const CExecString exec{*targetItem, GetTarget(*targetItem)};
  const bool isPlayMedia{exec.GetFunction() == "playmedia"};

  // video select action setting is for files only, except exec func is playmedia...
  if (targetItem->HasVideoInfoTag() && (!targetItem->IsFolder() || isPlayMedia))
  {
    const std::string targetWindow{GetTarget(*targetItem)};
    if (!targetWindow.empty())
      targetItem->SetProperty("targetwindow", targetWindow);

    KODI::VIDEO::GUILIB::CVideoSelectActionProcessor proc{targetItem};
    if (proc.ProcessDefaultAction())
      return true;
  }

  // exec the execute string for the original (!) item
  const CFileItem& originalItem{*std::static_pointer_cast<CFileItem>(item)};
  const CFileItem fileItem{originalItem,
                           originalItem.HasProperty("node.target_url")
                               ? originalItem.GetProperty("node.target_url").asString()
                               : originalItem.GetPath()};

  return CGUIBuiltinsUtils::ExecuteAction({fileItem, GetTarget(fileItem)}, targetItem);
}

bool CDirectoryProvider::OnPlay(const std::shared_ptr<CGUIListItem>& item)
{
  std::shared_ptr<CFileItem> targetItem{std::static_pointer_cast<CFileItem>(item)};

  if (targetItem->IsFavourite())
  {
    targetItem = CServiceBroker::GetFavouritesService().ResolveFavourite(*targetItem);
    if (!targetItem)
      return false;
  }

  // video play action setting is for files and folders...
  if (targetItem->HasVideoInfoTag() ||
      (targetItem->IsFolder() && VIDEO::UTILS::IsItemPlayable(*targetItem)))
  {
    KODI::VIDEO::GUILIB::CVideoPlayActionProcessor proc{targetItem};
    if (proc.ProcessDefaultAction())
      return true;
  }

  if (CPlayerUtils::IsItemPlayable(*targetItem))
  {
    const CExecString exec{*targetItem, GetTarget(*targetItem)};
    if (exec.GetFunction() == "playmedia")
    {
      // exec as is
      return CGUIBuiltinsUtils::ExecuteAction(exec, targetItem);
    }
    else
    {
      // build a playmedia execute string for given target and exec this
      return CGUIBuiltinsUtils::ExecutePlayMediaAskResume(targetItem);
    }
  }
  return true;
}

bool CDirectoryProvider::OnInfo(const std::shared_ptr<CGUIListItem>& item)
{
  const auto fileItem{std::static_pointer_cast<CFileItem>(item)};
  const auto targetItem{fileItem->IsFavourite()
                            ? CServiceBroker::GetFavouritesService().ResolveFavourite(*fileItem)
                            : fileItem};

  return CGUIContentUtils::ShowInfoForItem(*targetItem);
}

bool CDirectoryProvider::OnContextMenu(const std::shared_ptr<CGUIListItem>& item)
{
  const auto fileItem{std::static_pointer_cast<CFileItem>(item)};
  const std::string target{GetTarget(*fileItem)};
  if (!target.empty())
    fileItem->SetProperty("targetwindow", target);

  return CONTEXTMENU::ShowFor(fileItem, CContextMenuManager::MAIN);
}

bool CDirectoryProvider::IsUpdating() const
{
  {
    std::unique_lock lock(m_section);
    if (m_jobID || m_jobPending || m_updateState == UpdateState::DONE ||
        m_updateState == UpdateState::INVALIDATED)
      return true;
  }

  std::unique_lock subscriptionLock(m_subscriptionSection);
  return m_subscriber && !m_subscriber->IsReadyToUse();
}

bool CDirectoryProvider::UpdateURL()
{
  std::string value;
  {
    std::unique_lock lock(m_section);
    value = m_url.GetLabel(GetParentId(), false);
    if (value == m_currentUrl)
      return false;

    m_currentUrl = value;
  }

  std::unique_lock subscriptionLock(m_subscriptionSection);
  m_subscriber = GetSubscriber(value, *this);
  return true;
}

bool CDirectoryProvider::UpdateLimit()
{
  std::unique_lock lock(m_section);
  unsigned int value = m_limit.GetIntValue(GetParentId());
  if (value == m_currentLimit)
    return false;

  m_currentLimit = value;
  return true;
}

bool CDirectoryProvider::UpdateBrowse()
{
  std::unique_lock lock(m_section);
  const std::string stringValue{m_browse.GetLabel(GetParentId(), false)};
  BrowseMode value{m_currentBrowse};
  if (StringUtils::EqualsNoCase(stringValue, "always"))
    value = BrowseMode::ALWAYS;
  else if (StringUtils::EqualsNoCase(stringValue, "auto"))
    value = BrowseMode::AUTO;
  else if (StringUtils::EqualsNoCase(stringValue, "never"))
    value = BrowseMode::NEVER;

  if (value == m_currentBrowse)
    return false;

  m_currentBrowse = value;
  return true;
}

bool CDirectoryProvider::UpdateSort()
{
  std::unique_lock lock(m_section);
  SortBy sortMethod(SortUtils::SortMethodFromString(m_sortMethod.GetLabel(GetParentId(), false)));
  SortOrder sortOrder(SortUtils::SortOrderFromString(m_sortOrder.GetLabel(GetParentId(), false)));
  if (sortOrder == SortOrder::NONE)
    sortOrder = SortOrder::ASCENDING;

  if (sortMethod == m_currentSort.sortBy && sortOrder == m_currentSort.sortOrder)
    return false;

  m_currentSort.sortBy = sortMethod;
  m_currentSort.sortOrder = sortOrder;
  m_currentSort.sortAttributes = SortAttributeIgnoreFolders;

  if (CServiceBroker::GetSettingsComponent()->GetSettings()->GetBool(
          CSettings::SETTING_FILELISTS_IGNORETHEWHENSORTING))
    m_currentSort.sortAttributes =
        static_cast<SortAttribute>(m_currentSort.sortAttributes | SortAttributeIgnoreArticle);

  return true;
}

/*
 *  Copyright (C) 2005-2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "SmartPlaylistDirectory.h"

#include "DbUrl.h"
#include "FileItem.h"
#include "FileItemList.h"
#include "ServiceBroker.h"
#include "filesystem/File.h"
#include "filesystem/FileDirectoryFactory.h"
#include "filesystem/MediaDirectory.h"
#include "library/DatabaseBackend.h"
#include "library/ILibraryBackend.h"
#include "library/LibraryManager.h"
#include "library/LibraryTotals.h"
#include "library/MediaPath.h"
#include "media/LibraryItemReference.h"
#include "media/LibraryQuery.h"
#include "media/LibraryQueryDatabase.h"
#include "media/LibraryQueryReferences.h"
#include "media/LibraryQueryType.h"
#include "playlists/PlayListTypes.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "utils/ContentNames.h"
#include "utils/ItemProperties.h"
#include "utils/SortUtils.h"
#include "utils/StringUtils.h"
#include "utils/log.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

using namespace KODI;
namespace LIBRARY_QUERY = KODI::MEDIA::LIBRARY_QUERY;

namespace
{
/*!
 * \brief The library path that lists what a query matches of one of its sources, carrying the
 * query as its xsp or filter option.
 * \param baseDir the path to list, or empty for the path of the source's items or of the
 * query's groups of them
 * \return nullopt if the library has no such path or the query cannot be written
 */
std::optional<std::string> PathOf(const LIBRARY_QUERY::Source& source,
                                  const MEDIA::CLibraryQuery& query,
                                  const std::string& baseDir,
                                  bool filter)
{
  std::string path{baseDir};
  if (path.empty())
  {
    const LIBRARY_QUERY::GROUP group{query.IsGrouped() ? query.GetGroup()
                                                       : LIBRARY_QUERY::GROUP::DEFAULT};
    const std::optional<std::string_view> listing{LIBRARY_QUERY::ListingPath(source, group)};
    if (!listing)
    {
      CLog::Log(LOGERROR,
                "Smart playlist \"{}\" cannot be listed: the library does not list the {} of {}",
                query.GetName(), LIBRARY_QUERY::NameOf(group, query.GetType()),
                PluralNameOf(source.itemType));
      return std::nullopt;
    }
    path = *listing;
  }

  const std::unique_ptr<CDbUrl> url{LIBRARY_QUERY::UrlOf(source.section)};
  if (!url->FromString(path))
  {
    return std::nullopt;
  }
  // The database lists performers only by default, and only album artists by a setting; a query
  // lists the artists of every role unless its rules narrow them
  if (source.section == MEDIA::MediaSection::MUSIC && url->GetType() == MEDIA::CONTENT::ARTISTS)
  {
    url->AddOption("role", "all");
    url->AddOption("albumartistsonly", false);
  }

  // Movie sets are built from the movies, and the database limits those of a random playlist
  // before they are grouped. The limit is for the sets, which are limited by the caller.
  MEDIA::CLibraryQuery listed{query};
  if (query.IsGrouped() && query.GetGroup() == LIBRARY_QUERY::GROUP::SET &&
      query.GetOrder() == SortBy::RANDOM)
    listed.SetLimit(0);

  std::string json;
  if (!listed.IsEmpty(filter) && !listed.SaveAsJson(json, !filter))
  {
    return std::nullopt;
  }
  const char* const option{filter ? "filter" : "xsp"};
  if (!json.empty())
  {
    url->AddOption(option, json);
  }
  else
  {
    url->RemoveOption(option);
  }
  return url->ToString();
}

//! What a library backend lists for a query of items of a type grouped this way; nullopt if none
std::optional<LIBRARIES::Kind> KindOf(LIBRARY_QUERY::GROUP group, MEDIA::TYPE itemType)
{
  using LIBRARIES::Facet;
  using LIBRARIES::Kind;
  using LIBRARY_QUERY::GROUP;
  namespace ROLE = LIBRARIES::ROLE;
  switch (group)
  {
    case GROUP::DEFAULT:
    case GROUP::NONE:
      // Music artists are people, in the roles the query's rules name
      if (itemType == MEDIA::TYPE::ARTIST)
        return Kind{Facet::PERSON};
      return Kind{itemType};
    case GROUP::GENRE:
      return Kind{Facet::CATEGORY, std::string{LIBRARIES::CATEGORY::GENRE}};
    case GROUP::STUDIO:
      return Kind{Facet::CATEGORY, std::string{LIBRARIES::CATEGORY::STUDIO}};
    case GROUP::COUNTRY:
      return Kind{Facet::CATEGORY, std::string{LIBRARIES::CATEGORY::COUNTRY}};
    case GROUP::TAG:
      return Kind{Facet::TAG};
    case GROUP::SET:
      return Kind{MEDIA::TYPE::VIDEO_COLLECTION};
    case GROUP::ALBUM:
      return Kind{MEDIA::TYPE::ALBUM};
    case GROUP::YEAR:
      return Kind{Facet::YEAR};
    case GROUP::ROLE:
      return Kind{Facet::ROLE};
    case GROUP::VIDEO_VERSION:
      // The local library's versions are named by their edition
      return Kind{Facet::VARIANT, std::string{LIBRARIES::VARIANT_LABEL::EDITION}};
    case GROUP::DIRECTOR:
      return Kind{Facet::PERSON, std::string{ROLE::DIRECTOR}};
    case GROUP::WRITER:
      return Kind{Facet::PERSON, std::string{ROLE::WRITER}};
    case GROUP::PERFORMER:
      // The artists of music in any role its rules name; the cast or the artists of videos
      if (LIBRARIES::CMediaPath::SectionOf(itemType) == "music")
        return Kind{Facet::PERSON};
      return Kind{Facet::PERSON,
                  std::string{itemType == MEDIA::TYPE::MUSIC_VIDEO ? ROLE::ARTIST : ROLE::ACTOR}};
    default:
      return std::nullopt;
  }
}

/*!
 * \brief The rules of a query, without its group and the backend it names: what narrows the items
 * of its group's node, which a request's kind and a backend already express.
 */
MEDIA::CLibraryQuery RulesOf(const MEDIA::CLibraryQuery& query)
{
  MEDIA::CLibraryQuery rules{query};
  rules.SetGroup(LIBRARY_QUERY::GROUP::DEFAULT);
  rules.SetGroupMixed(false);
  rules.SetBackend({});
  return rules;
}

/*!
 * \brief The media:// node whose listing gives the items a query lists of a source their paths:
 * the node of the query's group, narrowed by the query's rules, or the section of the source's
 * items for a query that isn't grouped.
 * \param backend the backend the query names, or empty for the combined listing
 * \return nullopt if media:// has no such node
 */
std::optional<LIBRARIES::CMediaPath> NodeOf(const std::string& backend,
                                            const LIBRARY_QUERY::Source& source,
                                            const LIBRARIES::Kind& kind,
                                            const MEDIA::CLibraryQuery& query)
{
  using LIBRARIES::CMediaPath;
  const std::string_view section{CMediaPath::SectionOf(source.itemType)};
  if (section.empty())
    return std::nullopt;
  // Items are reached by their identity paths below the section; people by the node of people
  if (!query.IsGrouped() && kind.facet == LIBRARIES::Facet::NONE)
    return backend.empty() ? CMediaPath::Combined(section)
                           : CMediaPath::OfBackend(backend, section);

  std::optional<CMediaPath> node{CMediaPath::OfKind(backend, section, kind)};
  if (!node)
    return std::nullopt;
  CMediaPath& path{*node};

  // What is listed below a group is narrowed by the query's rules; those of a query of people are
  // about the people, not about their items
  const MEDIA::CLibraryQuery rules{RulesOf(query)};
  std::string json;
  if (query.IsGrouped() && !rules.IsEmpty() && rules.SaveAsJson(json, false))
    path.SetFilter(json);
  return node;
}

//! The library backends besides the local library that list what a query matches of its sources
std::vector<std::shared_ptr<LIBRARIES::ILibraryBackend>> BackendsOf(
    const MEDIA::CLibraryQuery& query, const std::vector<LIBRARY_QUERY::Source>& sources)
{
  std::vector<std::shared_ptr<LIBRARIES::ILibraryBackend>> backends;
  const std::string& named{query.GetBackend()};
  for (const auto& backend : CServiceBroker::GetLibraryManager().GetBackends())
  {
    if (MEDIA::IsLocalLibrary(backend->GetId()) || (!named.empty() && named != backend->GetId()))
      continue;
    if (std::ranges::any_of(
            sources, [&backend](const LIBRARY_QUERY::Source& source)
            { return backend->Serves(LIBRARIES::CMediaPath::SectionOf(source.itemType)); }))
      backends.push_back(backend);
  }
  return backends;
}

/*!
 * \brief Lists what a query matches of one source from a library backend, each item with the path
 * a media:// listing of its node gives it.
 */
//! Adds a library's total of a listing to the totals of every library, unknown once one isn't
void AddTotal(std::optional<int>& total, std::optional<int> listed)
{
  if (total && listed)
    *total += *listed;
  else
    total.reset();
}

bool ListFromBackend(LIBRARIES::ILibraryBackend& backend,
                     const LIBRARY_QUERY::Source& source,
                     const MEDIA::CLibraryQuery& query,
                     const SortDescription& sorting,
                     CFileItemList& items,
                     std::optional<int>& total)
{
  if (!backend.Serves(LIBRARIES::CMediaPath::SectionOf(source.itemType)))
    return false;

  const LIBRARY_QUERY::GROUP group{query.IsGrouped() ? query.GetGroup()
                                                     : LIBRARY_QUERY::GROUP::DEFAULT};
  const std::optional<LIBRARIES::Kind> kind{KindOf(group, source.itemType)};
  const std::string named{query.GetBackend().empty() ? std::string{} : backend.GetId()};
  const std::optional<LIBRARIES::CMediaPath> node{kind ? NodeOf(named, source, *kind, query)
                                                       : std::nullopt};
  if (!node)
    return false;

  const MEDIA::CLibraryQuery rules{RulesOf(query)};
  // What the node lists, of the items its section has; below the section, the query's items
  const std::optional<LIBRARIES::ListRequest> nodeRequest{node->ToRequest()};
  LIBRARIES::ListRequest request;
  request.kind = nodeRequest ? nodeRequest->kind : *kind;
  request.of = nodeRequest ? nodeRequest->of : MEDIA::MediaType{source.itemType};
  request.query = rules.IsEmpty(false) ? nullptr : &rules;
  request.sorting = sorting;
  if (XFILE::CMediaDirectory::ListsVariants(request))
    request.details.insert(LIBRARIES::Detail::VARIANTS);
  CFileItemList listed;
  if (!CServiceBroker::GetLibraryManager().ListFrom(backend, request, listed))
    return false;
  AddTotal(total, LIBRARIES::TotalOf(listed));

  for (const auto& item : listed)
  {
    if (XFILE::CMediaDirectory::SetListedPath(*item, *node, *kind))
      items.Add(item);
    else
      CLog::LogF(LOGDEBUG, "{} listed {} without a reference of its own, left out", backend.GetId(),
                 item->GetLabel());
  }
  return true;
}

/*!
 * \brief Gives the groups the local library lists of a source the paths of their combined
 * listing, when the groups are merged by name with those of other backends.
 */
void SetCombinedPaths(const LIBRARY_QUERY::Source& source,
                      const MEDIA::CLibraryQuery& query,
                      CFileItemList& items)
{
  if (!query.IsGrouped())
    return;
  const std::optional<LIBRARIES::Kind> kind{KindOf(query.GetGroup(), source.itemType)};
  if (!kind || !LIBRARIES::CLibraryManager::MergesByName(*kind))
    return;
  const std::optional<LIBRARIES::CMediaPath> node{NodeOf({}, source, *kind, query)};
  if (!node)
    return;
  for (const auto& item : items)
  {
    if (item->IsFolder() && !item->SortsOnTop())
      XFILE::CMediaDirectory::SetListedPath(*item, *node, *kind);
  }
}
} // unnamed namespace

namespace XFILE
{
CSmartPlaylistDirectory::CSmartPlaylistDirectory() = default;

CSmartPlaylistDirectory::~CSmartPlaylistDirectory() = default;

bool CSmartPlaylistDirectory::GetDirectory(const CURL& url, CFileItemList& items)
{
  // Load in the SmartPlaylist and get the WHERE query
  MEDIA::CLibraryQuery playlist;
  if (!playlist.Load(url))
    return false;
  bool result = GetDirectory(playlist, items);
  if (result)
    items.SetProperty(ITEM::PROPERTY::LIBRARY_SMARTPLAYLIST, true);

  return result;
}

bool CSmartPlaylistDirectory::GetDirectory(const MEDIA::CLibraryQuery& playlist,
                                           CFileItemList& items,
                                           const std::string& strBaseDir /* = "" */,
                                           bool filter /* = false */)
{
  const auto settings{CServiceBroker::GetSettingsComponent()->GetSettings()};

  const std::optional<MEDIA::CLibraryQueryReferences> references{
      MEDIA::CLibraryQueryReferences::Resolve(playlist)};
  if (!references)
  {
    return false;
  }

  // A path to list is of one library, and only the source in that library is asked
  const LIBRARY_QUERY::TYPE type{playlist.GetType()};
  std::vector<LIBRARY_QUERY::Source> sources;
  for (const LIBRARY_QUERY::Source& source : LIBRARY_QUERY::SourcesOf(type))
  {
    if (strBaseDir.empty() || LIBRARY_QUERY::LibraryOf(strBaseDir) == source.section)
    {
      sources.push_back(source);
    }
  }
  if (sources.empty())
  {
    return false;
  }

  // Other library backends list what the query matches as well, unless the query names one. A
  // path to list is of the local library.
  const std::string& named{playlist.GetBackend()};
  const bool fromLocal{named.empty() || MEDIA::IsLocalLibrary(named)};
  const std::vector<std::shared_ptr<LIBRARIES::ILibraryBackend>> backends{
      strBaseDir.empty() && !MEDIA::IsLocalLibrary(named) ? BackendsOf(playlist, sources)
                                                          : decltype(backends){}};
  // Groups of several backends are merged by name and lead to their combined listing
  const bool combined{!backends.empty() && named.empty()};

  // Each library lists up to the limit; what more than one lists is merged, and an ordered merge
  // is then cut to the limit
  const bool merge{sources.size() > 1 || !backends.empty()};

  SortDescription sorting;
  if (playlist.GetLimit() > 0)
    sorting.limitEnd = playlist.GetLimit();
  sorting.sortBy = playlist.GetOrder();
  sorting.sortOrder = playlist.GetOrderAscending() ? SortOrder::ASCENDING : SortOrder::DESCENDING;
  sorting.sortAttributes = playlist.GetOrderAttributes();
  if (settings->GetBool(CSettings::SETTING_FILELISTS_IGNORETHEWHENSORTING))
    sorting.sortAttributes = (SortAttribute)(sorting.sortAttributes | SortAttributeIgnoreArticle);
  LIBRARY_QUERY::AddSortAttributes(type, sorting);
  items.SetSortIgnoreFolders((sorting.sortAttributes & SortAttributeIgnoreFolders) ==
                             SortAttributeIgnoreFolders);

  for (const std::string& virtualFolder : references->GetVirtualFolders())
  {
    CFileItemPtr pItem = std::make_shared<CFileItem>(virtualFolder, true);
    auto [dir, newItem]{CFileDirectoryFactory::Create(pItem->GetURL(), *pItem)};

    if (dir)
    {
      if (newItem)
        pItem = std::move(newItem);
      pItem->SetSpecialSort(SortSpecial::TOP);
      items.Add(pItem);
    }
  }

  bool success{false};
  CFileItemList merged;
  // The number of items every library matches, without the limit
  std::optional<int> total{0};
  for (const LIBRARY_QUERY::Source& source : sources)
  {
    if (!fromLocal)
      break;
    const std::optional<std::string> path{PathOf(source, playlist, strBaseDir, filter)};
    if (!path)
    {
      continue;
    }

    if (source.itemType == MEDIA::TYPE::MUSIC_VIDEO && items.Size() <= 0 && merged.Size() <= 0)
    {
      items.SetPath(*path);
    }
    if (combined)
    {
      CFileItemList listed;
      if (LIBRARY_QUERY::ListItems(source, *path, sorting, listed))
      {
        success = true;
        AddTotal(total, LIBRARIES::CDatabaseBackend::TotalOf(listed));
        SetCombinedPaths(source, playlist, listed);
        merged.Append(listed);
      }
    }
    else if (LIBRARY_QUERY::ListItems(source, *path, sorting, merge ? merged : items))
    {
      success = true;
      // Several sources listed into one list leave the total of the last
      AddTotal(total, sources.size() == 1
                          ? LIBRARIES::CDatabaseBackend::TotalOf(merge ? merged : items)
                          : std::nullopt);
    }
    items.SetProperty(ITEM::PROPERTY::PATH_DB, *path);
  }

  for (const LIBRARY_QUERY::Source& source : sources)
  {
    for (const auto& backend : backends)
    {
      if (ListFromBackend(*backend, source, playlist, sorting, merged, total))
        success = true;
    }
  }

  // A group several backends list is listed once
  if (const std::optional<LIBRARIES::Kind> kind{
          playlist.IsGrouped() ? KindOf(playlist.GetGroup(), sources.front().itemType)
                               : std::nullopt};
      combined && kind && LIBRARIES::CLibraryManager::MergesByName(*kind))
  {
    // Shared values are counted by each library
    total.reset();
    std::set<std::string, std::less<>> names;
    CFileItemList unique;
    for (const auto& item : merged)
    {
      if (!item->IsFolder() || item->SortsOnTop() ||
          names.insert(StringUtils::ToLower(item->GetLabel())).second)
        unique.Add(item);
    }
    merged.Clear();
    merged.Append(unique);
  }

  if (merge)
  {
    const bool ordered{playlist.GetOrder() != SortBy::NONE};
    if (ordered)
    {
      merged.Sort(sorting.sortBy, sorting.sortOrder, sorting.sortAttributes);
    }
    const int limit{ordered && playlist.GetLimit() > 0 ? static_cast<int>(playlist.GetLimit())
                                                       : merged.Size()};
    for (int i = 0; i < merged.Size() && i < limit; ++i)
    {
      items.Add(merged[i]);
    }
  }

  const LIBRARY_QUERY::GROUP group{playlist.GetGroup()};
  const std::string groupName{LIBRARY_QUERY::NameOf(group, type)};

  items.SetLabel(playlist.GetName());
  if (playlist.IsGrouped())
    items.SetContent(groupName);
  else
    items.SetContent(std::string{LIBRARY_QUERY::NameOf(type)});

  items.SetProperty(ITEM::PROPERTY::SORT_ORDER, (int)playlist.GetOrder());
  items.SetProperty(ITEM::PROPERTY::SORT_ASCENDING,
                    playlist.GetOrderDirection() == SortOrder::ASCENDING);
  if (group != LIBRARY_QUERY::GROUP::DEFAULT)
  {
    items.SetProperty(ITEM::PROPERTY::GROUP_BY, groupName);
    items.SetProperty(ITEM::PROPERTY::GROUP_MIXED, playlist.IsGroupMixed());
  }

  // The database can't order the groups of a grouped list by the order of the playlist.
  // So sort them by label, or randomly if the playlist asks for it. A limit only has a meaning
  // for a random list, and the database doesn't apply it to every kind of group, so apply it here.
  // A playlist with a group setting that is not applied ("none" or a mixed group) is not grouped,
  // so the order of the database is kept, unless the playlist has no order.
  if (items.Size() > 1 && (playlist.IsGrouped() || (group != LIBRARY_QUERY::GROUP::DEFAULT &&
                                                    playlist.GetOrder() == SortBy::NONE)))
  {
    items.Sort(playlist.GetOrder() == SortBy::RANDOM ? SortBy::RANDOM : SortBy::LABEL,
               SortOrder::ASCENDING,
               settings->GetBool(CSettings::SETTING_FILELISTS_IGNORETHEWHENSORTING)
                   ? SortAttributeIgnoreArticle
                   : SortAttributeNone);

    if (playlist.IsGrouped() && playlist.GetOrder() == SortBy::RANDOM && playlist.GetLimit() > 0)
    {
      // Virtual folders are sorted on top and don't count. The database can discard them,
      // e.g. when grouping movies by sets, so count the ones that are left.
      const size_t numOnTop = static_cast<size_t>(std::count_if(
          items.begin(), items.end(), [](const auto& item) { return item->SortsOnTop(); }));
      const size_t maxItems = numOnTop + playlist.GetLimit();
      while (static_cast<size_t>(items.Size()) > maxItems)
        items.Remove(items.Size() - 1);
    }
  }

  if (auto watchedMode = playlist.GetWatchedMode(); watchedMode.has_value())
    items.SetProperty(ITEM::PROPERTY::WATCHED_MODE, static_cast<int>(watchedMode.value()));

  // Hint for playlist files like STRM
  const PLAYLIST::Id playlistTypeHint{sources.back().section == MEDIA::MediaSection::MUSIC
                                          ? PLAYLIST::Id::TYPE_MUSIC
                                          : PLAYLIST::Id::TYPE_VIDEO};

  // Without a limit, the total is what is listed
  if (playlist.GetLimit() == 0)
    total = static_cast<int>(
        std::ranges::count_if(items, [](const auto& item) { return !item->SortsOnTop(); }));
  if (total)
    LIBRARIES::SetTotal(items, *total);

  // go through and set the playlist order
  for (int i = 0; i < items.Size(); i++)
  {
    CFileItemPtr item = items[i];
    item->SetProgramCount(i); //! @todo remove this hack for playlist order
    item->SetProperty("playlist_type_hint", static_cast<int>(playlistTypeHint));
  }

  return success;
}

bool CSmartPlaylistDirectory::ContainsFiles(const CURL& url)
{
  return true;
}

bool CSmartPlaylistDirectory::Remove(const CURL& url)
{
  return XFILE::CFile::Delete(url);
}
} // namespace XFILE

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "MediaDirectory.h"

#include "FileItem.h"
#include "FileItemList.h"
#include "ServiceBroker.h"
#include "URL.h"
#include "library/ILibraryBackend.h"
#include "library/LibraryManager.h"
#include "library/MediaPath.h"
#include "media/LibraryItemReference.h"
#include "media/LibraryQuery.h"
#include "resources/LocalizeStrings.h"
#include "resources/ResourcesComponent.h"
#include "utils/ArtTypes.h"
#include "utils/ItemProperties.h"
#include "utils/Variant.h"
#include "utils/log.h"
#include "video/VideoDatabase.h"
#include "video/VideoInfoTag.h"

#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <set>
#include <string_view>
#include <utility>

using namespace XFILE;
using namespace KODI;
using LIBRARIES::CMediaPath;

namespace
{
std::string Localized(int id)
{
  return CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(id);
}


void AddFolder(CFileItemList& items, const std::string& path, const std::string& label)
{
  auto item{std::make_shared<CFileItem>(path, true)};
  item->SetLabel(label);
  items.Add(item);
}

//! The content name of a listing of a kind
std::string ContentOf(const LIBRARIES::Kind& kind)
{
  switch (kind.facet)
  {
    case LIBRARIES::Facet::PERSON:
      return kind.role == LIBRARIES::ROLE::ARTIST ? "artists" : kind.role + "s";
    case LIBRARIES::Facet::YEAR:
      return "years";
    default:
      return MEDIA::PluralNameOf(kind.type);
  }
}

/*!
 * \brief Gives a listed item its path. Backends set none: a node with an identity gets its
 * identity path, a value of the listed node (a genre, a year, a person) the path below the node.
 * The database's items keep their own paths.
 * \return false for an item that can't have a path here, such as one without a reference
 */
bool SetPath(CFileItem& item, const LIBRARIES::ILibraryBackend& backend, const CMediaPath& path)
{
  if (MEDIA::IsLocalLibrary(backend.GetId()))
    return true;

  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  if (!reference || reference->backend != backend.GetId())
    return false;

  item.SetDynPath({});
  if (CMediaPath::HasIdentityPath(reference->type))
  {
    const bool folder{CMediaPath::HasChildren(reference->type)};
    item.SetFolder(folder);
    item = CFileItem{item, CMediaPath::IdentityPath(*reference, folder)};
    return true;
  }

  if (path.GetLevel() != CMediaPath::Level::NODE || !path.GetId().empty())
    return false;
  item.SetFolder(true);
  item = CFileItem{item, path.ValuePath(reference->id)};
  return true;
}

//! The details the caller of a listing asks for, such as JSON-RPC for the properties it wants
std::set<LIBRARIES::Detail> DetailsWantedBy(const CFileItemList& items)
{
  static constexpr std::array<std::pair<int, LIBRARIES::Detail>, 7> details{{
      {VideoDbDetailsCast, LIBRARIES::Detail::CAST},
      {VideoDbDetailsRating, LIBRARIES::Detail::RATINGS},
      {VideoDbDetailsTag, LIBRARIES::Detail::TAGS},
      {VideoDbDetailsUniqueID, LIBRARIES::Detail::UNIQUE_IDS},
      {VideoDbDetailsStream, LIBRARIES::Detail::STREAM_DETAILS},
      {VideoDbDetailsShowLink, LIBRARIES::Detail::SHOW_LINKS},
      {VideoDbDetailsBookmark, LIBRARIES::Detail::BOOKMARK},
  }};
  const int flags{
      items.GetProperty(ITEM::PROPERTY::SET_VIDEODB_DETAILS).asInteger32(VideoDbDetailsNone)};
  std::set<LIBRARIES::Detail> wanted;
  for (const auto& [flag, detail] : details)
  {
    if (flags & flag)
      wanted.insert(detail);
  }
  return wanted;
}

/*!
 * \brief Gives the listing of a node with an identity the item's name, art and show, asked from
 * its backend for that item alone and with no details. The art is set as it is and prefixed with
 * the item's type, such as "tvshow.poster" for the seasons of a TV show.
 */
void ShowItemOf(const CMediaPath& path, CFileItemList& items)
{
  const std::shared_ptr<CFileItem> item{CServiceBroker::GetLibraryManager().GetItem(
      {path.GetBackend(), MEDIA::MediaType::Of(path.GetType()), path.GetId()})};
  if (!item)
    return;

  if (!item->GetLabel().empty())
    items.SetLabel(item->GetLabel());
  items.AppendArt(item->GetArt());
  items.AppendArt(item->GetArt(), std::string{path.GetType()});
  // Video items have no thumb of their own
  if (items.HasArt(ART::TYPE::POSTER))
    items.SetArtFallback(ART::TYPE::THUMB, ART::TYPE::POSTER);
  else if (items.HasArt(ART::TYPE::BANNER))
    items.SetArtFallback(ART::TYPE::THUMB, ART::TYPE::BANNER);

  if (const CVideoInfoTag* tag{item->HasVideoInfoTag() ? item->GetVideoInfoTag() : nullptr})
  {
    const bool show{tag->GetMediaType() == MEDIA::TYPE::TV_SHOW};
    const std::string& showTitle{show ? tag->m_strTitle : tag->m_strShowTitle};
    if (!showTitle.empty())
      items.SetProperty("showtitle", showTitle);
    if (show)
      items.SetProperty("showplot", tag->m_strPlot);
  }
}

//! Lists a node of a backend
bool ListNode(LIBRARIES::ILibraryBackend& backend, const CMediaPath& path, CFileItemList& items)
{
  std::optional<LIBRARIES::ListRequest> request{path.ToRequest()};
  if (!request)
    return false;
  request->details = DetailsWantedBy(items);

  MEDIA::CLibraryQuery query;
  if (!path.GetFilter().empty())
  {
    if (!query.LoadFromJson(path.GetFilter()))
      return false;
    request->query = &query;
  }

  CFileItemList listed;
  if (!backend.List(*request, listed))
    return false;

  for (const auto& item : listed)
  {
    if (SetPath(*item, backend, path))
      items.Add(item);
    else
      CLog::LogF(LOGDEBUG, "{} listed {} without a reference of its own, left out", backend.GetId(),
                 item->GetLabel());
  }
  items.SetContent(ContentOf(request->kind));
  return true;
}
} // namespace

std::string CMediaDirectory::LabelOf(std::string_view name)
{
  static const std::map<std::string_view, int, std::less<>> labels{
      {"movies", 342},      {"tvshows", 20343}, {"musicvideos", 20389}, {"music", 2},
      {"titles", 10024},    {"genres", 135},    {"years", 652},         {"actors", 344},
      {"directors", 20348}, {"writers", 20418}, {"studios", 20388},     {"countries", 20451},
      {"sets", 20434},      {"tags", 20459},    {"artists", 133},       {"albums", 132},
      {"songs", 134},       {"content", 14022},
  };
  const auto it{labels.find(name)};
  return it != labels.end() ? Localized(it->second) : std::string{name};
}

bool CMediaDirectory::GetDirectory(const CURL& url, CFileItemList& items)
{
  const std::optional<CMediaPath> path{CMediaPath::Parse(url.Get())};
  if (!path)
    return false;

  auto& manager{CServiceBroker::GetLibraryManager()};
  switch (path->GetLevel())
  {
    case CMediaPath::Level::ROOT:
      AddFolder(items, CMediaPath::OfBackend("").ToString(), Localized(14022));
      return true;

    case CMediaPath::Level::BACKENDS:
      for (const auto& backend : manager.GetBackends())
        AddFolder(items, CMediaPath::OfBackend(backend->GetId()).ToString(), backend->GetName());
      return true;

    default:
      break;
  }

  const std::shared_ptr<LIBRARIES::ILibraryBackend> backend{manager.GetBackend(path->GetBackend())};
  if (!backend)
  {
    CLog::LogF(LOGDEBUG, "no library backend {} for {}", path->GetBackend(), url.GetRedacted());
    return false;
  }
  items.SetLabel(backend->GetName());

  switch (path->GetLevel())
  {
    case CMediaPath::Level::INSTANCE:
      AddFolder(items, CMediaPath::OfBackend(backend->GetId()).ToString() + "content/",
                CMediaDirectory::LabelOf("content"));
      return true;

    case CMediaPath::Level::CONTENT:
      for (const std::string_view section : CMediaPath::Sections())
      {
        if (backend->Offers(section))
          AddFolder(items, CMediaPath::OfBackend(backend->GetId(), section).ToString(),
                    CMediaDirectory::LabelOf(section));
      }
      return true;

    case CMediaPath::Level::SECTION:
      for (const std::string_view node : CMediaPath::NodesOf(path->GetSection()))
      {
        AddFolder(items,
                  CMediaPath::OfBackend(backend->GetId(), path->GetSection(), node).ToString(),
                  CMediaDirectory::LabelOf(node));
      }
      return true;

    case CMediaPath::Level::NODE:
      return ListNode(*backend, *path, items);

    case CMediaPath::Level::ITEM:
    {
      if (!ListNode(*backend, *path, items))
        return false;
      ShowItemOf(*path, items);
      return true;
    }

    default:
      return false;
  }
}

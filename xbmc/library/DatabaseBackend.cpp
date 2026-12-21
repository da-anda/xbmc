/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "DatabaseBackend.h"

#include "DbUrl.h"
#include "FileItem.h"
#include "FileItemList.h"
#include "ServiceBroker.h"
#include "Util.h"
#include "interfaces/AnnouncementEvents.h"
#include "interfaces/AnnouncementManager.h"
#include "library/LibraryChanges.h"
#include "library/LibraryTotals.h"
#include "library/MediaPath.h"
#include "media/ItemCapabilities.h"
#include "media/LibraryItemReference.h"
#include "media/LibraryQuery.h"
#include "media/LibraryQueryDatabase.h"
#include "music/Album.h"
#include "music/MusicDatabase.h"
#include "music/MusicDbPaths.h"
#include "resources/LocalizeStrings.h"
#include "resources/ResourcesComponent.h"
#include "utils/StringUtils.h"
#include "utils/Variant.h"
#include "video/VideoDatabase.h"
#include "video/VideoDbPaths.h"
#include "video/VideoInfoTag.h"

#include <charconv>
#include <map>
#include <memory>
#include <set>
#include <variant>
#include <vector>

namespace KODI::LIBRARIES
{
namespace
{
/*!
 * What of an item an announced update changed, as far as it says: a play count, or the properties
 * it names as JSON-RPC does. Empty for anything.
 */
std::set<MEDIA::Capability> AspectsOf(const ANNOUNCEMENT::EVENT::LIBRARY::Update& update)
{
  using enum MEDIA::Capability;
  static const std::map<std::string, MEDIA::Capability, std::less<>> NAMES{
      {"playcount", PLAY_STATE},   {"lastplayed", PLAY_STATE}, {"resume", RESUME},
      {"userrating", USER_RATING}, {"art", CHOOSE_ART},        {"title", EDIT_DETAILS},
      {"sorttitle", EDIT_DETAILS},
  };
  std::set<MEDIA::Capability> aspects;
  if (update.playCount)
    aspects.insert(PLAY_STATE);
  if (update.properties && update.properties->isObject())
  {
    for (auto it = update.properties->begin_map(); it != update.properties->end_map(); ++it)
    {
      const auto name{NAMES.find(it->first)};
      if (name == NAMES.end())
        return {};
      aspects.insert(name->second);
    }
  }
  else if (!update.playCount)
    return {};
  return aspects;
}

//! The field of a library query a value of a kind is given in; empty if there is none
std::string FieldOf(const Kind& kind)
{
  if (kind.facet == Facet::YEAR)
    return "year";
  if (kind.facet == Facet::ROLE)
    return "role";
  if (kind.facet == Facet::TAG)
    return "tag";
  if (kind.facet == Facet::CATEGORY)
    return std::string{CMediaPath::QueryFieldOfCategory(kind.subtype)};
  return {};
}

/*!
 * The request's query with a rule for the value its parent is, such as a genre's name or a year.
 * Nullopt if the value's kind can't be given in a query.
 */
std::optional<MEDIA::CLibraryQuery> QueryWithValue(const ListRequest& request)
{
  const std::string field{FieldOf(request.parent->kind)};
  const std::optional<MEDIA::LIBRARY_QUERY::TYPE> type{MEDIA::LIBRARY_QUERY::TypeOf(request.of)};
  if (field.empty() || !type)
    return std::nullopt;

  CVariant json{CVariant::VariantTypeObject};
  if (request.query)
    request.query->Save(json);
  json["type"] = std::string{MEDIA::LIBRARY_QUERY::NameOf(*type)};
  CVariant rule{CVariant::VariantTypeObject};
  rule["field"] = field;
  rule["operator"] = "is";
  rule["value"] = CVariant{CVariant::VariantTypeArray};
  rule["value"].push_back(request.parent->reference.id);
  CVariant rules{CVariant::VariantTypeObject};
  rules["and"] = CVariant{CVariant::VariantTypeArray};
  if (json.isMember("rules"))
    rules["and"].push_back(json["rules"]);
  rules["and"].push_back(rule);
  json["rules"] = rules;

  MEDIA::CLibraryQuery query;
  if (!query.Load(json))
    return std::nullopt;
  return query;
}

//! The group a listing of a kind of item is, or NONE for the items themselves
std::optional<MEDIA::LIBRARY_QUERY::GROUP> GroupOf(const Kind& kind, MEDIA::TYPE of)
{
  using MEDIA::LIBRARY_QUERY::GROUP;
  using enum MEDIA::TYPE;
  switch (kind.facet)
  {
    case Facet::YEAR:
      return GROUP::YEAR;
    case Facet::ROLE:
      return GROUP::ROLE;
    case Facet::TAG:
      return GROUP::TAG;
    case Facet::CATEGORY:
      if (kind.subtype == CATEGORY::GENRE)
        return GROUP::GENRE;
      if (kind.subtype == CATEGORY::STUDIO)
        return GROUP::STUDIO;
      if (kind.subtype == CATEGORY::COUNTRY)
        return GROUP::COUNTRY;
      return std::nullopt;
    case Facet::PERSON:
      if (kind.subtype == ROLE::DIRECTOR)
        return GROUP::DIRECTOR;
      if (kind.subtype == ROLE::WRITER)
        return GROUP::WRITER;
      if (kind.subtype == ROLE::ACTOR || kind.subtype == ROLE::ARTIST)
        return GROUP::PERFORMER;
      return std::nullopt;
    default:
      break;
  }
  if (kind.type == of)
    return GROUP::NONE;
  switch (kind.type)
  {
    case VIDEO_COLLECTION:
      return GROUP::SET;
    case ALBUM:
      return GROUP::ALBUM;
    default:
      return std::nullopt;
  }
}

/*!
 * The items added last, listed by the databases' own queries.
 * \return nullopt for a request that isn't for them
 */
std::optional<bool> ListAddedLast(const ListRequest& request, CFileItemList& items)
{
  using enum MEDIA::TYPE;

  const SortDescription& sorting{request.sorting};
  if (sorting.sortBy != SortBy::DATE_ADDED || sorting.sortOrder != SortOrder::DESCENDING ||
      sorting.limitStart != 0 || request.parent || request.query ||
      request.kind.facet != Facet::NONE)
    return std::nullopt;

  const unsigned int count{sorting.limitEnd > 0 ? static_cast<unsigned int>(sorting.limitEnd) : 0};
  switch (request.kind.type)
  {
    case MOVIE:
    case EPISODE:
    case MUSIC_VIDEO:
    {
      CVideoDatabase db;
      return db.Open() && db.GetRecentlyAdded(request.kind.type, items, count);
    }
    case SONG:
    {
      CMusicDatabase db;
      return db.Open() && db.GetRecentlyAddedAlbumSongs(MUSIC::DB_PATH::SONGS, items, count);
    }
    case ALBUM:
    {
      CMusicDatabase db;
      std::vector<CAlbum> albums;
      if (!db.Open() || !db.GetRecentlyAddedAlbums(albums, count))
        return false;
      for (const CAlbum& album : albums)
      {
        items.Add(std::make_shared<CFileItem>(
            StringUtils::Format("{}{}/", MUSIC::DB_PATH::ALBUMS, album.idAlbum), album));
      }
      return true;
    }
    default:
      return std::nullopt;
  }
}
} // namespace

CDatabaseBackend::CDatabaseBackend(Database database, std::weak_ptr<CLibraryChanges> changes)
  : m_database(database),
    m_id(database == Database::MUSIC ? MEDIA::LOCAL_MUSIC_LIBRARY : MEDIA::LOCAL_VIDEO_LIBRARY),
    m_changes(std::move(changes))
{
  if (const auto announcer{CServiceBroker::GetAnnouncementManager()};
      announcer && !m_changes.expired())
  {
    announcer->AddAnnouncer(this, m_database == Database::MUSIC ? ANNOUNCEMENT::AudioLibrary
                                                                : ANNOUNCEMENT::VideoLibrary);
    m_listening = true;
  }
}

CDatabaseBackend::~CDatabaseBackend()
{
  if (const auto announcer{CServiceBroker::GetAnnouncementManager()}; announcer && m_listening)
    announcer->RemoveAnnouncer(this);
}

void CDatabaseBackend::OnVideoLibraryEvent(const ANNOUNCEMENT::VideoLibraryEvent& event)
{
  Report(event);
}

void CDatabaseBackend::OnAudioLibraryEvent(const ANNOUNCEMENT::AudioLibraryEvent& event)
{
  Report(event);
}

void CDatabaseBackend::Report(const ANNOUNCEMENT::LibraryEvent& event)
{
  namespace LIBRARY = ANNOUNCEMENT::EVENT::LIBRARY;
  const std::shared_ptr<CLibraryChanges> changes{m_changes.lock()};
  if (!changes)
    return;

  if (std::holds_alternative<LIBRARY::ScanStarted>(event))
    m_scanning = true;
  else if (std::holds_alternative<LIBRARY::CleanStarted>(event))
    m_cleaning = true;
  if (std::holds_alternative<LIBRARY::ScanStarted>(event) ||
      std::holds_alternative<LIBRARY::CleanStarted>(event))
    return;

  // Listings are cached, by path
  if (m_database == Database::MUSIC)
    CUtil::DeleteMusicDatabaseDirectoryCache();
  else
    CUtil::DeleteVideoDatabaseDirectoryCache();

  if (std::holds_alternative<LIBRARY::ScanFinished>(event))
    m_scanning = false;
  else if (std::holds_alternative<LIBRARY::CleanFinished>(event))
    m_cleaning = false;
  if (std::holds_alternative<LIBRARY::ScanFinished>(event) ||
      std::holds_alternative<LIBRARY::CleanFinished>(event) ||
      std::holds_alternative<LIBRARY::Refresh>(event))
  {
    changes->ContentChanged(m_id, "");
    return;
  }
  if (m_scanning || m_cleaning || ANNOUNCEMENT::IsTransaction(event))
    return;

  if (const auto* update = std::get_if<LIBRARY::Update>(&event))
  {
    // Files and plugin items of no library are announced without an id
    if (update->id <= 0)
      return;
    // A type it has no name for may be anything
    if (update->type == MEDIA::TYPE::NONE)
      changes->ContentChanged(m_id, "");
    else if (update->added)
      changes->ItemsAdded(m_id, {{m_id, update->type, std::to_string(update->id)}});
    else
      changes->ItemsChanged(m_id, {{m_id, update->type, std::to_string(update->id)}},
                            AspectsOf(*update));
  }
  else if (const auto* remove = std::get_if<LIBRARY::Remove>(&event))
    changes->ItemsRemoved(m_id, {{m_id, remove->type, std::to_string(remove->id)}});
}

const std::string& CDatabaseBackend::GetId() const
{
  return m_id;
}

bool CDatabaseBackend::Keeps(MEDIA::TYPE type) const
{
  return MEDIA::LocalLibraryOf(type) == m_id;
}

std::string CDatabaseBackend::GetName() const
{
  return CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(
      m_database == Database::MUSIC ? 14237 : 14236);
}

std::vector<std::string> CDatabaseBackend::GetContentTypes() const
{
  std::vector<std::string> types;
  for (const std::string_view type : CMediaPath::Sections())
  {
    if ((type == "music") == (m_database == Database::MUSIC))
      types.emplace_back(type);
  }
  return types;
}

namespace
{
/*!
 * \brief The video database's path of the movies with a version type of a name: the database keeps
 * the edition of a version as its version type, and lists them by its id.
 */
std::optional<std::string> VersionTypePathOf(const std::string& name)
{
  CVideoDatabase database;
  CFileItemList types;
  if (!database.Open() || !database.GetVideoVersionsNav(VIDEO::DB_PATH::MOVIE_VIDEO_VERSIONS, types,
                                                        VideoDbContentType::MOVIES))
    return std::nullopt;
  for (const auto& type : types)
  {
    if (StringUtils::EqualsNoCase(type->GetLabel(), name))
      return type->GetPath();
  }
  return std::nullopt;
}
} // namespace

namespace
{
//! Whether a request lists the people of music or their roles, which the music database keeps as
//! its artists
bool ListsMusicPeople(const ListRequest& request)
{
  using enum MEDIA::TYPE;
  return (request.kind.facet == Facet::PERSON || request.kind.facet == Facet::ROLE) &&
         (request.of == ARTIST || request.of == ALBUM || request.of == SONG);
}

/*!
 * \brief Whether the music database knows a role of songs: one it doesn't know it would take as
 * none, listing every artist.
 */
bool KnowsRole(std::string_view role)
{
  if (role.empty() || role == ROLE::ALBUM_ARTIST)
    return true;
  CMusicDatabase database;
  return database.Open() && database.GetRoleByName(std::string{role}) > 0;
}

/*!
 * \brief The music database's options for its artists in a role: album artists are the artists of
 * albums, the other roles those of songs, by name; any role is every role.
 */
void AddRoleOptions(CDbUrl& url, std::string_view role)
{
  if (role == ROLE::ALBUM_ARTIST)
  {
    url.AddOption("albumartistsonly", true);
    return;
  }
  url.AddOption("albumartistsonly", false);
  url.AddOption("role", role.empty() ? std::string{"all"} : std::string{role});
}
} // namespace

std::optional<std::string> CDatabaseBackend::PathOf(const ListRequest& request)
{
  // The people of music are the music database's artists
  const bool musicPeople{ListsMusicPeople(request)};
  const std::optional<MEDIA::LIBRARY_QUERY::TYPE> type{MEDIA::LIBRARY_QUERY::TypeOf(
      musicPeople ? MEDIA::MediaType{MEDIA::TYPE::ARTIST} : request.of)};
  if (!type || (musicPeople && request.query && request.query->GetType() != *type))
    return std::nullopt;
  const MEDIA::LIBRARY_QUERY::Source source{MEDIA::LIBRARY_QUERY::SourcesOf(*type).front()};

  std::optional<std::string> listing;
  if (request.parent)
  {
    // The children of a local item are reached by its own path; an edition of movies' variants
    // is a version type
    const Kind& parent{request.parent->kind};
    if (parent.facet != Facet::VARIANT || parent.subtype != VARIANT_LABEL::EDITION ||
        request.of != MEDIA::TYPE::MOVIE || request.kind.type != request.of)
      return std::nullopt;
    listing = VersionTypePathOf(request.parent->reference.id);
  }
  else if (const std::optional<MEDIA::LIBRARY_QUERY::GROUP> group{
               musicPeople ? (request.kind.facet == Facet::ROLE ? MEDIA::LIBRARY_QUERY::GROUP::ROLE
                                                                : MEDIA::LIBRARY_QUERY::GROUP::NONE)
                           : GroupOf(request.kind, request.of)})
  {
    if (const std::optional<std::string_view> path{
            MEDIA::LIBRARY_QUERY::ListingPath(source, *group)})
      listing = std::string{*path};
  }
  if (!listing)
    return std::nullopt;

  const std::unique_ptr<CDbUrl> url{MEDIA::LIBRARY_QUERY::UrlOf(source.section)};
  if (!url || !url->FromString(*listing))
    return std::nullopt;
  if (musicPeople && request.kind.facet == Facet::PERSON)
    AddRoleOptions(*url, request.kind.subtype);
  if (request.query && !request.query->IsEmpty(false))
  {
    std::string json;
    if (!request.query->SaveAsJson(json, true))
      return std::nullopt;
    url->AddOption("xsp", json);
  }
  return url->ToString();
}

bool CDatabaseBackend::List(const ListRequest& request, CFileItemList& items)
{
  // A value as the parent, such as a genre by its text, is a rule of the database's query
  if (request.parent && !FieldOf(request.parent->kind).empty())
  {
    const std::optional<MEDIA::CLibraryQuery> narrowed{QueryWithValue(request)};
    if (!narrowed)
      return false;
    ListRequest asked{request};
    asked.query = &*narrowed;
    asked.parent.reset();
    return List(asked, items);
  }

  if (!Keeps(request.of != MEDIA::TYPE::NONE ? request.of : request.kind.type))
    return false;

  if (!request.ids.empty())
  {
    const std::optional<MEDIA::LIBRARY_QUERY::TYPE> type{MEDIA::LIBRARY_QUERY::TypeOf(request.of)};
    if (!type)
      return false;
    std::vector<int> ids;
    for (const std::string& id : request.ids)
    {
      int value{0};
      if (std::from_chars(id.data(), id.data() + id.size(), value).ec != std::errc{})
        return false;
      ids.push_back(value);
    }
    return MEDIA::LIBRARY_QUERY::ItemsById(MEDIA::LIBRARY_QUERY::SourcesOf(*type).front(), ids,
                                           items);
  }

  if (const std::optional<bool> listed{ListAddedLast(request, items)})
    return *listed;
  // A role without artists in the database is answered with none
  if (ListsMusicPeople(request) && request.kind.facet == Facet::PERSON &&
      !KnowsRole(request.kind.subtype))
    return true;

  const std::optional<std::string> path{PathOf(request)};
  if (!path)
    return false;
  const MEDIA::LIBRARY_QUERY::Source source{
      MEDIA::LIBRARY_QUERY::SourcesOf(
          *MEDIA::LIBRARY_QUERY::TypeOf(
              ListsMusicPeople(request) ? MEDIA::MediaType{MEDIA::TYPE::ARTIST} : request.of))
          .front()};
  if (!MEDIA::LIBRARY_QUERY::ListItems(source, *path, request.sorting, items))
    return false;
  if (const std::optional<int> total{TotalOf(items)})
    SetTotal(items, *total);
  // The video library counts its people's items
  if (request.details.contains(Detail::TOTAL))
  {
    for (const auto& item : items)
    {
      if (item->HasVideoInfoTag() && item->GetVideoInfoTag()->m_relevance >= 0)
        SetTotal(*item, item->GetVideoInfoTag()->m_relevance);
    }
  }
  return true;
}

std::optional<int> CDatabaseBackend::TotalOf(const CFileItemList& listed)
{
  if (!listed.HasProperty("total"))
    return std::nullopt;
  return listed.GetProperty("total").asInteger32();
}

std::shared_ptr<CFileItem> CDatabaseBackend::GetItem(const MEDIA::ItemReference& reference,
                                                     const std::set<Detail>& details)
{
  ListRequest request;
  request.kind = Kind{reference.type};
  request.of = reference.type;
  request.ids = {reference.id};
  request.details = details;
  CFileItemList items;
  if (!List(request, items) || items.IsEmpty())
    return nullptr;
  return items.Get(0);
}

std::optional<bool> CDatabaseBackend::HasContent(Content content)
{
  const bool video{content == Content::MOVIES || content == Content::MOVIE_SETS ||
                   content == Content::TV_SHOWS || content == Content::MUSIC_VIDEOS};
  if (video != (m_database == Database::VIDEO))
    return std::nullopt;

  switch (content)
  {
    case Content::MOVIES:
    case Content::MOVIE_SETS:
    case Content::TV_SHOWS:
    case Content::MUSIC_VIDEOS:
    {
      CVideoDatabase db;
      if (!db.Open())
        return std::nullopt;
      switch (content)
      {
        case Content::MOVIES:
          return db.HasContent(VideoDbContentType::MOVIES);
        case Content::MOVIE_SETS:
          return db.HasSets();
        case Content::TV_SHOWS:
          return db.HasContent(VideoDbContentType::TVSHOWS);
        default:
          return db.HasContent(VideoDbContentType::MUSICVIDEOS);
      }
    }
    default:
      break;
  }

  CMusicDatabase db;
  if (!db.Open())
    return std::nullopt;
  switch (content)
  {
    case Content::SONGS:
      return db.GetSongsCount() > 0;
    case Content::SINGLES:
      return db.GetSinglesCount() > 0;
    case Content::COMPILATIONS:
      return db.GetCompilationAlbumsCount() > 0;
    case Content::BOXSETS:
      return db.GetBoxsetsCount() > 0;
    default:
      return std::nullopt;
  }
}

std::optional<std::string> CDatabaseBackend::ChildrenPathOf(const CFileItem& item)
{
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  const std::optional<int> id{reference ? reference->LocalId() : std::nullopt};
  if (!id)
    return std::nullopt;

  switch (reference->type)
  {
    using enum MEDIA::TYPE;
    case TV_SHOW:
      return StringUtils::Format("videodb://tvshows/titles/{}/", *id);
    case SEASON:
    {
      const CVideoInfoTag& tag{*item.GetVideoInfoTag()};
      if (tag.m_iIdShow <= 0)
        return std::nullopt;
      return StringUtils::Format("videodb://tvshows/titles/{}/{}/", tag.m_iIdShow, tag.m_iSeason);
    }
    case VIDEO_COLLECTION:
      return StringUtils::Format("videodb://movies/sets/{}/", *id);
    case ARTIST:
      return StringUtils::Format("musicdb://artists/{}/", *id);
    case ALBUM:
      return StringUtils::Format("musicdb://albums/{}/", *id);
    default:
      return std::nullopt;
  }
}

} // namespace KODI::LIBRARIES

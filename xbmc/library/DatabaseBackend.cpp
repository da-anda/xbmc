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
#include "MediaSource.h"
#include "ServiceBroker.h"
#include "Util.h"
#include "filesystem/Directory.h"
#include "interfaces/AnnouncementEvents.h"
#include "interfaces/AnnouncementManager.h"
#include "library/LibraryChanges.h"
#include "library/LibraryCredits.h"
#include "library/LibraryRelated.h"
#include "library/LibraryTotals.h"
#include "library/LibraryVariants.h"
#include "library/MediaPath.h"
#include "media/ItemCapabilities.h"
#include "media/LibraryItemReference.h"
#include "media/LibraryItemSource.h"
#include "media/LibraryQuery.h"
#include "media/LibraryQueryDatabase.h"
#include "music/Album.h"
#include "music/Artist.h"
#include "music/MusicDatabase.h"
#include "music/MusicDbPaths.h"
#include "music/MusicFileItemClassify.h"
#include "music/MusicItemArtworkHandler.h"
#include "music/MusicLibraryQueue.h"
#include "music/MusicThumbLoader.h"
#include "music/MusicUtils.h"
#include "music/Song.h"
#include "music/tags/MusicInfoTag.h"
#include "network/NetworkFileItemClassify.h"
#include "resources/LocalizeStrings.h"
#include "resources/ResourcesComponent.h"
#include "utils/ArtTypes.h"
#include "utils/DatabaseUtils.h"
#include "utils/DefaultArt.h"
#include "utils/FileExtensionProvider.h"
#include "utils/StringUtils.h"
#include "utils/Variant.h"
#include "video/VideoDatabase.h"
#include "video/VideoDbPaths.h"
#include "video/VideoFileItemClassify.h"
#include "video/VideoInfoTag.h"
#include "video/VideoItemArtworkHandler.h"
#include "video/VideoLibrary.h"
#include "video/VideoLibraryQuery.h"
#include "video/VideoLibraryQueue.h"
#include "video/VideoManagerTypes.h"
#include "video/VideoThumbLoader.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <initializer_list>
#include <iterator>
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
      {"playcount", PROGRESS},     {"lastplayed", PROGRESS}, {"resume", RESUME},
      {"userrating", USER_RATING}, {"art", CHOOSE_ART},      {"title", EDIT_DETAILS},
      {"sorttitle", EDIT_DETAILS},
  };
  std::set<MEDIA::Capability> aspects;
  if (update.playCount)
    aspects.insert(PROGRESS);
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
    // Files and plugin items of no library are announced without an id; an item a refresh added
    // again is reported with the refresh's outcome
    if (update->id <= 0 || update->refresh)
      return;
    // An item given with it may be a version or an extra, which its own reference names
    std::optional<MEDIA::ItemReference> reference{update->item ? ReferenceOf(*update->item)
                                                               : std::nullopt};
    if (!reference || reference->backend != m_id)
      reference = MEDIA::ItemReference{m_id, update->type, std::to_string(update->id)};
    // A type it has no name for may be anything
    if (update->type == MEDIA::TYPE::NONE)
      changes->ContentChanged(m_id, "");
    else if (update->added)
      changes->ItemsAdded(m_id, {*reference});
    else
      changes->ItemsChanged(m_id, {*reference}, AspectsOf(*update));
  }
  else if (const auto* remove = std::get_if<LIBRARY::Remove>(&event))
  {
    if (!remove->refresh)
      changes->ItemsRemoved(m_id, {{m_id, remove->type, std::to_string(remove->id)}});
  }
  else if (const auto* replace = std::get_if<LIBRARY::Replace>(&event))
  {
    // A refresh removes the item and adds it again under a new id
    const MEDIA::ItemReference old{m_id, replace->type, std::to_string(replace->id)};
    if (replace->newId)
      changes->ItemsReplaced(m_id, {{old, {m_id, replace->type, std::to_string(*replace->newId)}}});
    else
      changes->ItemsRemoved(m_id, {old});
  }
}

namespace
{
//! Prefix of a movie version's id, as in "variant:12", so it isn't mistaken for movie 12
constexpr std::string_view VARIANT_MARKER{"variant:"};

//! The reference id of a movie version or an extra by its file id: "variant:12" or "12"
std::string AssetIdOf(MEDIA::TYPE type, int key)
{
  return (type == MEDIA::TYPE::MOVIE ? std::string{VARIANT_MARKER} : "") + std::to_string(key);
}

/*!
 * The reference of a movie version or an extra, made from its file id. Nullopt for anything else,
 * including the default version, which is referenced as the movie itself.
 */
std::optional<MEDIA::ItemReference> AssetReference(const CVideoInfoTag& tag)
{
  if (tag.GetMediaType() != MEDIA::TYPE::MOVIE || tag.m_iDbId <= 0 || tag.m_iFileId <= 0)
    return std::nullopt;
  const VideoAssetType asset{tag.GetAssetInfo().GetType()};
  MEDIA::TYPE type{MEDIA::TYPE::NONE};
  if (asset == VideoAssetType::EXTRA)
    type = MEDIA::TYPE::EXTRA;
  else if (asset == VideoAssetType::VERSION && !tag.IsDefaultVideoVersion())
    type = MEDIA::TYPE::MOVIE;
  else
    return std::nullopt;
  return MEDIA::ItemReference{std::string{MEDIA::LOCAL_VIDEO_LIBRARY}, type,
                              AssetIdOf(type, tag.m_iFileId)};
}

std::optional<int> NumberOf(std::string_view text)
{
  int number{0};
  if (std::from_chars(text.data(), text.data() + text.size(), number).ec != std::errc{})
    return std::nullopt;
  return number;
}
} // namespace

std::optional<MEDIA::ItemReference> CDatabaseBackend::ReferenceOf(const CFileItem& item)
{
  const auto local{[](MEDIA::TYPE type, int id) -> std::optional<MEDIA::ItemReference>
                   {
                     if (id <= 0)
                       return std::nullopt;
                     return MEDIA::ItemReference{std::string{LibraryOf(type)}, type,
                                                 std::to_string(id)};
                   }};
  if (item.HasVideoInfoTag())
  {
    const CVideoInfoTag& tag{*item.GetVideoInfoTag()};
    // A refreshed library item's path is its file, which may be a plugin path
    if (item.IsPlugin() && item.GetPath() != tag.m_strFileNameAndPath)
      return std::nullopt;
    if (std::optional<MEDIA::ItemReference> version{AssetReference(tag)})
      return version;
    return local(tag.GetMediaType(), tag.m_iDbId);
  }
  if (item.HasMusicInfoTag())
  {
    if (item.IsPlugin())
      return std::nullopt;
    const MUSIC_INFO::CMusicInfoTag& tag{*item.GetMusicInfoTag()};
    return local(tag.GetMediaType(), tag.GetDatabaseId());
  }
  return std::nullopt;
}

void CDatabaseBackend::NameItem(CFileItem& item)
{
  const std::optional<MEDIA::ItemReference> reference{ReferenceOf(item)};
  if (!reference)
    return;
  MEDIA::SetReference(item, *reference);

  std::vector<MEDIA::ItemReference> holders;
  const auto hold{[&holders](MEDIA::TYPE type, int id)
                  {
                    if (id > 0)
                      holders.push_back({std::string{LibraryOf(type)}, type, std::to_string(id)});
                  }};
  using enum MEDIA::TYPE;
  if (item.HasVideoInfoTag())
  {
    const CVideoInfoTag& tag{*item.GetVideoInfoTag()};
    if (reference->type == EPISODE)
    {
      hold(SEASON, tag.m_iIdSeason);
      hold(TV_SHOW, tag.m_iIdShow);
    }
    else if (reference->type == SEASON)
      hold(TV_SHOW, tag.m_iIdShow);
    else if (reference->type == MOVIE && !AssetKeyOf(*reference))
    {
      hold(VIDEO_COLLECTION, tag.m_set.GetID());
      SetHasVariants(item, tag.HasVideoVersions());
      // An extra's tag carries its movie's extras flag
      SetHasExtras(item,
                   tag.HasVideoExtras() && tag.GetAssetInfo().GetType() != VideoAssetType::EXTRA);
    }
  }
  else if (reference->type == SONG)
    hold(ALBUM, item.GetMusicInfoTag()->GetAlbumId());
  MEDIA::SetHolders(item, holders);

  // What plays plays from its file, one per item; a song's is its own
  MEDIA::ItemSource source;
  if (item.HasVideoInfoTag() && item.GetVideoInfoTag()->m_iFileId > 0)
    source.id = std::to_string(item.GetVideoInfoTag()->m_iFileId);
  else if (reference->type == SONG)
    source.id = reference->id;
  if (!source.id.empty())
    MEDIA::SetSource(item, source);
}

void CDatabaseBackend::NameSongOfFile(CFileItem& item)
{
  if (MEDIA::ReferenceOf(item) || !MUSIC::IsAudio(item) || item.IsPlugin() ||
      NETWORK::IsInternetStream(item))
    return;
  CMusicDatabase db;
  CSong song;
  if (!db.Open() || !db.GetSongByFileName(item.GetPath(), song, item.GetStartOffset()))
    return;
  item.GetMusicInfoTag()->SetSong(song);
  NameItem(item);
}

std::optional<int> CDatabaseBackend::IdOf(const MEDIA::ItemReference& reference)
{
  if (!reference.IsLocal() || AssetKeyOf(reference))
    return std::nullopt;
  return NumberOf(reference.id);
}

std::optional<int> CDatabaseBackend::AssetKeyOf(const MEDIA::ItemReference& reference)
{
  if (reference.backend != MEDIA::LOCAL_VIDEO_LIBRARY)
    return std::nullopt;
  if (reference.type == MEDIA::TYPE::EXTRA)
    return NumberOf(reference.id);
  if (reference.type != MEDIA::TYPE::MOVIE || !reference.id.starts_with(VARIANT_MARKER))
    return std::nullopt;
  return NumberOf(std::string_view{reference.id}.substr(VARIANT_MARKER.size()));
}

std::string_view CDatabaseBackend::LibraryOf(MEDIA::TYPE type)
{
  using enum MEDIA::TYPE;
  return type == ARTIST || type == ALBUM || type == SONG ? MEDIA::LOCAL_MUSIC_LIBRARY
                                                         : MEDIA::LOCAL_VIDEO_LIBRARY;
}

const std::string& CDatabaseBackend::GetId() const
{
  return m_id;
}

namespace
{
bool IsOneOf(MEDIA::TYPE type, std::initializer_list<MEDIA::TYPE> types)
{
  return std::ranges::find(types, type) != types.end();
}

//! What the video database supports for one of its items
bool CanVideo(const CFileItem& item, MEDIA::Capability capability)
{
  using enum MEDIA::TYPE;
  const CVideoInfoTag& tag{*item.GetVideoInfoTag()};
  const MEDIA::TYPE type{tag.GetMediaType()};
  // Versions and extras are recognised by their videodb path or, when listed through the
  // library, by their reference
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  const bool isAsset{VIDEO::IsVideoAssetFile(item) ||
                     (reference && CDatabaseBackend::AssetKeyOf(*reference))};

  switch (capability)
  {
    using enum MEDIA::Capability;
    case USER_RATING:
      return IsOneOf(type, {MOVIE, TV_SHOW, SEASON, EPISODE, MUSIC_VIDEO});
    case EDIT_DETAILS:
      return (type == MOVIE && !isAsset) ||
             IsOneOf(type, {VIDEO_COLLECTION, TV_SHOW, EPISODE, MUSIC_VIDEO}) ||
             (type == SEASON && tag.m_iSeason > 0);
    case CHOOSE_ART:
      return IsOneOf(type, {VIDEO_COLLECTION, MOVIE, TV_SHOW, SEASON, EPISODE, MUSIC_VIDEO, ACTOR});
    case REFRESH:
      return type == VIDEO_COLLECTION || MEDIA::CanByPath(item, capability);
    case DELETE:
      // A version other than the default one, or an extra, is removed from its movie
      if (isAsset)
        return !tag.IsDefaultVideoVersion() &&
               (tag.GetAssetInfo().GetType() == VideoAssetType::VERSION ||
                tag.GetAssetInfo().GetType() == VideoAssetType::EXTRA);
      return IsOneOf(type, {MOVIE, TV_SHOW, EPISODE, MUSIC_VIDEO, VIDEO_COLLECTION, TAG});
    case SETS:
      return (type == MOVIE && !isAsset) || (type == VIDEO_COLLECTION && item.IsFolder());
    case TAGS:
      return type == TAG && item.IsFolder();
    case VERSIONS_LIST:
    case VERSIONS_MANAGE:
    case EXTRAS_MANAGE:
      return type == MOVIE;
    case EXTRAS_LIST:
      // An extra's tag carries its movie's extras flag
      return type == MOVIE && tag.HasVideoExtras() &&
             tag.GetAssetInfo().GetType() != VideoAssetType::EXTRA;
    case LINK_TVSHOW:
      return type == MOVIE && !isAsset;
    case SCAN_NEW_CONTENT:
      return type == TV_SHOW;
    default:
      return false;
  }
}

//! What the music database supports for one of its items
bool CanMusic(const CFileItem& item, MEDIA::Capability capability)
{
  using enum MEDIA::TYPE;
  const MEDIA::TYPE type{item.GetMusicInfoTag()->GetMediaType()};
  switch (capability)
  {
    using enum MEDIA::Capability;
    case USER_RATING:
      return !item.IsPlugin() && IsOneOf(type, {SONG, ALBUM});
    case CHOOSE_ART:
      return IsOneOf(type, {ARTIST, ALBUM, SONG});
    case REFRESH:
      return IsOneOf(type, {ARTIST, ALBUM});
    case RELATED_LIST:
      return type == ARTIST;
    default:
      return false;
  }
}
} // namespace

bool CDatabaseBackend::Can(const CFileItem& item, MEDIA::Capability capability) const
{
  using enum MEDIA::Capability;
  // A scan writes the items it finds; only play state and ratings change meanwhile
  const bool scanning{m_database == Database::VIDEO
                          ? CVideoLibraryQueue::GetInstance().IsScanningLibrary()
                          : CMusicLibraryQueue::GetInstance().IsScanningLibrary()};
  if (scanning && capability != PROGRESS && capability != RESUME && capability != USER_RATING &&
      capability != VERSIONS_LIST && capability != EXTRAS_LIST && capability != RELATED_LIST)
    return false;
  // The databases keep play state by file, as for files of no library
  if (capability == PROGRESS || capability == RESUME)
    return MEDIA::CanByPath(item, capability);
  if (item.HasVideoInfoTag())
    return CanVideo(item, capability);
  if (item.HasMusicInfoTag())
    return CanMusic(item, capability);
  return false;
}

bool CDatabaseBackend::Stores(MEDIA::Capability capability) const
{
  using enum MEDIA::Capability;
  return capability == PROGRESS || capability == RESUME || capability == USER_RATING ||
         capability == EDIT_DETAILS || capability == CHOOSE_ART;
}

bool CDatabaseBackend::HandlesAsWhole(MEDIA::Capability capability,
                                      const MEDIA::MediaType& holder) const
{
  using enum MEDIA::TYPE;
  return m_database == Database::VIDEO && capability == MEDIA::Capability::PROGRESS &&
         IsOneOf(holder, {TV_SHOW, SEASON, VIDEO_COLLECTION});
}

bool CDatabaseBackend::UpdateItem(const MEDIA::ItemReference& reference, const ItemChanges& changes)
{
  // A version or an extra takes the rest from its movie
  const MEDIA::MediaType type{AssetKeyOf(reference) ? MEDIA::MediaType{MEDIA::TYPE::MOVIE}
                                                    : reference.type};
  const std::optional<int> id{ItemIdOf(reference)};
  if (!id || !Keeps(reference.type))
    return false;
  // Only videos have titles to edit, and a scan may write them meanwhile
  if ((changes.title || changes.sortTitle) &&
      (m_database != Database::VIDEO || CVideoLibraryQueue::GetInstance().IsScanningLibrary()))
    return false;
  // No art changes during a scan, since the scan writes art itself
  if (!changes.art.empty() &&
      (m_database == Database::VIDEO ? CVideoLibraryQueue::GetInstance().IsScanningLibrary()
                                     : CMusicLibraryQueue::GetInstance().IsScanningLibrary()))
    return false;

  if (changes.HasPlayState() && !StorePlayState(reference, changes))
    return false;
  if (changes.userRating && !StoreUserRating(type, *id, *changes.userRating))
    return false;
  if (!changes.art.empty() && !StoreArt(reference, changes.art))
    return false;
  if (changes.title)
  {
    CVideoInfoTag tag;
    tag.SetMediaType(type);
    tag.m_iDbId = *id;
    if (!VIDEO::LIBRARY::SetItemTitle(tag, *changes.title))
      return false;
  }
  if (changes.sortTitle)
  {
    const VideoDbContentType content{DatabaseUtils::VideoContentTypeFromMediaType(type)};
    if (content == VideoDbContentType::UNKNOWN ||
        !VIDEO::LIBRARY::UpdateVideoSortTitle(*id, *changes.sortTitle, content))
      return false;
  }
  return true;
}

bool CDatabaseBackend::StoreArt(const MEDIA::ItemReference& reference,
                                const std::map<std::string, ItemChanges::Art, std::less<>>& art)
{
  const std::shared_ptr<CFileItem> item{GetItem(reference, {})};
  if (!item)
    return false;
  // An image file the user browsed to is stored by its path, like any other image
  for (const auto& [artType, chosen] : art)
  {
    if (m_database == Database::VIDEO)
      VIDEO::IVideoItemArtworkHandlerFactory::Create(item, item->GetVideoInfoTag()->m_type, artType)
          ->PersistArt(chosen.image);
    else if (!MUSIC::CMusicItemArtworkHandler(*item, artType).PersistArt(chosen.image))
      return false;
  }
  return true;
}

std::vector<std::string> CDatabaseBackend::GetArtTypes(const MEDIA::ItemReference& reference)
{
  const std::shared_ptr<CFileItem> item{GetItem(reference, {})};
  if (!item)
    return {};
  return m_database == Database::VIDEO
             ? VIDEO::GetArtTypesOf(*item->GetVideoInfoTag())
             : MUSIC::CMusicItemArtworkHandler::GetArtTypes(*item->GetMusicInfoTag());
}

ArtOptions CDatabaseBackend::GetArtOptions(const MEDIA::ItemReference& reference,
                                           const std::string& artType) const
{
  return {.upload = true, .addArtType = true, .mirror = artType == ART::TYPE::FANART};
}

bool CDatabaseBackend::GetArtChoices(const MEDIA::ItemReference& reference,
                                     const std::string& artType,
                                     const std::string& folder,
                                     CFileItemList& choices)
{
  if (!folder.empty())
  {
    // Browsing one of the item's folders: list its pictures and subfolders
    CFileItemList found;
    if (!XFILE::CDirectory::GetDirectory(
            folder, found, CServiceBroker::GetFileExtensionProvider().GetPictureExtensions(),
            XFILE::DIR_FLAG_NO_FILE_DIRS | XFILE::DIR_FLAG_NO_FILE_INFO))
      return false;
    for (const auto& entry : found)
    {
      if (!entry->IsFolder())
        entry->SetArt(ART::TYPE::THUMB, entry->GetPath());
    }
    choices.Append(found);
    return true;
  }

  const std::shared_ptr<CFileItem> item{GetItem(reference, {Detail::ART})};
  if (!item)
    return false;
  std::vector<CMediaSource> folders;
  if (m_database == Database::VIDEO)
  {
    const std::unique_ptr<VIDEO::IVideoItemArtworkHandler> handler{
        VIDEO::IVideoItemArtworkHandlerFactory::Create(item, item->GetVideoInfoTag()->m_type,
                                                       artType)};
    handler->GetChoices(choices);
    handler->AddItemPathToFileBrowserSources(folders);
  }
  else
  {
    const MUSIC::CMusicItemArtworkHandler handler{*item, artType};
    handler.GetChoices(choices);
    handler.AddItemFoldersToFileBrowserSources(folders);
  }
  for (const CMediaSource& source : folders)
  {
    const auto choice{std::make_shared<CFileItem>(source.strPath, true)};
    choice->SetLabel(source.strName);
    choice->SetArt(ART::TYPE::ICON, ART::DEFAULT::FOLDER);
    choices.Add(choice);
  }
  return true;
}

bool CDatabaseBackend::RefreshItem(const MEDIA::ItemReference& reference)
{
  if (!Keeps(reference.type))
    return false;
  if (m_database == Database::MUSIC)
  {
    // An artist or album keeps its id. The music database announces only what the refresh changed,
    // so the item is reported either way, which ends the write.
    const std::optional<int> id{IdOf(reference)};
    if (!id || !MUSIC_UTILS::RefreshInfo(reference.type, *id))
      return false;
    if (const std::shared_ptr<CLibraryChanges> changes{m_changes.lock()})
      changes->ItemsChanged(m_id, {reference});
    return true;
  }

  CVideoLibraryQueue& queue{CVideoLibraryQueue::GetInstance()};
  if (queue.IsRunning())
    return false;
  const std::shared_ptr<CFileItem> item{GetItem(reference, {Detail::EXTERNAL_IDS})};
  if (!item)
    return false;
  // A refresh that fails tells the user itself, and its outcome ends the write either way
  bool removed{false};
  queue.RefreshItemModal(item, true, true, removed, true);
  return true;
}

bool CDatabaseBackend::RemoveItem(const MEDIA::ItemReference& reference)
{
  if (m_database != Database::VIDEO || !Keeps(reference.type) ||
      CVideoLibraryQueue::GetInstance().IsScanningLibrary())
    return false;
  if (const std::optional<int> version{AssetKeyOf(reference)})
    return VIDEO::LIBRARY::RemoveVideoAsset(*version);
  const std::optional<int> id{IdOf(reference)};
  const VideoDbContentType content{DatabaseUtils::VideoContentTypeFromMediaType(reference.type)};
  return id && content != VideoDbContentType::UNKNOWN && VIDEO::LIBRARY::DeleteItem(content, *id);
}

std::optional<int> CDatabaseBackend::ItemIdOf(const MEDIA::ItemReference& reference) const
{
  const std::optional<int> version{AssetKeyOf(reference)};
  if (!version)
    return IdOf(reference);
  CVideoDatabase db;
  if (!db.Open())
    return std::nullopt;
  const int movie{db.GetSingleValueInt(
      db.PrepareSQL("SELECT idMedia FROM videoversion WHERE idFile = %i AND media_type = '%s'",
                    *version, MEDIA::NameOf(MEDIA::TYPE::MOVIE).c_str()))};
  return movie > 0 ? std::optional<int>{movie} : std::nullopt;
}

bool CDatabaseBackend::StorePlayState(const MEDIA::ItemReference& reference,
                                      const ItemChanges& changes)
{
  // A holder's play state is that of the items it holds
  if (MEDIA::IsContainer(reference.type))
    return HandlesAsWhole(MEDIA::Capability::PROGRESS, reference.type) &&
           StoreHoldersPlayState(reference, changes);
  // The database keeps it by the file the item plays, which its listing names
  const std::shared_ptr<CFileItem> item{GetItem(reference, {})};
  if (!item)
    return false;

  if (m_database == Database::MUSIC)
  {
    const std::optional<int> id{IdOf(reference)};
    CMusicDatabase db;
    return !changes.resume && id && db.Open() &&
           db.SetSongPlayCount(*id,
                               changes.playCount.value_or(item->GetMusicInfoTag()->GetPlayCount()),
                               changes.lastPlayed.value_or(CDateTime{}));
  }

  CVideoDatabase db;
  if (!db.Open())
    return false;
  if (changes.playCount)
  {
    if (!db.SetPlayCount(*item, *changes.playCount, changes.lastPlayed.value_or(CDateTime{}))
             .IsValid())
      return false;
  }
  else if (changes.lastPlayed && !db.UpdateLastPlayed(*item).IsValid())
    return false;
  if (changes.resume)
  {
    const std::string file{item->GetVideoInfoTag()->GetPath()};
    if (changes.resume->position <= 0.0)
      return db.ClearBookMarksOfFile(file, CBookmark::RESUME,
                                     item->GetVideoInfoTag()->GetResumePoint().IsPartWay());
    CBookmark resumePoint;
    resumePoint.timeInSeconds = changes.resume->position;
    resumePoint.totalTimeInSeconds = changes.resume->total;
    return db.AddBookMarkToFile(file, resumePoint, CBookmark::RESUME);
  }
  return true;
}

bool CDatabaseBackend::StoreHoldersPlayState(const MEDIA::ItemReference& holder,
                                             const ItemChanges& changes)
{
  // Marked finished or unfinished only, and every resume point cleared with it
  if (!changes.playCount || !changes.resume || changes.resume->position > 0.0)
    return false;
  MEDIA::TYPE type{holder.type};
  while (MEDIA::IsContainer(type))
    type = CMediaPath::ChildTypeOf(type);
  ListRequest request;
  request.kind = Kind{type};
  request.of = type;
  request.parent = Node{holder, Kind{holder.type}};
  request.recursive = true;
  CFileItemList held;
  CVideoDatabase db;
  if (!ListOwn(request, held) || !db.Open())
    return false;

  const bool finished{*changes.playCount > 0};
  const CDateTime lastPlayed{changes.lastPlayed.value_or(CDateTime::GetCurrentDateTime())};
  std::vector<MEDIA::ItemReference> changed{holder};
  db.BeginTransaction();
  for (const auto& item : held)
  {
    const CVideoInfoTag& tag{*item->GetVideoInfoTag()};
    db.ClearBookMarksOfFile(tag.GetPath(), CBookmark::RESUME, tag.GetResumePoint().IsPartWay());
    if (finished != (tag.GetPlayCount() > 0))
      db.SetPlayCount(*item, finished ? 1 : 0, finished ? lastPlayed : CDateTime{});
    if (const std::optional<MEDIA::ItemReference> reference{ReferenceOf(*item)})
      changed.push_back(*reference);
  }
  if (!db.CommitTransaction())
    return false;
  // The database announces each change before the commit, and never the holder's
  if (const std::shared_ptr<CLibraryChanges> reports{m_changes.lock()})
    reports->ItemsChanged(m_id, changed, {MEDIA::Capability::PROGRESS, MEDIA::Capability::RESUME});
  return true;
}

bool CDatabaseBackend::StoreUserRating(MEDIA::TYPE type, int id, int rating) const
{
  if (m_database == Database::VIDEO)
    return VIDEO::LIBRARY::SetVideoUserRating(id, rating, type);
  CMusicDatabase db;
  if (!db.Open())
    return false;
  if (type == MEDIA::TYPE::SONG)
    return db.SetSongUserrating(id, rating);
  if (type == MEDIA::TYPE::ALBUM)
    return db.SetAlbumUserrating(id, rating);
  return false;
}

namespace
{
//! Lists video items by id for types without a library query type, such as movie sets
bool ListVideosById(MEDIA::TYPE type, const std::vector<int>& ids, CFileItemList& items)
{
  std::vector<std::string> listed;
  std::ranges::transform(ids, std::back_inserter(listed),
                         [](int id) { return std::to_string(id); });
  CVideoDatabase db;
  return db.Open() &&
         VIDEO::LIBRARY_QUERY::ItemsById(db, type, StringUtils::Join(listed, ","), items);
}

//! Makes a listed movie version a variant of its movie, with its version type as edition
void NameAsVariant(CFileItem& version)
{
  const CVideoInfoTag& tag{*version.GetVideoInfoTag()};
  MEDIA::SetReference(version, {std::string{MEDIA::LOCAL_VIDEO_LIBRARY}, MEDIA::TYPE::MOVIE,
                                AssetIdOf(MEDIA::TYPE::MOVIE, tag.m_iFileId)});
  SetHasVariants(version, false);
  SetVariantOf(version, std::to_string(tag.m_iDbId));
  // The database keeps the edition of a version as the name of its version type
  SetLabels(version, {{std::string{VARIANT_LABEL::EDITION}, tag.GetAssetInfo().GetTitle()}});
}
} // namespace

bool CDatabaseBackend::ListAssets(MEDIA::TYPE type,
                                  const std::vector<int>& keys,
                                  CFileItemList& items) const
{
  const VideoAssetType asset{type == MEDIA::TYPE::EXTRA ? VideoAssetType::EXTRA
                                                        : VideoAssetType::VERSION};
  std::vector<std::string> listed;
  std::ranges::transform(keys, std::back_inserter(listed),
                         [](int key) { return std::to_string(key); });
  CVideoDatabase db;
  CFileItemList versions;
  if (!db.Open() ||
      !db.GetMoviesByWhere(
          StringUtils::Format("{}?assetType={}", VIDEO::DB_PATH::MOVIE_TITLES,
                              static_cast<int>(asset)),
          CDatabase::Filter("videoVersionIdFile IN (" + StringUtils::Join(listed, ",") + ")"),
          versions))
    return false;
  // Asked for by file id, each entry gets its own reference, the default version too
  for (const auto& version : versions)
  {
    NameItem(*version);
    if (type == MEDIA::TYPE::MOVIE)
      NameAsVariant(*version);
    else
      MEDIA::SetReference(*version,
                          {m_id, type, AssetIdOf(type, version->GetVideoInfoTag()->m_iFileId)});
  }
  items.Append(versions);
  return true;
}

bool CDatabaseBackend::ListVariantsOf(const std::vector<int>& movies, CFileItemList& items) const
{
  std::vector<std::string> listed;
  std::ranges::transform(movies, std::back_inserter(listed),
                         [](int id) { return std::to_string(id); });
  CVideoDatabase db;
  CFileItemList versions;
  if (!db.Open() ||
      !db.GetMoviesByWhere(StringUtils::Format("{}?assetType={}", VIDEO::DB_PATH::MOVIE_TITLES,
                                               static_cast<int>(VideoAssetType::VERSION)),
                           CDatabase::Filter("idMovie IN (" + StringUtils::Join(listed, ",") +
                                             ") AND hasVideoVersions"),
                           versions))
    return false;
  // Each version of a movie with several versions is a variant of it, the default one included
  for (const auto& version : versions)
  {
    NameItem(*version);
    NameAsVariant(*version);
  }
  items.Append(versions);
  return true;
}

bool CDatabaseBackend::Keeps(MEDIA::TYPE type) const
{
  return LibraryOf(type) == m_id;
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

/*!
 * \brief The database's path of a type of items below one of its items: an artist's albums or
 * songs, an album's songs, a set's movies, a TV show's seasons or episodes, a season's episodes.
 * Only the immediate children unless the request is recursive.
 */
std::optional<std::string> ListingBelow(const MEDIA::ItemReference& parent,
                                        MEDIA::TYPE type,
                                        bool recursive)
{
  const std::optional<int> id{CDatabaseBackend::IdOf(parent)};
  if (!id || (!recursive && CMediaPath::ChildTypeOf(parent.type) != type))
    return std::nullopt;
  using enum MEDIA::TYPE;
  switch (parent.type)
  {
    case ARTIST:
      if (type == ALBUM)
        return StringUtils::Format("musicdb://albums/?artistid={}", *id);
      if (type == SONG)
        return StringUtils::Format("musicdb://songs/?artistid={}", *id);
      break;
    case ALBUM:
      if (type == SONG)
        return StringUtils::Format("musicdb://songs/?albumid={}", *id);
      break;
    case VIDEO_COLLECTION:
      if (type == MOVIE)
        return StringUtils::Format("videodb://movies/titles/?setid={}", *id);
      break;
    case TV_SHOW:
      if (type == SEASON)
        return StringUtils::Format("videodb://tvshows/titles/{}/", *id);
      if (type == EPISODE)
        return StringUtils::Format("videodb://tvshows/titles/{}/-1/", *id);
      break;
    case SEASON:
    {
      // The database lists a season's episodes by its show and its number
      CVideoDatabase db;
      CVideoInfoTag season;
      if (type == EPISODE && db.Open() && db.GetSeasonInfo(*id, season, nullptr, false))
        return StringUtils::Format("videodb://tvshows/titles/{}/{}/", season.m_iIdShow,
                                   season.m_iSeason);
      break;
    }
    default:
      break;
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
 * \brief The query type of what a request lists: the people of music are the music database's
 * artists, and a type without one of its own, such as seasons, is listed with its parent's.
 */
std::optional<MEDIA::LIBRARY_QUERY::TYPE> QueryTypeOf(const ListRequest& request)
{
  if (ListsMusicPeople(request))
    return MEDIA::LIBRARY_QUERY::TypeOf(MEDIA::TYPE::ARTIST);
  if (const std::optional<MEDIA::LIBRARY_QUERY::TYPE> type{
          MEDIA::LIBRARY_QUERY::TypeOf(request.of)})
    return type;
  if (request.parent && request.parent->kind.facet == Facet::NONE)
    return MEDIA::LIBRARY_QUERY::TypeOf(request.parent->reference.type);
  return std::nullopt;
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
  const bool musicPeople{ListsMusicPeople(request)};
  const std::optional<MEDIA::LIBRARY_QUERY::TYPE> type{QueryTypeOf(request)};
  if (!type || (musicPeople && request.query && request.query->GetType() != *type))
    return std::nullopt;
  const MEDIA::LIBRARY_QUERY::Source source{MEDIA::LIBRARY_QUERY::SourcesOf(*type).front()};

  std::optional<std::string> listing;
  if (request.parent)
  {
    // An edition of movies' variants is a version type; any other parent is one of its items
    const Kind& parent{request.parent->kind};
    if (request.kind.type != request.of || request.kind.facet != Facet::NONE)
      return std::nullopt;
    if (parent.facet == Facet::VARIANT)
    {
      if (parent.subtype != VARIANT_LABEL::EDITION || request.of != MEDIA::TYPE::MOVIE)
        return std::nullopt;
      listing = VersionTypePathOf(request.parent->reference.id);
    }
    else
      listing = ListingBelow(request.parent->reference, request.of, request.recursive);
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
  if (!ListOwn(request, items))
    return false;
  for (const auto& item : items)
  {
    if (!item->HasProperty(MEDIA::PROPERTY_BACKEND))
      NameItem(*item);
  }
  // Below one of its items it gives only items, not the database's entries such as "All seasons"
  if (request.parent && request.parent->kind.facet == Facet::NONE && !request.relation)
  {
    for (int i = items.Size() - 1; i >= 0; --i)
    {
      if (!items[i]->HasProperty(MEDIA::PROPERTY_BACKEND))
        items.Remove(i);
    }
  }
  return true;
}

bool CDatabaseBackend::ListOwn(const ListRequest& request, CFileItemList& items)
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

  // Related items can be of any type
  if (request.relation)
    return request.relation->owned ? ListExtras(request, items) : ListDiscography(request, items);

  if (!Keeps(request.of != MEDIA::TYPE::NONE ? request.of : request.kind.type))
    return false;

  if (ListsCredits(request))
    return request.kind.facet == Facet::PERSON ? ListPeopleOf(request, items)
                                               : ListItemsOf(request, items);

  if (!request.ids.empty())
  {
    if (request.detailsOnly && m_database == Database::VIDEO)
      return ListVideoDetailsOnly(request, items);
    std::vector<int> ids;
    std::vector<int> versions;
    // Asking for the variants of a version gives the variants of its movie
    const bool variants{request.of == MEDIA::TYPE::MOVIE &&
                        request.details.contains(Detail::VARIANTS)};
    for (const std::string& id : request.ids)
    {
      const MEDIA::ItemReference reference{m_id, request.of, id};
      if (const std::optional<int> version{AssetKeyOf(reference)}; version && variants)
      {
        if (const std::optional<int> movie{ItemIdOf(reference)})
          ids.push_back(*movie);
        else
          return false;
      }
      else if (version)
        versions.push_back(*version);
      else if (const std::optional<int> value{IdOf(reference)})
        ids.push_back(*value);
      else
        return false;
    }
    if (!versions.empty() && !ListAssets(request.of, versions, items))
      return false;
    if (!ids.empty())
    {
      const std::optional<MEDIA::LIBRARY_QUERY::TYPE> type{
          MEDIA::LIBRARY_QUERY::TypeOf(request.of)};
      if (type ? !MEDIA::LIBRARY_QUERY::ItemsById(MEDIA::LIBRARY_QUERY::SourcesOf(*type).front(),
                                                  ids, items)
               : m_database != Database::VIDEO || !ListVideosById(request.of, ids, items))
        return false;
      if (variants && !ListVariantsOf(ids, items))
        return false;
    }
    if (m_database == Database::VIDEO)
      LoadVideoListDetails(request.details, items);
    return true;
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
      MEDIA::LIBRARY_QUERY::SourcesOf(*QueryTypeOf(request)).front()};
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
  // A video's details come with all of the item, as its info getters load them
  if (m_database != Database::VIDEO)
    request.details = details;
  CFileItemList items;
  if (!List(request, items) || items.IsEmpty())
    return nullptr;
  const std::shared_ptr<CFileItem> item{items.Get(0)};
  if (!details.empty() && m_database == Database::VIDEO)
    LoadVideoDetails(reference, details, *item);
  if (m_database == Database::MUSIC)
    LoadMusicDetails(reference, *item);
  // The databases don't return art with items; the thumb loaders read it, including art taken
  // from the album or show
  if (details.contains(Detail::ART))
  {
    if (m_database == Database::VIDEO)
      CVideoThumbLoader().FillLibraryArt(*item);
    else
      CMusicThumbLoader().FillLibraryArt(*item);
  }
  return item;
}

void CDatabaseBackend::LoadMusicDetails(const MEDIA::ItemReference& reference,
                                        CFileItem& item) const
{
  const std::optional<int> id{IdOf(reference)};
  if (!id || (reference.type != MEDIA::TYPE::ARTIST && reference.type != MEDIA::TYPE::ALBUM))
    return;
  CMusicDatabase db;
  if (!db.Open())
    return;
  if (reference.type == MEDIA::TYPE::ARTIST)
  {
    CArtist artist;
    if (!db.GetArtist(*id, artist))
      return;
    item.GetMusicInfoTag()->SetArtist(artist);
    CMusicDatabase::SetPropertiesFromArtist(item, artist);
  }
  else
  {
    CAlbum album;
    if (!db.GetAlbum(*id, album, false))
      return;
    item.GetMusicInfoTag()->SetAlbum(album);
    CMusicDatabase::SetPropertiesFromAlbum(item, album);
  }
}

bool CDatabaseBackend::ListPeopleOf(const ListRequest& request, CFileItemList& items) const
{
  const MEDIA::ItemReference& parent{request.parent->reference};
  const std::optional<int> id{IdOf(parent)};
  if (!id || parent.backend != m_id)
    return false;

  // Who is credited on the item, in the order of their role
  struct Credited
  {
    int id;
    MEDIA::TYPE type;
    std::string name;
    Credit credit;
  };
  std::vector<Credited> credited;
  std::map<std::string, int, std::less<>> positions;
  const auto add{
      [&credited, &positions](int person, MEDIA::TYPE type, std::string name, std::string role,
                              std::string label = {}, std::optional<int> position = {})
      {
        const int next{positions[role]++};
        credited.push_back({person, type, std::move(name),
                            Credit{std::move(role), std::move(label), position.value_or(next)}});
      }};
  if (m_database == Database::MUSIC)
  {
    CMusicDatabase db;
    if (!db.Open())
      return false;
    if (parent.type == MEDIA::TYPE::SONG)
    {
      CSong song;
      if (!db.GetSong(*id, song))
        return false;
      for (const CArtistCredit& artist : song.artistCredits)
        add(artist.GetArtistId(), MEDIA::TYPE::ARTIST, artist.GetArtist(),
            std::string{ROLE::ARTIST});
      for (const CMusicRole& role : song.GetContributors())
        add(role.GetArtistId(), MEDIA::TYPE::ARTIST, role.GetArtist(), role.GetRoleDesc());
    }
    else if (parent.type == MEDIA::TYPE::ALBUM)
    {
      CAlbum album;
      if (!db.GetAlbum(*id, album, false))
        return false;
      for (const CArtistCredit& artist : album.artistCredits)
        add(artist.GetArtistId(), MEDIA::TYPE::ARTIST, artist.GetArtist(),
            std::string{ROLE::ALBUM_ARTIST});
    }
    else
      return false;
  }
  else
  {
    CVideoDatabase db;
    std::vector<CVideoDatabase::Credit> credits;
    if (!db.Open() || !db.GetCreditsOfItem(parent.type, *id, credits))
      return false;
    for (const CVideoDatabase::Credit& credit : credits)
      add(credit.idPerson, credit.role, credit.name, MEDIA::NameOf(credit.role), credit.character,
          credit.role == MEDIA::TYPE::ACTOR ? std::optional<int>{credit.order} : std::nullopt);
  }

  const std::string requested{RequestedRoleOf(request)};
  std::erase_if(
      credited, [&requested](const Credited& person)
      {
        return person.id <= 0 ||
               (!requested.empty() && !StringUtils::EqualsNoCase(person.credit.role, requested));
      });
  if (credited.empty())
    return true;

  // The music database lists its artists by id; the video database has no such listing of its
  // people, who get the path that names them, as a listing of people outside a directory gives it
  CFileItemList listed;
  if (m_database == Database::MUSIC)
  {
    std::vector<int> ids;
    for (const Credited& person : credited)
      ids.push_back(person.id);
    const std::optional<MEDIA::LIBRARY_QUERY::TYPE> type{
        MEDIA::LIBRARY_QUERY::TypeOf(MEDIA::TYPE::ARTIST)};
    if (!type || !MEDIA::LIBRARY_QUERY::ItemsById(MEDIA::LIBRARY_QUERY::SourcesOf(*type).front(),
                                                  ids, listed))
      return false;
  }
  // Once per credit, so someone in several roles is listed once for each
  for (const Credited& person : credited)
  {
    std::shared_ptr<CFileItem> item;
    for (const auto& artist : listed)
    {
      const std::optional<MEDIA::ItemReference> reference{ReferenceOf(*artist)};
      if (reference && IdOf(*reference) == person.id)
      {
        item = std::make_shared<CFileItem>(*artist);
        break;
      }
    }
    if (!item && m_database == Database::VIDEO)
    {
      const MEDIA::ItemReference reference{m_id, person.type, std::to_string(person.id)};
      item = std::make_shared<CFileItem>(CMediaPath::IdentityPath(reference, true), true);
      item->SetLabel(person.name);
      CVideoInfoTag& tag{*item->GetVideoInfoTag()};
      tag.SetMediaType(person.type);
      tag.m_iDbId = person.id;
      tag.m_strTitle = person.name;
    }
    if (!item)
      continue;
    SetCredit(*item, person.credit);
    items.Add(item);
  }
  return true;
}

std::vector<PlaybackOption> CDatabaseBackend::ResolveSource(const MEDIA::ItemReference& reference,
                                                            const std::string& sourceId)
{
  // An item plays from its file as the database keeps it, which the player opens as for any file
  const std::shared_ptr<CFileItem> item{GetItem(reference, {})};
  if (!item)
    return {};
  PlaybackOption option;
  option.url = item->HasVideoInfoTag() ? item->GetVideoInfoTag()->m_strFileNameAndPath
                                       : item->GetMusicInfoTag()->GetURL();
  if (option.url.empty())
    return {};
  return {option};
}

bool CDatabaseBackend::ListExtras(const ListRequest& request, CFileItemList& items) const
{
  // A version's extras are its movie's
  const MEDIA::ItemReference& movie{request.parent->reference};
  const std::optional<int> id{ItemIdOf(movie)};
  if (m_database != Database::VIDEO || movie.type != MEDIA::TYPE::MOVIE || !id)
    return false;
  // The database names no other related type for an extra than that
  if (!request.relation->type.empty() && request.relation->type != RELATED::EXTRA)
    return true;
  CVideoDatabase db;
  if (!db.Open() ||
      !db.GetMoviesByWhere(StringUtils::Format("{}?assetType={}", VIDEO::DB_PATH::MOVIE_TITLES,
                                               static_cast<int>(VideoAssetType::EXTRA)),
                           CDatabase::Filter(db.PrepareSQL("idMovie = %i", *id)), items))
    return false;
  for (const auto& item : items)
    SetRelatedType(*item, std::string{RELATED::EXTRA});
  return true;
}

bool CDatabaseBackend::ListDiscography(const ListRequest& request, CFileItemList& items) const
{
  const MEDIA::ItemReference& artist{request.parent->reference};
  const std::optional<int> id{IdOf(artist)};
  if (m_database != Database::MUSIC || artist.type != MEDIA::TYPE::ARTIST || !id ||
      request.relation->owned ||
      (!request.relation->type.empty() && request.relation->type != RELATED::DISCOGRAPHY))
    return false;
  CMusicDatabase db;
  CFileItemList discography;
  if (!db.Open() || !db.GetArtistDiscography(*id, discography))
    return false;

  std::vector<int> ids;
  for (const auto& entry : discography)
  {
    if (const int album{entry->GetMusicInfoTag()->GetDatabaseId()}; album > 0)
      ids.push_back(album);
  }
  CFileItemList albums;
  if (!ids.empty() &&
      !MEDIA::LIBRARY_QUERY::ItemsById(
          MEDIA::LIBRARY_QUERY::SourcesOf(*MEDIA::LIBRARY_QUERY::TypeOf(MEDIA::TYPE::ALBUM))
              .front(),
          ids, albums))
    return false;

  // In the order of the discography; an album only scraped is in no library
  for (const auto& entry : discography)
  {
    const int album{entry->GetMusicInfoTag()->GetDatabaseId()};
    std::shared_ptr<CFileItem> item;
    if (album > 0)
    {
      const auto listed{std::ranges::find_if(
          albums, [album](const auto& listedAlbum)
          { return listedAlbum->GetMusicInfoTag()->GetDatabaseId() == album; })};
      if (listed == albums.end())
        continue;
      item = *listed;
    }
    else
    {
      item = std::make_shared<CFileItem>(entry->GetLabel());
      MUSIC_INFO::CMusicInfoTag& tag{*item->GetMusicInfoTag()};
      tag.SetTitle(entry->GetLabel());
      tag.SetAlbum(entry->GetLabel());
      tag.SetType(MEDIA::TYPE::ALBUM);
      if (const std::optional<int> year{NumberOf(entry->GetLabel2())})
        tag.SetYear(*year);
      tag.SetLoaded();
      item->SetProperty(MEDIA::PROPERTY_UNAVAILABLE, true);
    }
    SetRelatedType(*item, std::string{RELATED::DISCOGRAPHY});
    items.Add(item);
  }
  return true;
}

bool CDatabaseBackend::ListItemsOf(const ListRequest& request, CFileItemList& items) const
{
  const MEDIA::ItemReference& person{request.parent->reference};
  const std::optional<int> id{IdOf(person)};
  // Narrowed further or asked recursively, it can't be answered by the links alone
  if (!id || person.backend != m_id || request.query || request.recursive || !Keeps(request.of))
    return false;

  // The items the person is credited on, by their ids, each with its credit
  std::vector<std::pair<int, Credit>> credits;
  if (m_database == Database::MUSIC)
  {
    CMusicDatabase db;
    std::vector<CMusicDatabase::Credit> found;
    if (person.type != MEDIA::TYPE::ARTIST || !db.Open() ||
        !db.GetCreditsOfArtist(*id, request.of, found))
      return false;
    for (const CMusicDatabase::Credit& credit : found)
      credits.emplace_back(credit.idMedia, Credit{credit.role, "", credit.order});
  }
  else
  {
    CVideoDatabase db;
    std::vector<CVideoDatabase::Credit> found;
    if (!db.Open() || !db.GetCreditsOfPerson(*id, request.of, found))
      return false;
    for (const CVideoDatabase::Credit& credit : found)
      credits.emplace_back(credit.idPerson,
                           Credit{MEDIA::NameOf(credit.role), credit.character, credit.order});
  }
  const std::string requested{RequestedRoleOf(request)};
  std::erase_if(credits,
                [&requested](const auto& credit) {
                  return !requested.empty() && !StringUtils::EqualsNoCase(credit.second.role, requested);
                });
  if (credits.empty())
    return true;

  std::vector<int> ids;
  for (const auto& [item, credit] : credits)
    ids.push_back(item);
  const std::optional<MEDIA::LIBRARY_QUERY::TYPE> type{MEDIA::LIBRARY_QUERY::TypeOf(request.of)};
  CFileItemList listed;
  if (!type ||
      !MEDIA::LIBRARY_QUERY::ItemsById(MEDIA::LIBRARY_QUERY::SourcesOf(*type).front(), ids, listed))
    return false;
  // Once per credit, so an item the person has several roles on is listed once for each
  for (const auto& [itemId, credit] : credits)
  {
    for (const auto& item : listed)
    {
      const std::optional<MEDIA::ItemReference> reference{ReferenceOf(*item)};
      if (!reference || IdOf(*reference) != itemId)
        continue;
      auto credited{std::make_shared<CFileItem>(*item)};
      SetCredit(*credited, credit);
      items.Add(credited);
      break;
    }
  }
  items.Sort(request.sorting);
  const SortDescription& page{request.sorting};
  if (page.limitEnd > 0 || page.limitStart > 0)
  {
    const int total{items.Size()};
    CFileItemList paged;
    for (int i = page.limitStart; i < total && (page.limitEnd <= 0 || i < page.limitEnd); ++i)
      paged.Add(items.Get(i));
    items.Clear();
    items.Append(paged);
    SetTotal(items, total);
  }
  return true;
}

bool CDatabaseBackend::ListVideoDetailsOnly(const ListRequest& request, CFileItemList& items) const
{
  // The details are kept by the item's database id, those of a version or an extra by its movie's,
  // and the streams by the file the item plays
  for (const std::string& id : request.ids)
  {
    const MEDIA::ItemReference reference{m_id, request.of, id};
    const std::optional<int> dbId{ItemIdOf(reference)};
    if (!dbId)
      return false;
    auto item{std::make_shared<CFileItem>()};
    CVideoInfoTag& tag{*item->GetVideoInfoTag()};
    tag.SetMediaType(AssetKeyOf(reference) ? MEDIA::TYPE::MOVIE : MEDIA::TYPE{reference.type});
    tag.m_iDbId = *dbId;
    tag.m_iFileId = AssetKeyOf(reference).value_or(-1);
    MEDIA::SetReference(*item, reference);
    items.Add(item);
  }
  LoadVideoListDetails(request.details, items);
  return true;
}

void CDatabaseBackend::LoadVideoListDetails(const std::set<Detail>& details,
                                            CFileItemList& items) const
{
  static constexpr std::array<std::pair<Detail, int>, 4> FLAGS{{
      {Detail::PEOPLE, VideoDbDetailsCast},
      {Detail::RATINGS, VideoDbDetailsRating},
      {Detail::TAGS, VideoDbDetailsTag},
      {Detail::EXTERNAL_IDS, VideoDbDetailsUniqueID},
  }};
  int flags{VideoDbDetailsNone};
  for (const auto& [detail, flag] : FLAGS)
  {
    if (details.contains(detail))
      flags |= flag;
  }
  const bool streams{details.contains(Detail::STREAM_DETAILS)};
  if (flags == VideoDbDetailsNone && !streams)
    return;

  std::map<MEDIA::TYPE, std::vector<CVideoInfoTag*>> byType;
  for (const auto& item : items)
  {
    if (item->HasVideoInfoTag() && item->GetVideoInfoTag()->m_iDbId > 0)
      byType[item->GetVideoInfoTag()->GetMediaType()].push_back(item->GetVideoInfoTag());
  }
  CVideoDatabase db;
  if (byType.empty() || !db.Open())
    return;
  for (const auto& [type, tags] : byType)
  {
    // Items given by their ids alone don't know their files yet
    std::vector<CVideoInfoTag*> withoutFile;
    std::ranges::copy_if(tags, std::back_inserter(withoutFile),
                         [](const CVideoInfoTag* tag) { return tag->m_iFileId < 0; });
    db.AddFilesForList(withoutFile, type);
    if (flags != VideoDbDetailsNone)
      db.GetDetailsForList(tags, type, flags);
    if (streams)
      db.AddStreamDetailsForList(tags);
  }
}

void CDatabaseBackend::LoadVideoDetails(const MEDIA::ItemReference& reference,
                                        const std::set<Detail>& details,
                                        CFileItem& item) const
{
  static constexpr std::array<std::pair<Detail, int>, 5> FLAGS{{
      {Detail::PEOPLE, VideoDbDetailsCast},
      {Detail::RATINGS, VideoDbDetailsRating},
      {Detail::TAGS, VideoDbDetailsTag},
      {Detail::EXTERNAL_IDS, VideoDbDetailsUniqueID},
      {Detail::STREAM_DETAILS, VideoDbDetailsStream},
  }};
  // A movie's linked TV shows and where an episode starts in a file holding several aren't details
  // of the model, but the info dialog shows them
  int flags{VideoDbDetailsShowLink | VideoDbDetailsBookmark};
  for (const auto& [detail, flag] : FLAGS)
  {
    if (details.contains(detail))
      flags |= flag;
  }
  const std::optional<int> id{ItemIdOf(reference)};
  CVideoDatabase db;
  if (!id || !db.Open())
    return;

  CVideoInfoTag tag;
  bool loaded{false};
  switch (reference.type)
  {
    using enum MEDIA::TYPE;
    case MOVIE:
    case EXTRA:
      loaded = db.GetMovieInfo("", tag, *id, -1, AssetKeyOf(reference).value_or(-1), flags);
      break;
    case TV_SHOW:
      loaded = db.GetTvShowInfo("", tag, *id, nullptr, flags);
      break;
    case SEASON:
      loaded = db.GetSeasonInfo(*id, tag, nullptr, true);
      break;
    case EPISODE:
      loaded = db.GetEpisodeInfo("", tag, *id, flags);
      break;
    case MUSIC_VIDEO:
      loaded = db.GetMusicVideoInfo("", tag, *id, flags);
      break;
    default:
      break;
  }
  if (loaded)
    *item.GetVideoInfoTag() = tag;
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
  const std::optional<int> id{reference ? IdOf(*reference) : std::nullopt};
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

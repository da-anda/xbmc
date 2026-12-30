/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "LibraryBackend.h"

#include "Exception.h"
#include "FileItem.h"
#include "FileItemList.h"
#include "LanguageHook.h"
#include "ServiceBroker.h"
#include "commons/Exception.h"
#include "library/AddonBackend.h"
#include "library/LibraryChanges.h"
#include "library/LibraryCredits.h"
#include "library/LibraryManager.h"
#include "library/LibraryTotals.h"
#include "library/LibraryVariants.h"
#include "library/MediaPath.h"
#include "media/ItemCapabilities.h"
#include "media/LibraryItemReference.h"
#include "media/LibraryItemSource.h"
#include "media/LibraryQuery.h"
#include "utils/ArtTypes.h"
#include "utils/SortUtils.h"
#include "utils/StringUtils.h"
#include "utils/log.h"

#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>
#include <optional>
#include <regex>
#include <set>

using namespace std::chrono_literals;

namespace XBMCAddon
{
namespace kodilibrary
{
namespace
{
//! How long Kodi waits for a backend to answer
constexpr auto CALL_TIMEOUT{30s};

//! A date an add-on gave; raises an error for one that isn't a W3C date
/*!
 * A date the add-on gives; nullopt for none. One in a form other than W3C's is the add-on's error;
 * one in that form that Kodi can't keep, such as a server's placeholder "0001-01-01", is left out
 * so the rest of the answer stands.
 */
std::optional<KODI::LIBRARIES::RecordDate> DateOf(const String& date, const char* method)
{
  if (date.empty())
    return std::nullopt;
  std::optional<KODI::LIBRARIES::RecordDate> parsed{KODI::LIBRARIES::RecordDate::FromString(date)};
  if (parsed)
    return parsed;
  static const std::regex form{R"(\d{4}(-\d{2}(-\d{2}([T ]\d{2}:\d{2}(:\d{2})?.*)?)?)?)"};
  if (!std::regex_match(date, form))
    throw WrongTypeException("Item.%s(): \"%s\" isn't a date such as \"1999-05-17\"", method,
                             date.c_str());
  CLog::Log(LOGWARNING, "kodilibrary: Item.{}(): \"{}\" isn't a date Kodi can keep, left out",
            method, date);
  return std::nullopt;
}

//! As InfoTagVideo adds the streams an add-on gives
void AddStream(CStreamDetails& streams, CStreamDetail* stream)
{
  stream->SetSource(CStreamDetail::EXTERNAL);
  streams.AddStream(stream);
  streams.DetermineBestStreams();
}

//! As JSON-RPC names these properties
std::vector<String> NamesOf(const std::set<KODI::LIBRARIES::Detail>& details)
{
  using enum KODI::LIBRARIES::Detail;
  static const std::map<KODI::LIBRARIES::Detail, String> names{
      {ART, "art"},
      {PEOPLE, "people"},
      {RATINGS, "ratings"},
      {TAGS, "tags"},
      {EXTERNAL_IDS, "externalids"},
      {STREAM_DETAILS, "streamdetails"},
      {VARIANTS, "variants"},
      {TOTAL, "total"},
  };
  std::vector<String> wanted;
  for (const KODI::LIBRARIES::Detail detail : details)
    wanted.push_back(names.at(detail));
  return wanted;
}
} // namespace

/*!
 * \brief Kodi's side of a registered backend: queues Kodi's calls for the thread that serves the
 * backend, and waits for the answer.
 */
/*!
 * \brief An update() call Kodi waits for.
 */
class UpdateCall : public AddonClass
{
public:
  UpdateCall(const KODI::MEDIA::ItemReference& reference,
             const KODI::LIBRARIES::ItemChanges& changes)
    : reference(new Reference(KODI::MEDIA::NameOf(reference.type), reference.id)),
      changes(new ItemChanges(changes))
  {
  }

  void Finish(bool stored)
  {
    m_stored = stored;
    m_finished.Set();
  }
  //! Nullopt if the call didn't finish within \p timeout
  std::optional<bool> Wait(std::chrono::milliseconds timeout)
  {
    if (!m_finished.Wait(timeout))
      return std::nullopt;
    return m_stored;
  }

  AddonClass::Ref<Reference> reference;
  AddonClass::Ref<ItemChanges> changes;

private:
  CEvent m_finished{true};
  bool m_stored{false};
};

/*!
 * \brief A refresh() or remove() call Kodi waits for.
 */
class ItemCall : public AddonClass
{
public:
  enum class Action
  {
    REFRESH,
    REMOVE,
  };

  ItemCall(Action action, const KODI::MEDIA::ItemReference& reference)
    : action(action),
      reference(new Reference(KODI::MEDIA::NameOf(reference.type), reference.id))
  {
  }

  void Finish(bool done)
  {
    m_done = done;
    m_finished.Set();
  }
  //! Nullopt if the call didn't finish within \p timeout
  std::optional<bool> Wait(std::chrono::milliseconds timeout)
  {
    if (!m_finished.Wait(timeout))
      return std::nullopt;
    return m_done;
  }

  const Action action;
  AddonClass::Ref<Reference> reference;

private:
  CEvent m_finished{true};
  bool m_done{false};
};

class CBackendConnection : public KODI::LIBRARIES::IAddonBackendConnection
{
public:
  explicit CBackendConnection(Backend* backend) : m_backend(backend) {}

  void OnQuit() override { m_quitting = true; }

  bool List(const std::string& backendId,
            const KODI::LIBRARIES::ListRequest& request,
            CFileItemList& items) override
  {
    AddonClass::Ref<ListRequest> call{new ListRequest(request, backendId)};
    {
      std::unique_lock lock(m_lock);
      if (!m_backend ||
          !m_backend->Queue(new CallbackFunction<Backend, AddonClass::Ref<ListRequest>>(
              m_backend, &Backend::CallList, call)))
        return false;
    }

    for (auto waited = 0ms; waited < CALL_TIMEOUT; waited += 100ms)
    {
      if (const auto result{call->Wait(100ms)})
      {
        if (*result != ListRequest::Result::ANSWERED)
          return false;
        for (const auto& item : call->GetItems())
          items.Add(item);
        if (const std::optional<int> total{call->GetTotal()})
          KODI::LIBRARIES::SetTotal(items, *total);
        return true;
      }
      if (!IsConnected() || m_quitting)
        break;
    }
    call->Cancel();
    CLog::Log(LOGWARNING, "Library backend {} didn't answer in time", backendId);
    return false;
  }

  std::shared_ptr<CFileItem> GetItem(const std::string& backendId,
                                     const KODI::MEDIA::ItemReference& reference,
                                     const std::set<KODI::LIBRARIES::Detail>& details) override
  {
    AddonClass::Ref<ItemRequest> call{new ItemRequest(reference, backendId, details)};
    {
      std::unique_lock lock(m_lock);
      if (!m_backend ||
          !m_backend->Queue(new CallbackFunction<Backend, AddonClass::Ref<ItemRequest>>(
              m_backend, &Backend::CallGetItem, call)))
        return nullptr;
    }

    for (auto waited = 0ms; waited < CALL_TIMEOUT; waited += 100ms)
    {
      if (const auto answered{call->Wait(100ms)})
        return *answered ? call->GetItem() : nullptr;
      if (!IsConnected() || m_quitting)
        break;
    }
    CLog::Log(LOGWARNING, "Library backend {} didn't give an item in time", backendId);
    return nullptr;
  }

  std::vector<KODI::LIBRARIES::PlaybackOption> ResolveSource(
      const std::string& backendId,
      const KODI::MEDIA::ItemReference& reference,
      const std::string& sourceId) override
  {
    AddonClass::Ref<SourceRequest> call{new SourceRequest(reference, sourceId)};
    {
      std::unique_lock lock(m_lock);
      if (!m_backend ||
          !m_backend->Queue(new CallbackFunction<Backend, AddonClass::Ref<SourceRequest>>(
              m_backend, &Backend::CallResolveSource, call)))
        return {};
    }

    for (auto waited = 0ms; waited < CALL_TIMEOUT; waited += 100ms)
    {
      if (const auto answered{call->Wait(100ms)})
        return *answered ? call->GetOptions() : std::vector<KODI::LIBRARIES::PlaybackOption>{};
      if (!IsConnected() || m_quitting)
        break;
    }
    CLog::Log(LOGWARNING, "Library backend {} didn't resolve a source in time", backendId);
    return {};
  }

  std::optional<KODI::LIBRARIES::Access> DescribeAccess(const std::string& backendId) override
  {
    AddonClass::Ref<AccessRequest> call{new AccessRequest()};
    {
      std::unique_lock lock(m_lock);
      if (!m_backend ||
          !m_backend->Queue(new CallbackFunction<Backend, AddonClass::Ref<AccessRequest>>(
              m_backend, &Backend::CallDescribeAccess, call)))
        return std::nullopt;
    }

    for (auto waited = 0ms; waited < CALL_TIMEOUT; waited += 100ms)
    {
      if (const auto answered{call->Wait(100ms)})
        return *answered ? call->GetAccess() : std::nullopt;
      if (!IsConnected() || m_quitting)
        break;
    }
    CLog::Log(LOGWARNING, "Library backend {} didn't describe its access in time", backendId);
    return std::nullopt;
  }

  bool Update(const std::string& backendId,
              const KODI::MEDIA::ItemReference& reference,
              const KODI::LIBRARIES::ItemChanges& changes) override
  {
    AddonClass::Ref<UpdateCall> call{new UpdateCall(reference, changes)};
    {
      std::unique_lock lock(m_lock);
      if (!m_backend ||
          !m_backend->Queue(new CallbackFunction<Backend, AddonClass::Ref<UpdateCall>>(
              m_backend, &Backend::CallUpdate, call)))
        return false;
    }

    for (auto waited = 0ms; waited < CALL_TIMEOUT; waited += 100ms)
    {
      if (const auto stored{call->Wait(100ms)})
        return *stored;
      if (!IsConnected())
        break;
    }
    CLog::Log(LOGWARNING, "Library backend {} didn't store a change in time", backendId);
    return false;
  }

  bool Refresh(const std::string& backendId, const KODI::MEDIA::ItemReference& reference) override
  {
    return Call(backendId, ItemCall::Action::REFRESH, reference);
  }

  bool Remove(const std::string& backendId, const KODI::MEDIA::ItemReference& reference) override
  {
    return Call(backendId, ItemCall::Action::REMOVE, reference);
  }

  std::vector<std::string> ListArtTypes(const std::string& backendId,
                                        const KODI::MEDIA::ItemReference& reference) override
  {
    AddonClass::Ref<ArtTypesRequest> call{new ArtTypesRequest(reference)};
    {
      std::unique_lock lock(m_lock);
      if (!m_backend ||
          !m_backend->Queue(new CallbackFunction<Backend, AddonClass::Ref<ArtTypesRequest>>(
              m_backend, &Backend::CallListArtTypes, call)))
        return {};
    }

    for (auto waited = 0ms; waited < CALL_TIMEOUT; waited += 100ms)
    {
      if (const auto answered{call->Wait(100ms)})
        return *answered ? call->GetArtTypes() : std::vector<std::string>{};
      if (!IsConnected() || m_quitting)
        break;
    }
    CLog::Log(LOGWARNING, "Library backend {} didn't name art types in time", backendId);
    return {};
  }

  bool ListArt(const std::string& backendId,
               const KODI::MEDIA::ItemReference& reference,
               const std::string& artType,
               const std::string& folder,
               CFileItemList& choices) override
  {
    AddonClass::Ref<ArtRequest> call{new ArtRequest(reference, artType, folder)};
    {
      std::unique_lock lock(m_lock);
      if (!m_backend ||
          !m_backend->Queue(new CallbackFunction<Backend, AddonClass::Ref<ArtRequest>>(
              m_backend, &Backend::CallListArt, call)))
        return false;
    }

    for (auto waited = 0ms; waited < CALL_TIMEOUT; waited += 100ms)
    {
      if (const auto answered{call->Wait(100ms)})
      {
        if (*answered)
          call->GetChoices(choices);
        return *answered;
      }
      if (!IsConnected() || m_quitting)
        break;
    }
    CLog::Log(LOGWARNING, "Library backend {} didn't offer art in time", backendId);
    return false;
  }

  void Detach()
  {
    std::unique_lock lock(m_lock);
    m_backend = nullptr;
  }

private:
  bool Call(const std::string& backendId,
            ItemCall::Action action,
            const KODI::MEDIA::ItemReference& reference)
  {
    AddonClass::Ref<ItemCall> call{new ItemCall(action, reference)};
    {
      std::unique_lock lock(m_lock);
      if (!m_backend || !m_backend->Queue(new CallbackFunction<Backend, AddonClass::Ref<ItemCall>>(
                            m_backend, &Backend::CallItem, call)))
        return false;
    }

    for (auto waited = 0ms; waited < CALL_TIMEOUT; waited += 100ms)
    {
      if (const auto done{call->Wait(100ms)})
        return *done;
      if (!IsConnected())
        break;
    }
    CLog::Log(LOGWARNING, "Library backend {} didn't answer in time", backendId);
    return false;
  }

  bool IsConnected() const
  {
    std::unique_lock lock(m_lock);
    return m_backend != nullptr;
  }

  mutable CCriticalSection m_lock;
  Backend* m_backend;
  std::atomic<bool> m_quitting{false};
};

Reference::Reference(const String& type, const String& id, const String& subtype)
  : m_type(type),
    m_id(id),
    m_subtype(subtype)
{
}

Reference::~Reference() = default;

Properties Reference::getExternalIds() const
{
  Properties ids;
  for (const auto& [type, id] : m_externalIds)
    ids.emplace(type, id);
  return ids;
}

void Reference::SetMergedValue(String value, const KODI::MEDIA::ExternalIds& externalIds)
{
  m_value = std::move(value);
  m_externalIds = externalIds;
}

Sort::Sort(const String& field, bool descending) : m_field(field), m_descending(descending)
{
}

Sort::~Sort() = default;

ItemChanges::ItemChanges(KODI::LIBRARIES::ItemChanges changes) : m_changes(std::move(changes))
{
}

ItemChanges::~ItemChanges() = default;

String ItemChanges::getLastPlayed() const
{
  return m_changes.lastPlayed ? m_changes.lastPlayed->GetAsW3CDateTime() : String{};
}

double ItemChanges::getResumePosition() const
{
  return m_changes.resume ? m_changes.resume->position : 0.0;
}

double ItemChanges::getResumeTotal() const
{
  return m_changes.resume ? m_changes.resume->total : 0.0;
}

std::vector<String> ItemChanges::getArtTypes() const
{
  std::vector<String> types;
  for (const auto& [type, url] : m_changes.art)
    types.push_back(type);
  return types;
}

String ItemChanges::getArt(const String& artType) const
{
  const auto it{m_changes.art.find(artType)};
  return it != m_changes.art.end() ? it->second.image : String{};
}

bool ItemChanges::isArtFile(const String& artType) const
{
  const auto it{m_changes.art.find(artType)};
  return it != m_changes.art.end() && it->second.isFile;
}

ArtTypesRequest::ArtTypesRequest(const KODI::MEDIA::ItemReference& reference)
  : m_reference(reference)
{
}

ArtTypesRequest::~ArtTypesRequest() = default;

Reference* ArtTypesRequest::getReference() const
{
  return new Reference(KODI::MEDIA::NameOf(m_reference.type), m_reference.id);
}

void ArtTypesRequest::addArtType(const String& artType)
{
  if (!artType.empty() && std::ranges::find(m_artTypes, artType) == m_artTypes.end())
    m_artTypes.push_back(artType);
}

void ArtTypesRequest::Finish(bool answered)
{
  m_answered = answered;
  m_finished.Set();
}

std::optional<bool> ArtTypesRequest::Wait(std::chrono::milliseconds timeout)
{
  if (!m_finished.Wait(timeout))
    return std::nullopt;
  return m_answered;
}

ArtRequest::ArtRequest(const KODI::MEDIA::ItemReference& reference, String artType, String folder)
  : m_reference(reference),
    m_artType(std::move(artType)),
    m_folder(std::move(folder))
{
}

ArtRequest::~ArtRequest() = default;

Reference* ArtRequest::getReference() const
{
  return new Reference(KODI::MEDIA::NameOf(m_reference.type), m_reference.id);
}

void ArtRequest::addImage(const String& url, const String& label)
{
  if (!url.empty())
    m_choices.push_back({url, label, {}, false});
}

void ArtRequest::addFolder(const String& id, const String& label, const String& thumb)
{
  if (!id.empty())
    m_choices.push_back({id, label, thumb, true});
}

void ArtRequest::GetChoices(CFileItemList& choices) const
{
  for (const Choice& choice : m_choices)
  {
    // As given: a folder's path is the backend's id, without the slash a folder path gets
    const auto item{std::make_shared<CFileItem>(choice.path, choice.label)};
    item->SetFolder(choice.folder);
    if (!choice.thumb.empty())
      item->SetArt(KODI::ART::TYPE::THUMB, choice.thumb);
    choices.Add(item);
  }
}

void ArtRequest::Finish(bool answered)
{
  m_answered = answered;
  m_finished.Set();
}

std::optional<bool> ArtRequest::Wait(std::chrono::milliseconds timeout)
{
  if (!m_finished.Wait(timeout))
    return std::nullopt;
  return m_answered;
}

Source::Source(const String& id, const String& kind, const String& mimeType)
  : m_source{id, KODI::MEDIA::SourceKind::FILE, mimeType}
{
  if (kind.empty())
    return;
  if (const auto known{KODI::MEDIA::SourceKindFromName(kind)})
    m_source.kind = *known;
  else
    CLog::Log(LOGWARNING, "kodilibrary.Source: unknown kind \"{}\", taken as a file", kind);
}

Source::~Source() = default;

PlaybackOption::PlaybackOption(const String& url) : m_option{url, {}}
{
}

PlaybackOption::~PlaybackOption() = default;

void PlaybackOption::setHeaders(const Properties& headers)
{
  m_option.headers.clear();
  for (const auto& [name, value] : headers)
    m_option.headers.emplace(name, value);
}

void PlaybackOption::setPlayMethod(const String& method)
{
  if (const auto known{KODI::LIBRARIES::PlayMethodFromName(method)})
    m_option.method = *known;
  else
    CLog::Log(LOGWARNING, "kodilibrary.PlaybackOption: unknown play method \"{}\", kept as {}",
              method, KODI::LIBRARIES::NameOf(m_option.method));
}

Category::Category(const String& type, const String& value)
{
  m_category.type = type;
  m_category.value = value;
}

Category::~Category() = default;

void Category::setId(const String& id)
{
  m_category.id = id;
}

void Category::setExternalIds(const Properties& ids)
{
  m_category.externalIds.clear();
  for (const auto& [name, id] : ids)
  {
    if (!name.empty() && !id.empty())
      m_category.externalIds.emplace(name, id);
  }
}

void Category::setArt(const Properties& art)
{
  m_category.art.clear();
  for (const auto& [type, url] : art)
    m_category.art.emplace(type, url);
}

void Category::setTotal(int total)
{
  if (total >= 0)
    m_total = total;
}

PersonLink::PersonLink(const String& id, const String& name, const String& role)
{
  m_link.kind = KODI::LIBRARIES::LinkKind::PERSON;
  m_link.to = {{}, KODI::MEDIA::TYPE::PERSON, id};
  m_link.title = name;
  m_link.subtype = role;
}

PersonLink::~PersonLink() = default;

void PersonLink::setCharacter(const String& character)
{
  m_link.label = character;
}

void PersonLink::setOrder(int order)
{
  m_link.position = order;
}

void PersonLink::setThumb(const String& thumb)
{
  m_link.thumb = thumb;
}

Movie::Movie(Item* item) : m_item(item)
{
}

Movie::~Movie() = default;

void Movie::setTagline(const String& tagline)
{
  m_item->TypeMetadata<KODI::LIBRARIES::MovieMetadata>("getMovie").tagline = tagline;
}

void Movie::setOutline(const String& outline)
{
  m_item->TypeMetadata<KODI::LIBRARIES::MovieMetadata>("getMovie").outline = outline;
}

void Movie::setTop250(int rank)
{
  m_item->TypeMetadata<KODI::LIBRARIES::MovieMetadata>("getMovie").top250 = rank;
}

void Movie::setTrailer(const String& url)
{
  m_item->TypeMetadata<KODI::LIBRARIES::MovieMetadata>("getMovie").trailer = url;
}

TvShow::TvShow(Item* item) : m_item(item)
{
}

TvShow::~TvShow() = default;

void TvShow::setTagline(const String& tagline)
{
  m_item->TypeMetadata<KODI::LIBRARIES::TvShowMetadata>("getTvShow").tagline = tagline;
}

void TvShow::setStatus(const String& status)
{
  m_item->TypeMetadata<KODI::LIBRARIES::TvShowMetadata>("getTvShow").status = status;
}

Episode::Episode(Item* item) : m_item(item)
{
}

Episode::~Episode() = default;

void Episode::setAirsBefore(int season, int episode)
{
  auto& metadata{m_item->TypeMetadata<KODI::LIBRARIES::EpisodeMetadata>("getEpisode")};
  metadata.airsBeforeSeason = season;
  metadata.airsBeforeEpisode = episode;
}

void Episode::setProductionCode(const String& code)
{
  m_item->TypeMetadata<KODI::LIBRARIES::EpisodeMetadata>("getEpisode").productionCode = code;
}

MusicVideo::MusicVideo(Item* item) : m_item(item)
{
}

MusicVideo::~MusicVideo() = default;

void MusicVideo::setAlbum(const String& album)
{
  m_item->TypeMetadata<KODI::LIBRARIES::MusicVideoMetadata>("getMusicVideo").album = album;
}

void MusicVideo::setTrack(int track)
{
  m_item->TypeMetadata<KODI::LIBRARIES::MusicVideoMetadata>("getMusicVideo").track = track;
}

Album::Album(Item* item) : m_item(item)
{
}

Album::~Album() = default;

void Album::setAlbumType(const String& albumType)
{
  m_item->TypeMetadata<KODI::LIBRARIES::AlbumMetadata>("getAlbum").albumType = albumType;
}

void Album::setCompilation(bool compilation)
{
  m_item->TypeMetadata<KODI::LIBRARIES::AlbumMetadata>("getAlbum").compilation = compilation;
}

void Album::setBoxSet(bool boxSet)
{
  m_item->TypeMetadata<KODI::LIBRARIES::AlbumMetadata>("getAlbum").boxSet = boxSet;
}

void Album::setOriginalRelease(const String& date)
{
  m_item->TypeMetadata<KODI::LIBRARIES::AlbumMetadata>("getAlbum").originalRelease =
      DateOf(date, "setOriginalRelease");
}

Song::Song(Item* item) : m_item(item)
{
}

Song::~Song() = default;

void Song::setLyrics(const String& lyrics)
{
  m_item->TypeMetadata<KODI::LIBRARIES::SongMetadata>("getSong").lyrics = lyrics;
}

void Song::setBpm(int bpm)
{
  m_item->TypeMetadata<KODI::LIBRARIES::SongMetadata>("getSong").bpm = bpm;
}

void Song::setComment(const String& comment)
{
  m_item->TypeMetadata<KODI::LIBRARIES::SongMetadata>("getSong").comment = comment;
}

Person::Person(Item* item) : m_item(item)
{
}

Person::~Person() = default;

void Person::setGender(const String& gender)
{
  m_item->TypeMetadata<KODI::LIBRARIES::PersonMetadata>("getPerson").gender = gender;
}

void Person::setKind(const String& kind)
{
  m_item->TypeMetadata<KODI::LIBRARIES::PersonMetadata>("getPerson").kind = kind;
}

void Person::setDisambiguation(const String& disambiguation)
{
  m_item->TypeMetadata<KODI::LIBRARIES::PersonMetadata>("getPerson").disambiguation =
      disambiguation;
}

void Person::setInstruments(const std::vector<String>& instruments)
{
  m_item->TypeMetadata<KODI::LIBRARIES::PersonMetadata>("getPerson").instruments = instruments;
}

Item::Item(const String& id, const String& type)
  : m_record({{}, KODI::MEDIA::MediaType::Of(type), id})
{
}

Item::~Item() = default;

template<typename T>
T& Item::TypeMetadata(const char* method)
{
  T* metadata{m_record.TypeMetadataAs<T>()};
  if (!metadata)
    throw WrongTypeException("Item.%s() isn't for an item of the type \"%s\"", method,
                             KODI::MEDIA::NameOf(m_record.reference.type).c_str());
  return *metadata;
}

void Item::setTitle(const String& title)
{
  m_record.common.title = title;
}

void Item::setSortTitle(const String& sortTitle)
{
  m_record.common.sortTitle = sortTitle;
}

void Item::setOriginalTitle(const String& originalTitle)
{
  m_record.common.originalTitle = originalTitle;
}

void Item::setDescription(const String& description)
{
  m_record.common.description = description;
}

void Item::setBegan(const String& date)
{
  m_record.common.began = DateOf(date, "setBegan");
}

void Item::setEnded(const String& date)
{
  m_record.common.ended = DateOf(date, "setEnded");
}

void Item::setAdded(const String& date)
{
  m_record.common.added = DateOf(date, "setAdded");
}

void Item::setDuration(int seconds)
{
  m_record.common.duration = std::max(seconds, 0);
}

void Item::setRating(const String& source, double value, int votes, bool isDefault)
{
  m_record.common.ratings[source] = {static_cast<float>(value), votes, isDefault};
}

void Item::setUserRating(int rating)
{
  m_record.common.userRating = std::clamp(rating, 0, 10);
}

void Item::addContentRating(const String& value,
                            const String& system,
                            const String& region,
                            bool isDefault)
{
  if (value.empty())
    return;
  m_record.common.contentRatings.push_back({value, system, region, isDefault});
}

void Item::setArt(const Properties& art)
{
  for (const auto& [type, url] : art)
    m_record.common.art[type] = url;
}

void Item::setCapabilities(const std::vector<String>& capabilities)
{
  m_record.capabilities = capabilities;
}

void Item::setExternalIds(const Properties& ids)
{
  m_record.externalIds.clear();
  for (const auto& [name, id] : ids)
  {
    if (!name.empty() && !id.empty())
      m_record.externalIds.emplace(name, id);
  }
}

void Item::setSource(const Source* source)
{
  if (source && !source->Get().id.empty())
    m_record.source = source->Get();
}

void Item::setProgress(int finishCount,
                       const String& lastUsed,
                       double currentPosition,
                       double length)
{
  KODI::LIBRARIES::Progress progress;
  progress.finishCount = std::max(finishCount, 0);
  if (!lastUsed.empty())
  {
    if (const auto date{DateOf(lastUsed, "setProgress")})
      progress.lastUsed = date->value;
  }
  progress.position = std::max(currentPosition, 0.0);
  progress.length = std::max(length, 0.0);
  m_record.progress = progress;
}

void Item::addHolder(
    const String& type, const String& id, const String& title, int position, int group)
{
  KODI::LIBRARIES::Link link;
  link.kind = KODI::LIBRARIES::LinkKind::CHILD;
  link.to = {{}, KODI::MEDIA::MediaType::Of(type), id};
  link.title = title;
  link.position = position;
  link.group = group;
  m_record.links.push_back(std::move(link));
}

void Item::setHasLinks(const String& kind, int total, int finished)
{
  using enum KODI::LIBRARIES::LinkHint;
  static const std::map<std::string, KODI::LIBRARIES::LinkHint, std::less<>> hints{
      {"variant", VARIANT}, {"extra", EXTRA}, {"related", RELATED},
      {"child", CHILD},     {"item", ITEM},
  };
  const auto hint{hints.find(kind)};
  if (hint == hints.end())
    throw WrongTypeException("Item.setHasLinks(): unknown kind of links \"%s\"", kind.c_str());
  KODI::LIBRARIES::LinkCount count;
  if (total >= 0)
    count.total = total;
  if (finished >= 0)
    count.finished = finished;
  m_record.hasLinks[hint->second] = count;
}

void Item::addVariant(Item* variant)
{
  if (!variant || variant == this || variant->m_record.reference.id.empty())
    return;
  m_variants.emplace_back(variant);
  m_record.hasLinks.try_emplace(KODI::LIBRARIES::LinkHint::VARIANT);
}

void Item::setVariantOf(const String& itemId)
{
  m_record.variantOf = itemId;
}

void Item::setLabels(const Properties& labels)
{
  m_record.labels.clear();
  for (const auto& [type, label] : labels)
    m_record.labels.emplace(type, label);
}

void Item::setDefaultVariant(bool isDefault)
{
  m_record.isDefaultVariant = isDefault;
}

void Item::setTotal(int total)
{
  if (total >= 0)
    m_record.total = total;
}

void Item::addCategory(const Category* category)
{
  if (category)
    m_record.categories.push_back(category->Get());
}

void Item::setTags(const std::vector<String>& tags)
{
  m_record.tags = tags;
}

void Item::addPerson(const PersonLink* person)
{
  if (person && !person->Get().title.empty())
    m_record.links.push_back(person->Get());
}

void Item::addVideoStream(const xbmc::VideoStreamDetail* stream)
{
  if (stream)
    AddStream(m_record.streams, stream->ToStreamDetailVideo());
}

void Item::addAudioStream(const xbmc::AudioStreamDetail* stream)
{
  if (stream)
    AddStream(m_record.streams, stream->ToStreamDetailAudio());
}

void Item::addSubtitleStream(const xbmc::SubtitleStreamDetail* stream)
{
  if (stream)
    AddStream(m_record.streams, stream->ToStreamDetailSubtitle());
}

Movie* Item::getMovie()
{
  TypeMetadata<KODI::LIBRARIES::MovieMetadata>("getMovie");
  return new Movie(this);
}

TvShow* Item::getTvShow()
{
  TypeMetadata<KODI::LIBRARIES::TvShowMetadata>("getTvShow");
  return new TvShow(this);
}

Episode* Item::getEpisode()
{
  TypeMetadata<KODI::LIBRARIES::EpisodeMetadata>("getEpisode");
  return new Episode(this);
}

MusicVideo* Item::getMusicVideo()
{
  TypeMetadata<KODI::LIBRARIES::MusicVideoMetadata>("getMusicVideo");
  return new MusicVideo(this);
}

Album* Item::getAlbum()
{
  TypeMetadata<KODI::LIBRARIES::AlbumMetadata>("getAlbum");
  return new Album(this);
}

Song* Item::getSong()
{
  TypeMetadata<KODI::LIBRARIES::SongMetadata>("getSong");
  return new Song(this);
}

Person* Item::getPerson()
{
  TypeMetadata<KODI::LIBRARIES::PersonMetadata>("getPerson");
  return new Person(this);
}

KODI::LIBRARIES::CLibraryRecord Item::ToRecord(const std::string& backendId) const
{
  KODI::LIBRARIES::CLibraryRecord record{m_record};
  record.reference.backend = backendId;
  // The nodes it links to are the backend's too
  for (KODI::LIBRARIES::Link& link : record.links)
    link.to.backend = backendId;
  return record;
}

std::shared_ptr<CFileItem> Item::ToFileItem(const std::string& backendId) const
{
  return KODI::LIBRARIES::ToFileItem(ToRecord(backendId));
}

std::vector<std::shared_ptr<CFileItem>> Item::VariantsToFileItems(
    const std::string& backendId) const
{
  std::vector<std::shared_ptr<CFileItem>> variants;
  for (const auto& variant : m_variants)
  {
    variants.push_back(variant->ToFileItem(backendId));
    KODI::LIBRARIES::SetVariantOf(*variants.back(), m_record.reference.id);
  }
  return variants;
}

ListRequest::ListRequest(const KODI::LIBRARIES::ListRequest& request, std::string backendId)
  : m_request(request),
    m_backendId(std::move(backendId))
{
  if (request.query)
    request.query->SaveAsJson(m_query);
  m_request.query = nullptr;
}

ListRequest::~ListRequest() = default;

std::vector<String> ListRequest::getDetails() const
{
  return NamesOf(m_request.details);
}

bool ListRequest::isDetailsOnly() const
{
  return m_request.detailsOnly;
}

String ListRequest::getKind() const
{
  return KODI::LIBRARIES::CMediaPath::NameOfKind(m_request.kind);
}

String ListRequest::getRelation() const
{
  if (!m_request.relation)
    return {};
  return m_request.relation->owned ? "extra" : "related";
}

String ListRequest::getRelatedType() const
{
  return m_request.relation ? m_request.relation->type : String{};
}

String ListRequest::getRole() const
{
  return m_request.kind.facet == KODI::LIBRARIES::Facet::PERSON ? m_request.kind.subtype : "";
}

String ListRequest::getLabelType() const
{
  return m_request.kind.facet == KODI::LIBRARIES::Facet::VARIANT ? m_request.kind.subtype : "";
}

String ListRequest::getCategoryType() const
{
  return m_request.kind.facet == KODI::LIBRARIES::Facet::CATEGORY ? m_request.kind.subtype : "";
}

String ListRequest::getMediaType() const
{
  return KODI::MEDIA::NameOf(m_request.of);
}

Reference* ListRequest::getParent() const
{
  if (!m_request.parent)
    return nullptr;
  const KODI::LIBRARIES::Kind& kind{m_request.parent->kind};
  const KODI::MEDIA::ItemReference& reference{m_request.parent->reference};
  // A category value merged from several backends is named by its text, not by an id of this one
  const bool merged{kind.facet == KODI::LIBRARIES::Facet::CATEGORY && reference.backend.empty()};
  auto* parent{new Reference(KODI::LIBRARIES::CMediaPath::NameOfKind(kind),
                             merged ? String{} : reference.id, kind.subtype)};
  if (merged)
    parent->SetMergedValue(reference.id, m_request.parent->externalIds);
  return parent;
}

String ListRequest::getQuery() const
{
  return m_query;
}

Sort* ListRequest::getSort() const
{
  return new Sort(SortUtils::SortMethodToString(m_request.sorting.sortBy),
                  m_request.sorting.sortOrder == SortOrder::DESCENDING);
}

int ListRequest::getStart() const
{
  return m_request.sorting.limitStart;
}

int ListRequest::getEnd() const
{
  return m_request.sorting.limitEnd;
}

bool ListRequest::isCancelled() const
{
  return m_cancelled;
}

void ListRequest::addItem(const Item* item)
{
  if (m_request.relation)
    throw WrongTypeException("ListRequest.addItem() in a listing of %s; use addRelated()",
                             m_request.relation->owned ? "extras" : "related items");
  if (KODI::LIBRARIES::ListsCredits(m_request))
    throw WrongTypeException("ListRequest.addItem() in a listing between people and items; use "
                             "addCredited()");
  if (!item)
    return;
  m_items.push_back(item->ToFileItem(m_backendId));
  // Listed after their item, in its place where the listing asks for them
  if (m_request.details.contains(KODI::LIBRARIES::Detail::VARIANTS))
  {
    for (auto& variant : item->VariantsToFileItems(m_backendId))
      m_items.push_back(std::move(variant));
  }
}

void ListRequest::addRelated(const Item* item, const String& relatedType, int position)
{
  if (!m_request.relation)
    throw WrongTypeException("ListRequest.addRelated() in a listing of %s; use addItem()",
                             KODI::LIBRARIES::CMediaPath::NameOfKind(m_request.kind).c_str());
  if (!item || !m_request.parent)
    return;
  KODI::LIBRARIES::CLibraryRecord record{item->ToRecord(m_backendId)};
  KODI::LIBRARIES::Link link;
  link.kind = KODI::LIBRARIES::LinkKind::RELATED;
  link.to = m_request.parent->reference;
  link.subtype = relatedType;
  link.position = position;
  record.links.push_back(std::move(link));
  m_items.push_back(KODI::LIBRARIES::ToFileItem(record));
}

void ListRequest::addCredited(const Item* item,
                              const String& role,
                              const String& label,
                              int position)
{
  if (!KODI::LIBRARIES::ListsCredits(m_request))
    throw WrongTypeException("ListRequest.addCredited() in a listing of %s; use addItem()",
                             KODI::LIBRARIES::CMediaPath::NameOfKind(m_request.kind).c_str());
  if (!item)
    return;
  const std::string requested{KODI::LIBRARIES::RequestedRoleOf(m_request)};
  if (role.empty() || (!requested.empty() && !StringUtils::EqualsNoCase(role, requested)))
  {
    CLog::Log(LOGDEBUG,
              "kodilibrary: {} credited a node as {} in a listing of the role {}, left out",
              m_backendId, role, requested);
    return;
  }
  m_items.push_back(item->ToFileItem(m_backendId));
  KODI::LIBRARIES::SetCredit(*m_items.back(), {role, label, position});
}

void ListRequest::addCategory(const Category* category)
{
  if (!category)
    return;
  const KODI::LIBRARIES::Category& value{category->Get()};
  if (m_request.kind.facet != KODI::LIBRARIES::Facet::CATEGORY ||
      value.type != m_request.kind.subtype || value.value.empty())
  {
    CLog::Log(LOGDEBUG, "kodilibrary: {} gave the {} \"{}\" for a listing of {}, left out",
              m_backendId, value.type, value.value,
              KODI::LIBRARIES::CMediaPath::NameOfKind(m_request.kind));
    return;
  }
  auto item{std::make_shared<CFileItem>(value.value)};
  // A value is asked for by the backend's id, or by its text if it has none
  KODI::MEDIA::SetReference(
      *item, {m_backendId, KODI::MEDIA::TYPE::NONE, value.id.empty() ? value.value : value.id});
  KODI::MEDIA::SetExternalIds(*item, value.externalIds);
  for (const auto& [type, url] : value.art)
    item->SetArt(type, url);
  if (const std::optional<int> total{category->GetTotal()})
    KODI::LIBRARIES::SetTotal(*item, *total);
  m_items.push_back(std::move(item));
}

void ListRequest::setTotal(int total)
{
  if (total >= 0)
    m_total = total;
}

void ListRequest::refuse()
{
  m_refused = true;
  m_items.clear();
  m_total.reset();
}

void ListRequest::Finish(Result result)
{
  m_result = result == Result::ANSWERED && m_refused ? Result::REFUSED : result;
  m_finished.Set();
}

std::optional<ListRequest::Result> ListRequest::Wait(std::chrono::milliseconds timeout)
{
  if (!m_finished.Wait(timeout))
    return std::nullopt;
  return m_result;
}

ItemRequest::ItemRequest(const KODI::MEDIA::ItemReference& reference,
                         std::string backendId,
                         std::set<KODI::LIBRARIES::Detail> details)
  : m_reference(reference),
    m_backendId(std::move(backendId)),
    m_details(std::move(details))
{
}

ItemRequest::~ItemRequest() = default;

std::vector<String> ItemRequest::getDetails() const
{
  return NamesOf(m_details);
}

Reference* ItemRequest::getReference() const
{
  return new Reference(KODI::MEDIA::NameOf(m_reference.type), m_reference.id);
}

void ItemRequest::setItem(const Item* item)
{
  m_item = item ? item->ToFileItem(m_backendId) : nullptr;
}

void ItemRequest::Finish(bool answered)
{
  m_answered = answered;
  m_finished.Set();
}

std::optional<bool> ItemRequest::Wait(std::chrono::milliseconds timeout)
{
  if (!m_finished.Wait(timeout))
    return std::nullopt;
  return m_answered;
}

SourceRequest::SourceRequest(const KODI::MEDIA::ItemReference& reference, String sourceId)
  : m_reference(reference),
    m_sourceId(std::move(sourceId))
{
}

SourceRequest::~SourceRequest() = default;

Reference* SourceRequest::getReference() const
{
  return new Reference(KODI::MEDIA::NameOf(m_reference.type), m_reference.id);
}

void SourceRequest::addPlaybackOption(const PlaybackOption* option)
{
  if (option)
    m_options.push_back(option->Get());
}

void SourceRequest::Finish(bool answered)
{
  m_answered = answered;
  m_finished.Set();
}

std::optional<bool> SourceRequest::Wait(std::chrono::milliseconds timeout)
{
  if (!m_finished.Wait(timeout))
    return std::nullopt;
  return m_answered;
}

AccessRequest::AccessRequest() = default;

AccessRequest::~AccessRequest() = default;

void AccessRequest::setBaseUrl(const String& url)
{
  m_access.baseUrl = url;
}

void AccessRequest::setQuery(const Properties& query)
{
  m_access.query.clear();
  for (const auto& [name, value] : query)
    m_access.query.emplace(name, value);
}

void AccessRequest::setHeaders(const Properties& headers)
{
  m_access.headers.clear();
  for (const auto& [name, value] : headers)
    m_access.headers.emplace(name, value);
}

void AccessRequest::Finish(bool answered)
{
  m_answered = answered;
  m_finished.Set();
}

std::optional<bool> AccessRequest::Wait(std::chrono::milliseconds timeout)
{
  if (!m_finished.Wait(timeout))
    return std::nullopt;
  return m_answered;
}

std::optional<KODI::LIBRARIES::Access> AccessRequest::GetAccess() const
{
  if (m_access.baseUrl.empty())
    return std::nullopt;
  return m_access;
}

Backend::Backend() = default;

Backend::~Backend()
{
  deallocating();
  Disconnect();
}

void Backend::list(ListRequest* request)
{
  request->refuse();
}

void Backend::getItem(ItemRequest* request)
{
  throw UnimplementedException("Backend", "getItem");
}

void Backend::resolveSource(SourceRequest* request)
{
}

void Backend::describeAccess(AccessRequest* request)
{
}

void Backend::update(Reference* reference, ItemChanges* changes)
{
  throw UnimplementedException("Backend", "update");
}

void Backend::refresh(Reference* reference)
{
  throw UnimplementedException("Backend", "refresh");
}

void Backend::remove(Reference* reference)
{
  throw UnimplementedException("Backend", "remove");
}

void Backend::listArtTypes(ArtTypesRequest* request)
{
}

void Backend::listArt(ArtRequest* request)
{
}

void Backend::serve()
{
  if (!m_monitor)
  {
    // receives the script's abort request; AddonClass() takes the thread's hook from there
    if (languageHook)
      LanguageHook::SetLanguageHook(languageHook);
    m_monitor = new xbmc::Monitor();
  }
  while (!m_monitor->abortRequested())
  {
    {
      DelayedCallGuard guard(languageHook);
      m_wake.Wait(100ms);
    }
    if (languageHook)
      languageHook->MakePendingCalls();
  }
  Disconnect();
}

bool Backend::Register(const String& instanceId)
{
  const String addonId{languageHook ? languageHook->GetAddonId() : String{}};
  if (addonId.empty())
    return false;

  auto connection{std::make_shared<CBackendConnection>(this)};
  if (!CServiceBroker::GetLibraryManager().ConnectAddonBackend(addonId, instanceId, connection))
    return false;
  Disconnect();
  m_connection = std::move(connection);
  m_addonId = addonId;
  m_backendId = addonId + "/" + instanceId;
  return true;
}

namespace
{
std::vector<KODI::MEDIA::ItemReference> ReferencesOf(const std::string& backendId,
                                                     const std::vector<Reference*>& references)
{
  std::vector<KODI::MEDIA::ItemReference> converted;
  for (const Reference* reference : references)
  {
    if (reference)
      converted.push_back(
          {backendId, KODI::MEDIA::MediaType::Of(reference->getType()), reference->getId()});
  }
  return converted;
}

//! The aspects named as capabilities are; names Kodi doesn't know are left out
std::set<KODI::MEDIA::Capability> AspectsOf(const std::vector<String>& names)
{
  std::set<KODI::MEDIA::Capability> aspects;
  for (const String& name : names)
  {
    if (const auto aspect{KODI::MEDIA::CapabilityFromName(name)})
    {
      aspects.insert(*aspect);
      // "progress" covers the resume point
      if (*aspect == KODI::MEDIA::Capability::PROGRESS)
        aspects.insert(KODI::MEDIA::Capability::RESUME);
    }
  }
  return aspects;
}
} // namespace

void Backend::notifyChanged(const std::vector<Reference*>& references,
                            const std::vector<String>& aspects)
{
  if (!m_backendId.empty())
    CServiceBroker::GetLibraryManager().Changes().ItemsChanged(
        m_backendId, ReferencesOf(m_backendId, references), AspectsOf(aspects));
}

void Backend::notifyAdded(const std::vector<Reference*>& references)
{
  if (!m_backendId.empty())
    CServiceBroker::GetLibraryManager().Changes().ItemsAdded(m_backendId,
                                                             ReferencesOf(m_backendId, references));
}

void Backend::notifyRemoved(const std::vector<Reference*>& references)
{
  if (!m_backendId.empty())
    CServiceBroker::GetLibraryManager().Changes().ItemsRemoved(
        m_backendId, ReferencesOf(m_backendId, references));
}

void Backend::notifyReplaced(const std::vector<Tuple<Reference*, Reference*>>& replacements)
{
  std::vector<std::pair<KODI::MEDIA::ItemReference, KODI::MEDIA::ItemReference>> converted;
  for (const auto& replacement : replacements)
  {
    if (replacement.GetNumValuesSet() != 2)
      throw WrongTypeException(
          "Backend.notifyReplaced(): pass pairs of the old reference and the new one");
    const std::vector<KODI::MEDIA::ItemReference> pair{
        ReferencesOf(m_backendId, {replacement.first(), replacement.second()})};
    if (pair.size() == 2)
      converted.emplace_back(pair[0], pair[1]);
  }
  if (!m_backendId.empty())
    CServiceBroker::GetLibraryManager().Changes().ItemsReplaced(m_backendId, converted);
}

void Backend::notifyContentChanged(const String& contentType)
{
  if (!m_backendId.empty())
    CServiceBroker::GetLibraryManager().Changes().ContentChanged(m_backendId, contentType);
}

void Backend::notifyAccessChanged()
{
  if (!m_backendId.empty())
    CServiceBroker::GetLibraryManager().ForgetAccess(m_backendId);
}

void Backend::notifyState(bool online)
{
  if (m_connection)
    CServiceBroker::GetLibraryManager().SetAddonBackendOnline(m_addonId, *m_connection, online);
}

bool Backend::Queue(Callback* call)
{
  // Without a handler the call would run on Kodi's thread
  if (!hasHandler())
  {
    AddonClass::Ref<Callback> discard(call);
    return false;
  }
  invokeCallback(call);
  m_wake.Set();
  return true;
}

void Backend::CallList(ListRequest* request)
{
  if (request->isCancelled())
  {
    request->Finish(ListRequest::Result::FAILED);
    return;
  }
  try
  {
    list(request);
    request->Finish(ListRequest::Result::ANSWERED);
  }
  catch (const XbmcCommons::Exception& e)
  {
    e.LogThrowMessage();
    request->Finish(ListRequest::Result::FAILED);
  }
  catch (...)
  {
    CLog::Log(LOGERROR, "Library backend {} failed to list", m_addonId);
    request->Finish(ListRequest::Result::FAILED);
  }
}

void Backend::CallGetItem(ItemRequest* request)
{
  try
  {
    getItem(request);
    request->Finish(true);
  }
  catch (const XbmcCommons::Exception& e)
  {
    e.LogThrowMessage();
    request->Finish(false);
  }
  catch (...)
  {
    CLog::Log(LOGERROR, "Library backend {} failed to give an item", m_addonId);
    request->Finish(false);
  }
}

void Backend::CallDescribeAccess(AccessRequest* request)
{
  try
  {
    describeAccess(request);
    request->Finish(true);
  }
  catch (const XbmcCommons::Exception& e)
  {
    e.LogThrowMessage();
    request->Finish(false);
  }
  catch (...)
  {
    CLog::Log(LOGERROR, "Library backend {} failed to describe its access", m_addonId);
    request->Finish(false);
  }
}

void Backend::CallResolveSource(SourceRequest* request)
{
  try
  {
    resolveSource(request);
    request->Finish(true);
  }
  catch (const XbmcCommons::Exception& e)
  {
    e.LogThrowMessage();
    request->Finish(false);
  }
  catch (...)
  {
    CLog::Log(LOGERROR, "Library backend {} failed to resolve a source", m_addonId);
    request->Finish(false);
  }
}

void Backend::CallUpdate(UpdateCall* call)
{
  try
  {
    update(call->reference, call->changes);
    call->Finish(true);
  }
  catch (const XbmcCommons::Exception& e)
  {
    e.LogThrowMessage();
    call->Finish(false);
  }
  catch (...)
  {
    CLog::Log(LOGERROR, "Library backend {} failed to store a change", m_addonId);
    call->Finish(false);
  }
}

void Backend::CallListArtTypes(ArtTypesRequest* request)
{
  try
  {
    listArtTypes(request);
    request->Finish(true);
  }
  catch (const XbmcCommons::Exception& e)
  {
    e.LogThrowMessage();
    request->Finish(false);
  }
  catch (...)
  {
    CLog::Log(LOGERROR, "Library backend {} failed to name art types", m_addonId);
    request->Finish(false);
  }
}

void Backend::CallListArt(ArtRequest* request)
{
  try
  {
    listArt(request);
    request->Finish(true);
  }
  catch (const XbmcCommons::Exception& e)
  {
    e.LogThrowMessage();
    request->Finish(false);
  }
  catch (...)
  {
    CLog::Log(LOGERROR, "Library backend {} failed to offer art", m_addonId);
    request->Finish(false);
  }
}

void Backend::CallItem(ItemCall* call)
{
  try
  {
    if (call->action == ItemCall::Action::REFRESH)
      refresh(call->reference);
    else
      remove(call->reference);
    call->Finish(true);
  }
  catch (const XbmcCommons::Exception& e)
  {
    e.LogThrowMessage();
    call->Finish(false);
  }
  catch (...)
  {
    CLog::Log(LOGERROR, "Library backend {} failed to refresh or remove an item", m_addonId);
    call->Finish(false);
  }
}

void Backend::Disconnect()
{
  if (!m_connection)
    return;
  m_connection->Detach();
  CServiceBroker::GetLibraryManager().DisconnectAddonBackend(m_addonId, *m_connection);
  m_connection.reset();
}

} // namespace kodilibrary
} // namespace XBMCAddon

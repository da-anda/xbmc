/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "LibraryRecord.h"

#include "FileItem.h"
#include "ServiceBroker.h"
#include "library/AddonBackend.h"
#include "library/LibraryNode.h"
#include "library/LibraryRelated.h"
#include "library/LibraryTotals.h"
#include "music/AudioType.h"
#include "music/tags/MusicInfoTag.h"
#include "settings/AdvancedSettings.h"
#include "settings/SettingsComponent.h"
#include "utils/StringUtils.h"
#include "utils/Variant.h"
#include "video/VideoDatabase.h"
#include "video/VideoInfoTag.h"

#include <algorithm>
#include <utility>

namespace KODI::LIBRARIES
{
namespace
{
using enum MEDIA::TYPE;

constexpr char PROPERTY_CONTENT_RATINGS[] = "library.contentratings";

bool IsMusic(MEDIA::TYPE type)
{
  return type == ARTIST || type == ALBUM || type == SONG;
}

//! As the backend gave it: "1999", "1999-05" or "1999-05-17"
std::string ToString(const RecordDate& date)
{
  switch (date.precision)
  {
    case RecordDate::Precision::YEAR:
      return std::to_string(date.value.GetYear());
    case RecordDate::Precision::MONTH:
      return StringUtils::Format("{:04}-{:02}", date.value.GetYear(), date.value.GetMonth());
    default:
      return date.value.GetAsDBDate();
  }
}

bool IsFullDate(const RecordDate& date)
{
  return date.precision >= RecordDate::Precision::DAY;
}

std::vector<std::string> NamesInRole(const CLibraryRecord& record, std::string_view role)
{
  std::vector<std::string> names;
  for (const Link& link : record.links)
  {
    if (link.kind == LinkKind::PERSON && link.subtype == role && !link.title.empty())
      names.push_back(link.title);
  }
  return names;
}

const std::string& MusicSeparator()
{
  return CServiceBroker::GetSettingsComponent()->GetAdvancedSettings()->m_musicItemSeparator;
}

//! The default content rating, else the first; nullptr if there is none
const ContentRating* ShownContentRating(const std::vector<ContentRating>& ratings)
{
  if (ratings.empty())
    return nullptr;
  const auto it{std::ranges::find_if(ratings, &ContentRating::isDefault)};
  return it != ratings.end() ? &*it : &ratings.front();
}

void SetContentRatings(CFileItem& item, const std::vector<ContentRating>& ratings)
{
  CVariant property{CVariant::VariantTypeArray};
  for (const ContentRating& rating : ratings)
  {
    if (rating.value.empty())
      continue;
    CVariant entry{CVariant::VariantTypeObject};
    entry["value"] = rating.value;
    if (!rating.system.empty())
      entry["system"] = rating.system;
    if (!rating.region.empty())
      entry["region"] = rating.region;
    if (rating.isDefault)
      entry["default"] = true;
    property.push_back(entry);
  }
  if (!property.empty())
    item.SetProperty(PROPERTY_CONTENT_RATINGS, property);
}

std::vector<std::string> ValuesOfType(const Categories& categories, std::string_view type)
{
  std::vector<std::string> values;
  for (const Category& category : categories)
  {
    if (category.type == type && !category.value.empty())
      values.push_back(category.value);
  }
  return values;
}

void FillVideoTypeMetadata(CVideoInfoTag& tag, const TypeMetadata& metadata)
{
  if (const auto* movie{std::get_if<MovieMetadata>(&metadata)})
  {
    tag.SetTagLine(movie->tagline);
    tag.SetPlotOutline(movie->outline);
    tag.m_iTop250 = movie->top250;
    tag.SetTrailer(movie->trailer);
  }
  else if (const auto* show{std::get_if<TvShowMetadata>(&metadata)})
  {
    tag.SetTagLine(show->tagline);
    tag.SetStatus(show->status);
  }
  else if (const auto* episode{std::get_if<EpisodeMetadata>(&metadata)})
  {
    tag.m_iSpecialSortSeason = episode->airsBeforeSeason;
    tag.m_iSpecialSortEpisode = episode->airsBeforeEpisode;
    tag.SetProductionCode(episode->productionCode);
  }
  else if (const auto* musicVideo{std::get_if<MusicVideoMetadata>(&metadata)})
  {
    tag.SetAlbum(musicVideo->album);
    tag.m_iTrack = musicVideo->track;
  }
}

void FillVideoTag(CVideoInfoTag& tag, const CLibraryRecord& record)
{
  const MEDIA::TYPE type{record.reference.type};
  const CommonMetadata& common{record.common};
  tag.SetMediaType(type);
  tag.SetTitle(common.title);
  tag.SetSortTitle(common.sortTitle);
  tag.SetOriginalTitle(common.originalTitle);
  tag.SetPlot(common.description);
  if (common.began)
  {
    tag.SetYear(common.began->value.GetYear());
    if (IsFullDate(*common.began))
    {
      if (type == EPISODE)
        tag.m_firstAired = common.began->value;
      else
        tag.SetPremiered(common.began->value);
    }
  }
  if (common.added)
    tag.m_dateAdded = common.added->value;
  if (common.duration > 0)
    tag.SetDuration(common.duration);
  for (const auto& [source, rating] : common.ratings)
    tag.SetRating(rating.value, rating.votes, source, rating.isDefault);
  if (common.userRating > 0)
    tag.SetUserrating(common.userRating);
  if (const ContentRating* contentRating{ShownContentRating(common.contentRatings)})
    tag.SetMPAARating(contentRating->value);
  tag.SetTags(record.tags);

  if (!record.externalIds.empty())
  {
    tag.SetUniqueIDs(record.externalIds);
    const auto& [defaultType, defaultId]{*record.externalIds.begin()};
    tag.SetUniqueID(defaultId, defaultType, true);
  }

  for (const Link& link : record.links)
  {
    if (link.kind == LinkKind::PERSON && link.subtype == "actor" && !link.title.empty())
    {
      SActorInfo actor;
      actor.strName = link.title;
      actor.strRole = link.label;
      actor.thumb = link.thumb;
      actor.order = link.position;
      tag.m_cast.push_back(std::move(actor));
    }
    else if (link.kind == LinkKind::CHILD)
    {
      if (link.to.type == TV_SHOW && !link.title.empty())
        tag.SetShowTitle(link.title);
      else if (link.to.type == VIDEO_COLLECTION && !link.title.empty())
        tag.SetSet(link.title);
      // The position below its holder: an episode's number in its season, a season's number
      if (type == EPISODE && (link.to.type == SEASON || link.to.type == TV_SHOW))
      {
        if (link.position >= 0)
          tag.m_iEpisode = link.position;
        if (link.group >= 0)
          tag.m_iSeason = link.group;
      }
      else if (type == SEASON && link.to.type == TV_SHOW && link.position >= 0)
        tag.m_iSeason = link.position;
    }
  }
  if (const std::vector<std::string> directors{NamesInRole(record, "director")}; !directors.empty())
    tag.SetDirector(directors);
  if (const std::vector<std::string> writers{NamesInRole(record, "writer")}; !writers.empty())
    tag.SetWritingCredits(writers);
  if (const std::vector<std::string> artists{NamesInRole(record, "artist")}; !artists.empty())
    tag.SetArtist(artists);

  if (record.progress)
  {
    tag.SetPlayCount(record.progress->finishCount);
    if (record.progress->lastUsed)
      tag.m_lastPlayed = *record.progress->lastUsed;
    if (record.progress->position > 0.0)
      tag.SetResumePoint(record.progress->position, record.progress->length, "");
  }
  if (record.streams.HasItems())
    tag.m_streamDetails = record.streams;
  FillVideoTypeMetadata(tag, record.typeMetadata);

  // The details the record brings, which Kodi then doesn't ask for again
  if (!common.ratings.empty())
    tag.m_parsedDetails |= VideoDbDetailsRating;
  if (!record.tags.empty())
    tag.m_parsedDetails |= VideoDbDetailsTag;
  if (!record.externalIds.empty())
    tag.m_parsedDetails |= VideoDbDetailsUniqueID;
  if (!tag.m_cast.empty())
    tag.m_parsedDetails |= VideoDbDetailsCast;
}

void FillMusicTag(MUSIC_INFO::CMusicInfoTag& tag, const CLibraryRecord& record)
{
  const MEDIA::TYPE type{record.reference.type};
  const CommonMetadata& common{record.common};
  tag.SetType(type);
  if (type == ARTIST)
    tag.SetArtist(common.title);
  else
    tag.SetTitle(common.title);
  if (type == ALBUM)
    tag.SetAlbum(common.title);
  if (common.began)
  {
    tag.SetYear(common.began->value.GetYear());
    if (IsFullDate(*common.began))
      tag.SetReleaseDate(common.began->value.GetAsDBDate());
  }
  if (common.added)
    tag.SetDateAdded(common.added->value);
  if (common.duration > 0)
    tag.SetDuration(common.duration);
  for (const auto& [source, rating] : common.ratings)
  {
    if (rating.isDefault || common.ratings.size() == 1)
    {
      tag.SetRating(rating.value);
      tag.SetVotes(rating.votes);
    }
  }
  if (common.userRating > 0)
    tag.SetUserrating(common.userRating);

  // An album's artists are its album artists
  std::vector<std::string> albumArtists{NamesInRole(record, "albumartist")};
  std::vector<std::string> artists{NamesInRole(record, "artist")};
  if (artists.empty())
    artists = albumArtists;
  if (!artists.empty())
    tag.SetArtist(artists);
  if (!albumArtists.empty())
    tag.SetAlbumArtist(albumArtists);
  for (const Link& link : record.links)
  {
    if (link.kind == LinkKind::PERSON && link.subtype != "artist" &&
        link.subtype != "albumartist" && !link.title.empty())
      tag.AddArtistRole(link.subtype, link.title);
    else if (link.kind == LinkKind::CHILD && link.to.type == ALBUM)
    {
      if (!link.title.empty())
        tag.SetAlbum(link.title);
      if (link.position >= 0)
        tag.SetTrackNumber(link.position);
      if (link.group >= 0)
        tag.SetDiscNumber(link.group);
    }
  }

  if (const auto id{record.externalIds.find("musicbrainz")}; id != record.externalIds.end())
  {
    if (type == SONG)
      tag.SetMusicBrainzTrackID(id->second);
    else if (type == ALBUM)
      tag.SetMusicBrainzAlbumID(id->second);
    else if (type == ARTIST)
      tag.SetMusicBrainzArtistID({id->second});
  }
  if (const auto id{record.externalIds.find("musicbrainzreleasegroup")};
      id != record.externalIds.end() && type == ALBUM)
    tag.SetMusicBrainzReleaseGroupID(id->second);

  if (record.progress)
  {
    tag.SetPlayCount(record.progress->finishCount);
    if (record.progress->lastUsed)
      tag.SetLastPlayed(*record.progress->lastUsed);
  }

  if (const auto* album{record.TypeMetadataAs<AlbumMetadata>()})
  {
    tag.SetAlbumReleaseType(AudioType::FromString(album->albumType));
    tag.SetCompilation(album->compilation);
    tag.SetBoxset(album->boxSet);
    if (album->originalRelease)
      tag.SetOriginalDate(ToString(*album->originalRelease));
  }
  else if (const auto* song{record.TypeMetadataAs<SongMetadata>()})
  {
    tag.SetLyrics(song->lyrics);
    tag.SetBPM(song->bpm);
    tag.SetComment(song->comment);
  }
}

//! The values of a category type as "<prefix>_<name>", joined, and as "<prefix>_<name>_array"
void SetCategoryProperty(CFileItem& item,
                         const CLibraryRecord& record,
                         std::string_view type,
                         const std::string& name,
                         bool withArray = true)
{
  const std::vector<std::string> values{ValuesOfType(record.categories, type)};
  if (values.empty())
    return;
  item.SetProperty(name, StringUtils::Join(values, MusicSeparator()));
  if (withArray)
    item.SetProperty(name + "_array", values);
}

//! As the music database sets them for its artists and albums, which the music info dialogs read
void SetMusicProperties(CFileItem& item, const CLibraryRecord& record)
{
  const CommonMetadata& common{record.common};
  if (record.reference.type == ALBUM)
  {
    if (!common.description.empty())
      item.SetProperty("album_description", common.description);
    if (const auto* album{record.TypeMetadataAs<AlbumMetadata>()};
        album && !album->albumType.empty())
      item.SetProperty("album_type", album->albumType);
    SetCategoryProperty(item, record, CATEGORY::GENRE, "album_genre");
    SetCategoryProperty(item, record, CATEGORY::MOOD, "album_mood");
    SetCategoryProperty(item, record, CATEGORY::STYLE, "album_style");
    SetCategoryProperty(item, record, CATEGORY::THEME, "album_theme");
    SetCategoryProperty(item, record, CATEGORY::RECORD_LABEL, "album_label", false);
    const MUSIC_INFO::CMusicInfoTag& tag{*item.GetMusicInfoTag()};
    if (tag.GetRating() > 0)
      item.SetProperty("album_rating", StringUtils::FormatNumber(tag.GetRating()));
    if (tag.GetUserrating() > 0)
      item.SetProperty("album_userrating", tag.GetUserrating());
    if (tag.GetVotes() > 0)
      item.SetProperty("album_votes", tag.GetVotes());
    return;
  }
  if (!record.HasTypeMetadata<PersonMetadata>())
    return;
  SetCategoryProperty(item, record, CATEGORY::GENRE, "artist_genre");
  SetCategoryProperty(item, record, CATEGORY::MOOD, "artist_mood");
  SetCategoryProperty(item, record, CATEGORY::STYLE, "artist_style");
  const auto* person{record.TypeMetadataAs<PersonMetadata>()};
  // Groups, orchestras and the like are formed and disbanded; people born and died
  const bool group{person && !person->kind.empty() && person->kind != "person" &&
                   person->kind != "character"};
  const auto setDate{[&item](const char* name, const std::optional<RecordDate>& date)
                     {
                       if (date)
                         item.SetProperty(name, ToString(*date));
                     }};
  if (!common.description.empty())
    item.SetProperty("artist_description", common.description);
  if (!common.sortTitle.empty())
    item.SetProperty("artist_sortname", common.sortTitle);
  setDate(group ? "artist_formed" : "artist_born", common.began);
  setDate(group ? "artist_disbanded" : "artist_died", common.ended);
  if (!person)
    return;
  if (!person->gender.empty())
    item.SetProperty("artist_gender", person->gender);
  if (!person->kind.empty())
    item.SetProperty("artist_type", person->kind);
  if (!person->disambiguation.empty())
    item.SetProperty("artist_disambiguation", person->disambiguation);
  if (!person->instruments.empty())
    item.SetProperty("artist_instrument", StringUtils::Join(person->instruments, MusicSeparator()));
}

void SetHints(CFileItem& item, const CLibraryRecord& record)
{
  for (const auto& [hint, count] : record.hasLinks)
  {
    switch (hint)
    {
      case LinkHint::VARIANT:
        SetHasVariants(item, true);
        break;
      case LinkHint::EXTRA:
        SetHasExtras(item, true);
        break;
      case LinkHint::RELATED:
        SetHasRelated(item, true);
        break;
      case LinkHint::CHILD:
        if (record.reference.type == TV_SHOW && count.total)
          item.SetProperty("TotalSeasons", *count.total);
        break;
      case LinkHint::ITEM:
        if (count.total)
        {
          const int watched{count.finished.value_or(0)};
          // A show's and a season's under the names of their episodes, any other collection's, such
          // as a movie set's, under the names local sets have
          const bool episodes{record.reference.type == TV_SHOW || record.reference.type == SEASON};
          item.SetProperty(episodes ? "TotalEpisodes" : "total", *count.total);
          item.SetProperty(episodes ? "WatchedEpisodes" : "watched", watched);
          item.SetProperty(episodes ? "UnWatchedEpisodes" : "unwatched",
                           std::max(*count.total - watched, 0));
        }
        break;
    }
  }
}
} // namespace

std::optional<RecordDate> RecordDate::FromString(std::string_view date)
{
  const std::string text{date};
  RecordDate result;
  bool valid{false};
  if (text.size() == 4 && StringUtils::IsNaturalNumber(text))
  {
    result.precision = Precision::YEAR;
    valid = result.value.SetDate(std::stoi(text), 1, 1);
  }
  else if (text.size() == 7 && text[4] == '-')
  {
    result.precision = Precision::MONTH;
    const int month{StringUtils::IsNaturalNumber(text.substr(5, 2)) ? std::stoi(text.substr(5, 2))
                                                                    : 0};
    valid = StringUtils::IsNaturalNumber(text.substr(0, 4)) && month >= 1 && month <= 12 &&
            result.value.SetDate(std::stoi(text.substr(0, 4)), month, 1);
  }
  else if (text.size() == 10)
  {
    result.precision = Precision::DAY;
    valid = result.value.SetFromDBDate(text);
  }
  else if (text.size() > 10)
  {
    result.precision = Precision::TIME;
    valid = text[10] == ' ' ? result.value.SetFromDBDateTime(text.substr(0, 19))
                            : result.value.SetFromW3CDateTime(text);
  }
  if (!valid || !result.value.IsValid())
    return std::nullopt;
  return result;
}

std::vector<ContentRating> ContentRatingsOf(const CFileItem& item)
{
  std::vector<ContentRating> ratings;
  const CVariant& property{item.GetProperty(PROPERTY_CONTENT_RATINGS)};
  for (auto it = property.begin_array(); it != property.end_array(); ++it)
  {
    ratings.push_back({(*it)["value"].asString(), (*it)["system"].asString(),
                       (*it)["region"].asString(), (*it)["default"].asBoolean()});
  }
  return ratings;
}

CLibraryRecord::CLibraryRecord(MEDIA::ItemReference reference) : reference(std::move(reference))
{
}

std::shared_ptr<CFileItem> ToFileItem(const CLibraryRecord& record)
{
  auto item{std::make_shared<CFileItem>(record.common.title)};
  const MEDIA::TYPE type{record.reference.type};
  MEDIA::SetReference(*item, record.reference);
  if (!record.externalIds.empty())
    MEDIA::SetExternalIds(*item, record.externalIds);
  std::vector<MEDIA::ItemReference> holders;
  for (const Link& link : record.links)
  {
    if (link.kind == LinkKind::CHILD)
      holders.push_back(link.to);
  }
  MEDIA::SetHolders(*item, holders);
  if (record.source)
    MEDIA::SetSource(*item, *record.source);
  if (record.capabilities)
    CAddonBackend::SetCapabilities(*item, *record.capabilities);
  if (record.total)
    SetTotal(*item, *record.total);
  SetContentRatings(*item, record.common.contentRatings);
  for (const auto& [artType, url] : record.common.art)
    item->SetArt(artType, url);

  if (IsMusic(type))
    FillMusicTag(*item->GetMusicInfoTag(), record);
  else if (type != NONE && type != CUSTOM)
  {
    FillVideoTag(*item->GetVideoInfoTag(), record);
    item->SetOverlayImage(item->GetVideoInfoTag()->GetPlayCount() > 0
                              ? CGUIListItem::ICON_OVERLAY_WATCHED
                              : CGUIListItem::ICON_OVERLAY_UNWATCHED);
  }
  else if (type == CUSTOM && record.common.began)
    item->SetDateTime(record.common.began->value);
  // After the tag: categories fill its fields
  if (!record.categories.empty())
    SetCategories(*item, record.categories);
  SetMusicProperties(*item, record);

  if (!record.labels.empty())
    SetLabels(*item, record.labels);
  if (record.isDefaultVariant)
    SetDefaultVariant(*item, true);
  if (!record.variantOf.empty())
    SetVariantOf(*item, record.variantOf);
  for (const Link& link : record.links)
  {
    if (link.kind == LinkKind::RELATED)
      SetRelatedType(*item, link.subtype, link.position);
  }
  SetHints(*item, record);
  return item;
}

} // namespace KODI::LIBRARIES

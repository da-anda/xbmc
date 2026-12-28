/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "XBDateTime.h"
#include "library/LibraryCategories.h"
#include "library/LibraryVariants.h"
#include "media/LibraryItemReference.h"
#include "media/LibraryItemSource.h"
#include "utils/Artwork.h"
#include "utils/StreamDetails.h"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

class CFileItem;

namespace KODI::LIBRARIES
{

/*!
 * \brief A date that may be partial: a year, or a year and month, for backends that know no more.
 */
struct RecordDate
{
  enum class Precision
  {
    YEAR,
    MONTH,
    DAY,
    TIME,
  };

  CDateTime value;
  Precision precision{Precision::DAY};

  /*!
   * \brief A date in W3C form, "1999", "1999-05", "1999-05-17" or a date and time such as
   * "1999-05-17T20:15:00Z" or "1999-05-17 20:15:00"; nullopt for anything else.
   */
  static std::optional<RecordDate> FromString(std::string_view date);
};

enum class LinkKind
{
  //! To a holder of the node, such as the season of an episode
  CHILD,
  VARIANT,
  //! To the node a related node or an extra is listed for
  RELATED,
  //! To a person credited on the node
  PERSON,
};

/*!
 * \brief A relation of a node to another, as the node carries it.
 */
struct Link
{
  LinkKind kind{LinkKind::CHILD};
  //! The node at the other end
  MEDIA::ItemReference to;
  //! The title and thumb of the node at the other end, if the backend has them
  std::string title;
  std::string thumb;
  //! The role of a person link ("actor", "director", ...), the related type of a related link
  std::string subtype;
  //! The character of an actor
  std::string label;
  //! The position below the node at the other end, such as the episode number; -1 for none
  int position{-1};
  //! The group of the position, such as the season of an episode or the disc of a track; -1 for
  //! none
  int group{-1};
};

//! \brief The kinds of links a node has, as the backend tells with every listing.
enum class LinkHint
{
  VARIANT,
  EXTRA,
  RELATED,
  CHILD,
  //! The items anywhere below the node, such as the episodes of a TV show
  ITEM,
};

//! \brief The number of links of a kind, and of those whose node is finished, where known.
struct LinkCount
{
  std::optional<int> total;
  std::optional<int> finished;
};

struct Rating
{
  float value{0.0f};
  int votes{0};
  bool isDefault{false};
};

/*!
 * \brief Who an item is suitable for: an age rating by a rating board ("PG-13", "FSK 12") or an
 * advisory label ("Explicit", "Clean").
 */
struct ContentRating
{
  std::string value;
  //! The rating system's id ("mpa", "fsk", "pegi", "advisory"), if the backend knows it
  std::string system;
  //! The ISO 3166-1 country it applies to, if the backend knows the country but not the system
  std::string region;
  //! The one Kodi shows when it can't pick the one of the user's region
  bool isDefault{false};
};

/*!
 * \brief What the user did with an item: how often they finished it, when they last used it, and
 * where they stand in it, as a position and the length it was taken against, in the unit of the
 * item's type (seconds for video and audio).
 */
struct Progress
{
  int finishCount{0};
  std::optional<CDateTime> lastUsed;
  double position{0.0};
  double length{0.0};
};

//! \brief The metadata every node has; empty where it doesn't apply.
struct CommonMetadata
{
  std::string title;
  std::string sortTitle;
  std::string originalTitle;
  std::string description;
  std::optional<RecordDate> began;
  std::optional<RecordDate> ended;
  std::optional<RecordDate> added;
  //! In seconds; 0 for none
  int duration{0};
  //! By source, such as "imdb"
  std::map<std::string, Rating, std::less<>> ratings;
  //! 0 for none, else 1 to 10
  int userRating{0};
  //! One per rating system
  std::vector<ContentRating> contentRatings;
  ART::Artwork art;
};

struct MovieMetadata
{
  std::string tagline;
  std::string outline;
  int top250{0};
  //! A URL to play the trailer from
  std::string trailer;
};

struct TvShowMetadata
{
  std::string tagline;
  std::string status;
};

struct EpisodeMetadata
{
  //! Of a special, the season and episode it is shown before; -1 for none
  int airsBeforeSeason{-1};
  int airsBeforeEpisode{-1};
  std::string productionCode;
};

struct MusicVideoMetadata
{
  std::string album;
  int track{-1};
};

struct AlbumMetadata
{
  //! "album" or "single"
  std::string albumType;
  bool compilation{false};
  bool boxSet{false};
  std::optional<RecordDate> originalRelease;
};

struct SongMetadata
{
  std::string lyrics;
  int bpm{0};
  std::string comment;
};

struct PersonMetadata
{
  std::string gender;
  //! "person", "group", "orchestra", "choir", "character", ...
  std::string kind;
  std::string disambiguation;
  std::vector<std::string> instruments;
};

using TypeMetadata = std::variant<std::monostate,
                                  MovieMetadata,
                                  TvShowMetadata,
                                  EpisodeMetadata,
                                  MusicVideoMetadata,
                                  AlbumMetadata,
                                  SongMetadata,
                                  PersonMetadata>;

/*!
 * \brief A node of a library as its backend answers it: what every node has, what only its type
 * has, and its links. Plain data; ToFileItem() builds the list item Kodi works with.
 */
class CLibraryRecord
{
public:
  CLibraryRecord() = default;
  explicit CLibraryRecord(MEDIA::ItemReference reference);

  /*!
   * \brief The type metadata of the record's type, created on first use; nullptr if the type has
   * none of \p T (a season, a value, a custom type).
   */
  template<typename T>
  T* TypeMetadataAs()
  {
    if (!HasTypeMetadata<T>())
      return nullptr;
    if (!std::holds_alternative<T>(typeMetadata))
      typeMetadata.emplace<T>();
    return &std::get<T>(typeMetadata);
  }
  template<typename T>
  const T* TypeMetadataAs() const
  {
    return std::get_if<T>(&typeMetadata);
  }
  //! \brief Whether the record's type has type metadata of \p T.
  template<typename T>
  bool HasTypeMetadata() const
  {
    using enum MEDIA::TYPE;
    const MEDIA::TYPE type{reference.type};
    if constexpr (std::is_same_v<T, MovieMetadata>)
      return type == MOVIE;
    else if constexpr (std::is_same_v<T, TvShowMetadata>)
      return type == TV_SHOW;
    else if constexpr (std::is_same_v<T, EpisodeMetadata>)
      return type == EPISODE;
    else if constexpr (std::is_same_v<T, MusicVideoMetadata>)
      return type == MUSIC_VIDEO;
    else if constexpr (std::is_same_v<T, AlbumMetadata>)
      return type == ALBUM;
    else if constexpr (std::is_same_v<T, SongMetadata>)
      return type == SONG;
    else if constexpr (std::is_same_v<T, PersonMetadata>)
      return type == PERSON || type == ARTIST;
    else
      return false;
  }

  MEDIA::ItemReference reference;
  MEDIA::ExternalIds externalIds;
  CommonMetadata common;
  Categories categories;
  std::vector<std::string> tags;
  //! Its holders (child links) and the people credited on it (person links); of an answer to a
  //! listing of related items, the related link to the listing's parent
  std::vector<Link> links;
  //! The variants, when they were asked for
  std::vector<CLibraryRecord> variants;
  //! Of a variant, its labels by type
  VariantLabels labels;
  //! Of a variant, whether it is the one the item plays
  bool isDefaultVariant{false};
  //! Of a variant, the id of the item that holds it; empty if not known
  std::string variantOf;
  //! The copy the backend plays, for a playable item
  std::optional<MEDIA::ItemSource> source;
  std::optional<Progress> progress;
  CStreamDetails streams;
  std::map<LinkHint, LinkCount> hasLinks;
  //! Of a value, the total of the listing it leads to
  std::optional<int> total;
  //! Of the capabilities the backend declares, those that apply; nullopt for all
  std::optional<std::vector<std::string>> capabilities;
  TypeMetadata typeMetadata;
};

/*!
 * \brief The list item of a record, with its library identity, an info tag of its media group
 * filled from the record, and the record's data without a field there as library properties.
 * Variants aren't converted; they are records of their own.
 */
std::shared_ptr<CFileItem> ToFileItem(const CLibraryRecord& record);

//! \brief The content ratings of an item, as ToFileItem() kept them.
std::vector<ContentRating> ContentRatingsOf(const CFileItem& item);

} // namespace KODI::LIBRARIES

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "AddonCallback.h"
#include "AddonString.h"
#include "Dictionary.h"
#include "InfoTagVideo.h"
#include "Monitor.h"
#include "Tuple.h"

#ifndef SWIG
#include "library/ILibraryBackend.h"
#include "library/LibraryCategories.h"
#include "library/LibraryNode.h"
#include "library/LibraryRecord.h"
#include "library/PlaybackOption.h"
#include "media/LibraryItemSource.h"
#include "threads/CriticalSection.h"
#include "threads/Event.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <set>
#include <vector>

class CFileItem;
class CFileItemList;
#endif

namespace XBMCAddon
{
namespace kodilibrary
{
#ifndef SWIG
class CBackendConnection;
class ItemCall;
class UpdateCall;
#endif

/*!
 * \brief kodilibrary.Reference(type, id): a library item of the backend, by its media type
 * ("movie", "tvshow", ...) and its id.
 */
class Reference : public AddonClass
{
public:
  Reference(const String& type, const String& id, const String& subtype = emptyString);
  ~Reference() override;

  String getType() const { return m_type; }
  String getId() const { return m_id; }
  //! Of a variant label ("variant"), its type, such as "edition"; the id is the label
  String getLabelType() const { return m_type == "variant" ? m_subtype : String{}; }
  //! Of a person as parent ("person"), the role narrowing its items, such as "director"; empty
  //! for any role
  String getRole() const { return m_type == "person" ? m_subtype : String{}; }
  //! Of a category value ("category"), its type, such as "genre"; the id is the backend's id of
  //! the value, or its text if it gave none
  String getCategoryType() const { return m_type == "category" ? m_subtype : String{}; }
  /*!
   * Of a category value merged from several backends, its text; the id is empty then. The backend
   * finds its own value by an external id of a type it knows (getExternalIds()), else by the text.
   */
  String getValue() const { return m_value; }
  //! Of a category value merged from several backends, its external ids, such as {"tmdb": "878"}
  Properties getExternalIds() const;

#ifndef SWIG
  void SetMergedValue(String value, const KODI::MEDIA::ExternalIds& externalIds);
#endif

private:
  String m_type;
  String m_id;
  String m_subtype;
  String m_value;
  KODI::MEDIA::ExternalIds m_externalIds;
};

/*!
 * \brief The order a listing asks for: a sort method name as JSON-RPC names it ("title",
 * "dateadded", ...), and its direction.
 */
class Sort : public AddonClass
{
public:
  Sort(const String& field, bool descending);
  ~Sort() override;

  String getField() const { return m_field; }
  bool isDescending() const { return m_descending; }

private:
  String m_field;
  bool m_descending;
};

/*!
 * \brief kodilibrary.ItemChanges: what changed of a library item; Kodi creates it for
 * Backend.update(). A value that didn't change isn't there (has...() is False).
 */
class ItemChanges : public AddonClass
{
public:
#ifndef SWIG
  explicit ItemChanges(KODI::LIBRARIES::ItemChanges changes);
#endif
  ~ItemChanges() override;

  bool hasPlayCount() const { return m_changes.playCount.has_value(); }
  int getPlayCount() const { return m_changes.playCount.value_or(0); }
  bool hasLastPlayed() const { return m_changes.lastPlayed.has_value(); }
  //! The date and time last played, W3C format (as InfoTagVideo.getLastPlayedAsW3C())
  String getLastPlayed() const;
  bool hasResumePoint() const { return m_changes.resume.has_value(); }
  //! The resume position in seconds; 0 clears the resume point
  double getResumePosition() const;
  //! The total time in seconds
  double getResumeTotal() const;
  bool hasUserRating() const { return m_changes.userRating.has_value(); }
  //! 0 for none, else 1 to 10
  int getUserRating() const { return m_changes.userRating.value_or(0); }
  //! The art types whose image was chosen ("poster", "fanart", ...)
  std::vector<String> getArtTypes() const;
  //! The image chosen for an art type, empty for none: one listArt() offered, or an image file
  //! (isArtFile())
  String getArt(const String& artType) const;
  /*!
   * Whether the image of an art type is an image file the user chose, by its path in Kodi's file
   * system, for an add-on whose "chooseart" capability declares upload="true". The add-on reads it
   * (xbmcvfs) and stores it itself, such as by uploading it to its server.
   */
  bool isArtFile(const String& artType) const;
  bool hasTitle() const { return m_changes.title.has_value(); }
  String getTitle() const { return m_changes.title.value_or(String{}); }
  bool hasSortTitle() const { return m_changes.sortTitle.has_value(); }
  String getSortTitle() const { return m_changes.sortTitle.value_or(String{}); }

#ifndef SWIG
private:
  KODI::LIBRARIES::ItemChanges m_changes;
#endif
};

/*!
 * \brief kodilibrary.PlaybackOption(url): one way a source can be played, as a backend gives it
 * when playback starts (SourceRequest.addPlaybackOption()).
 */
class PlaybackOption : public AddonClass
{
public:
  explicit PlaybackOption(const String& url);
  ~PlaybackOption() override;

  //! HTTP headers the URL needs, such as {"Authorization": ...}
  void setHeaders(const Properties& headers);
  /*!
   * How the server delivers the source: "directplay" (the file as it is; the default),
   * "directstream" (its streams in another container), "transcode" (its streams converted) or
   * "directpath" (the URL is the file's path as the server sees it, which Kodi reads itself by
   * path substitution if it reaches it, else Kodi tries the next option).
   */
  void setPlayMethod(const String& method);

#ifndef SWIG
  const KODI::LIBRARIES::PlaybackOption& Get() const { return m_option; }

private:
  KODI::LIBRARIES::PlaybackOption m_option;
#endif
};

/*!
 * \brief kodilibrary.Source(id, kind="file", mimeType=""): where an item is played from, by the
 * backend's own id of it. Kodi asks the backend for the URL when playback starts
 * (Backend.resolveSource()). The kind is "file", "discimage" (an ISO), "discfolder" (a DVD or
 * Blu-ray folder) or "stream"; the MIME type tells Kodi which player to use before it asks.
 */
class Source : public AddonClass
{
public:
  Source(const String& id, const String& kind = emptyString, const String& mimeType = emptyString);
  ~Source() override;

  String getId() const { return m_source.id; }
  String getKind() const { return String{KODI::MEDIA::NameOf(m_source.kind)}; }
  String getMimeType() const { return m_source.mimeType; }

#ifndef SWIG
  const KODI::MEDIA::ItemSource& Get() const { return m_source; }

private:
  KODI::MEDIA::ItemSource m_source;
#endif
};

/*!
 * \brief kodilibrary.Category(type, value): a category, such as the genre "Drama", of an item
 * (Item.addCategory()) or listed as a value (ListRequest.addCategory()). The type is one the item's
 * content type carries: "genre", "studio", "country", "recordlabel", "mood", "style", or one a type
 * add-on declares ("x-..."); the value is the text as the backend has it, never translated.
 */
class Category : public AddonClass
{
public:
  Category(const String& type, const String& value);
  ~Category() override;

  String getType() const { return m_category.type; }
  String getValue() const { return m_category.value; }
  //! The backend's id of the value, if it keeps values as items of their own; Kodi asks the
  //! backend for the value by it
  void setId(const String& id);
  //! The ids of the value in external databases, such as {"tmdb": "878"}
  void setExternalIds(const Properties& ids);
  //! Art of the value, such as {"icon": ...} for a studio's logo
  void setArt(const Properties& art);
  //! Of a listed value, the total of the listing it leads to, as Item.setTotal()
  void setTotal(int total);

#ifndef SWIG
  const KODI::LIBRARIES::Category& Get() const { return m_category; }
  std::optional<int> GetTotal() const { return m_total; }

private:
  KODI::LIBRARIES::Category m_category;
  std::optional<int> m_total;
#endif
};

/*!
 * \brief kodilibrary.PersonLink(id, name, role): someone credited on an item (Item.addPerson()),
 * by the id the backend lists them with as "person", their name, and the role as a lowercase
 * identifier: "actor", "director", "writer", "artist", "albumartist", "composer", ...
 */
class PersonLink : public AddonClass
{
public:
  PersonLink(const String& id, const String& name, const String& role);
  ~PersonLink() override;

  //! The character an actor plays
  void setCharacter(const String& character);
  //! The order in the cast, from 0
  void setOrder(int order);
  void setThumb(const String& thumb);

#ifndef SWIG
  const KODI::LIBRARIES::Link& Get() const { return m_link; }

private:
  KODI::LIBRARIES::Link m_link;
#endif
};

class Item;

/*!
 * \brief The metadata only a movie has (Item.getMovie()).
 */
class Movie : public AddonClass
{
public:
#ifndef SWIG
  explicit Movie(Item* item);
#endif
  ~Movie() override;

  void setTagline(const String& tagline);
  //! A short description
  void setOutline(const String& outline);
  void setTop250(int rank);
  //! A URL to play the trailer from, such as a plugin:// link
  void setTrailer(const String& url);

#ifndef SWIG
private:
  AddonClass::Ref<Item> m_item;
#endif
};

/*!
 * \brief The metadata only a TV show has (Item.getTvShow()).
 */
class TvShow : public AddonClass
{
public:
#ifndef SWIG
  explicit TvShow(Item* item);
#endif
  ~TvShow() override;

  void setTagline(const String& tagline);
  //! Such as "Continuing" or "Ended"
  void setStatus(const String& status);

#ifndef SWIG
private:
  AddonClass::Ref<Item> m_item;
#endif
};

/*!
 * \brief The metadata only an episode has (Item.getEpisode()).
 */
class Episode : public AddonClass
{
public:
#ifndef SWIG
  explicit Episode(Item* item);
#endif
  ~Episode() override;

  //! Of a special, the season and episode it is shown before
  void setAirsBefore(int season, int episode);
  void setProductionCode(const String& code);

#ifndef SWIG
private:
  AddonClass::Ref<Item> m_item;
#endif
};

/*!
 * \brief The metadata only a music video has (Item.getMusicVideo()).
 */
class MusicVideo : public AddonClass
{
public:
#ifndef SWIG
  explicit MusicVideo(Item* item);
#endif
  ~MusicVideo() override;

  void setAlbum(const String& album);
  void setTrack(int track);

#ifndef SWIG
private:
  AddonClass::Ref<Item> m_item;
#endif
};

/*!
 * \brief The metadata only an album has (Item.getAlbum()).
 */
class Album : public AddonClass
{
public:
#ifndef SWIG
  explicit Album(Item* item);
#endif
  ~Album() override;

  //! "album", "single", "audiobook"
  void setAlbumType(const String& albumType);
  void setCompilation(bool compilation);
  void setBoxSet(bool boxSet);
  //! The date it was first released, if this is a later release; may be partial, as Item.setBegan()
  void setOriginalRelease(const String& date);

#ifndef SWIG
private:
  AddonClass::Ref<Item> m_item;
#endif
};

/*!
 * \brief The metadata only a song has (Item.getSong()).
 */
class Song : public AddonClass
{
public:
#ifndef SWIG
  explicit Song(Item* item);
#endif
  ~Song() override;

  void setLyrics(const String& lyrics);
  void setBpm(int bpm);
  void setComment(const String& comment);

#ifndef SWIG
private:
  AddonClass::Ref<Item> m_item;
#endif
};

/*!
 * \brief The metadata only a person has (Item.getPerson()), of the type "person" or "artist".
 */
class Person : public AddonClass
{
public:
#ifndef SWIG
  explicit Person(Item* item);
#endif
  ~Person() override;

  void setGender(const String& gender);
  /*!
   * "person", "group", "orchestra", "choir", "character", ...; a person is born and dies
   * (Item.setBegan(), Item.setEnded()), anything else is formed and disbanded.
   */
  void setKind(const String& kind);
  //! What tells apart people of the same name
  void setDisambiguation(const String& disambiguation);
  void setInstruments(const std::vector<String>& instruments);

#ifndef SWIG
private:
  AddonClass::Ref<Item> m_item;
#endif
};

/*!
 * \brief kodilibrary.Item(id, type): an item a backend lists. The id is the backend's own; the
 * type a media type such as "movie", "tvshow", "season", "episode", "album" or "song", "person"
 * for anyone credited, also where people are listed, or a type of its own, named "x-...". Values,
 * such as years and roles, have no type.
 *
 * Dates are W3C dates, and may be partial where the backend knows no more: "1999", "1999-05",
 * "1999-05-17", or a date and time such as "1999-05-17T20:15:00Z".
 */
class Item : public AddonClass
{
public:
  Item(const String& id, const String& type);
  ~Item() override;

  //! The title, shown as its label; of a value, such as a year, the value as shown
  void setTitle(const String& title);
  void setSortTitle(const String& sortTitle);
  void setOriginalTitle(const String& originalTitle);
  //! The plot, review, biography or caption
  void setDescription(const String& description);
  //! When it began: premiered, first aired, released, born or formed
  void setBegan(const String& date);
  //! When it ended: a show ended, a person died, a group disbanded
  void setEnded(const String& date);
  //! When it was added to the library
  void setAdded(const String& date);
  //! In seconds
  void setDuration(int seconds);
  //! A rating by its source, such as "imdb"; once per source, the default one shown
  void setRating(const String& source, double value, int votes = 0, bool isDefault = false);
  //! 1 to 10; 0 for none
  void setUserRating(int rating);
  /*!
   * \brief Who it is suitable for, once per rating system: an age rating such as "PG-13" or an
   * advisory such as "Explicit". The rating system's id ("mpa", "fsk", "pegi", "advisory") if
   * known, else the ISO 3166-1 country it applies to, else neither; the default one is shown.
   */
  void addContentRating(const String& value,
                        const String& system = emptyString,
                        const String& region = emptyString,
                        bool isDefault = false);
  //! A dictionary of art type and URL, such as {"poster": ..., "fanart": ...}; the art of the items
  //! holding it prefixed with their type, such as {"album.thumb": ...} for a song
  void setArt(const Properties& art);
  /*!
   * Of the capabilities the add-on declares, those that apply to this item, such as
   * ["progress"] for an item that can't be rated. Without it, all apply.
   */
  void setCapabilities(const std::vector<String>& capabilities);
  /*!
   * The ids the item has in external databases, such as {"imdb": "tt0117731", "tmdb": "199"}, for
   * every type, people included: "imdb", "tmdb", "tvdb", "musicbrainz",
   * "musicbrainzreleasegroup", ... Items of several backends with the same id are the same item.
   */
  void setExternalIds(const Properties& ids);
  /*!
   * The one copy the backend plays the item from; an item without a source can't be played.
   * Copies a user tells apart are variants of the item, ways to deliver one copy are playback
   * options (SourceRequest.addPlaybackOption()).
   */
  void setSource(const Source* source);
  /*!
   * What the user did with the item: how often they finished it, when they last used it, and
   * where they stand in it, as a position and the length it was taken against, in seconds.
   */
  void setProgress(int finishCount,
                   const String& lastUsed = emptyString,
                   double currentPosition = 0.0,
                   double length = 0.0);
  /*!
   * An item holding this one, by its type and id: the season of an episode, the show of a season,
   * the set of a movie, the album of a song. The direct holder is needed, those further up, such
   * as the show of an episode, are welcome. The holder's title, if the backend has it, and the
   * position below it: the episode number with the season as group, the season number, the track
   * with the disc as group; -1 for none.
   */
  void addHolder(const String& type,
                 const String& id,
                 const String& title = emptyString,
                 int position = -1,
                 int group = -1);
  /*!
   * Whether the item has links of a kind, with every listing: "variant" (Kodi shows it as a folder
   * of them and asks for them with the detail "variants"), "extra", "related" (Kodi offers to list
   * them), "child" (its seasons, ...), "item" (the items anywhere below it, such as the episodes of
   * a show). With the number of them and of those finished, where the backend knows it; -1 for
   * not known.
   */
  void setHasLinks(const String& kind, int total = -1, int finished = -1);
  /*!
   * A variant of the item, of its type and with an id of its own, given when the detail "variants"
   * is asked for; it also means the item has variants. A variant is a complete item, but values it
   * leaves out, such as the plot or the cast, are shown from the item; its progress is always its
   * own. Kodi asks getItem() and update() for a variant by its id.
   */
  void addVariant(Item* variant);
  /*!
   * Of a variant given on its own, such as by getItem(), the id of the item that holds it. Kodi
   * then asks for the item to show its values where the variant leaves them out, and offers the
   * item's other variants. Not needed for a variant given with addVariant().
   */
  void setVariantOf(const String& itemId);
  /*!
   * The labels of a variant by type, for what its streams don't tell, such as
   * {"edition": "Director's Cut", "release": "Blu-ray Remux"}: the types its content type declares
   * (movies, TV shows, music videos and music: "edition", "release"); others are left out. Shown
   * joined as its version name.
   */
  void setLabels(const Properties& labels);
  //! Whether a variant is the one the item plays
  void setDefaultVariant(bool isDefault);
  /*!
   * Of a value, such as a person or a genre, the total of the listing it leads to: the number of
   * items of the request's media type that have it, under the request's parent, query and role,
   * such as the movies a director directed. Given when the detail "total" is asked for, and only
   * where the backend can count exactly that.
   */
  void setTotal(int total);
  /*!
   * A category of the item, once per value, such as Category("genre", "Drama"); a type the item's
   * content type doesn't carry is left out.
   */
  void addCategory(const Category* category);
  void setTags(const std::vector<String>& tags);
  //! Someone credited on the item, once per person and role
  void addPerson(const PersonLink* person);
  //! The streams of the item or a variant, given when the detail "streamdetails" is asked for
  void addVideoStream(const xbmc::VideoStreamDetail* stream);
  void addAudioStream(const xbmc::AudioStreamDetail* stream);
  void addSubtitleStream(const xbmc::SubtitleStreamDetail* stream);

  //! The metadata only its type has; raises an error for an item of another type
  Movie* getMovie();
  TvShow* getTvShow();
  Episode* getEpisode();
  MusicVideo* getMusicVideo();
  Album* getAlbum();
  Song* getSong();
  //! Of a "person" or an "artist"
  Person* getPerson();

#ifndef SWIG
  KODI::LIBRARIES::CLibraryRecord& Record() { return m_record; }
  /*!
   * \brief The type metadata of the item's type, for the views on it; throws for an item of
   * another type.
   */
  template<typename T>
  T& TypeMetadata(const char* method);
  //! \brief The record with the identity of \p backendId's item.
  KODI::LIBRARIES::CLibraryRecord ToRecord(const std::string& backendId) const;
  //! \brief The list item, marked as the library item of \p backendId it is.
  std::shared_ptr<CFileItem> ToFileItem(const std::string& backendId) const;
  //! \brief The list items of its variants, each marked as a variant of it.
  std::vector<std::shared_ptr<CFileItem>> VariantsToFileItems(const std::string& backendId) const;

private:
  KODI::LIBRARIES::CLibraryRecord m_record;
  std::vector<AddonClass::Ref<Item>> m_variants;
#endif
};

/*!
 * \brief What Kodi asks a backend to list: the children of a node (getParent()), of a kind,
 * narrowed by a query, in an order, a page of them. The backend answers with addItem() and
 * returns, or refuses the request with refuse(), e.g. for a query it can't apply completely.
 */
class ListRequest : public AddonClass
{
public:
#ifndef SWIG
  ListRequest(const KODI::LIBRARIES::ListRequest& request, std::string backendId);
#endif
  ~ListRequest() override;

  /*!
   * What is listed: a media type name, "person", "year", "role", "variant" (variant labels),
   * "category" (the values of a category type, getCategoryType()) or "tag". "extra" for extras,
   * whose answers are extras and extras folders; empty for related items, which can be of any type
   */
  String getKind() const;
  /*!
   * "extra" for the extras of the parent, "related" for its related items, each answered with
   * addRelated(); empty for a listing of the parent's children
   */
  String getRelation() const;
  //! Of a listing of extras or related items, the related type asked for, such as "trailer";
  //! empty for any
  String getRelatedType() const;
  /*!
   * For people, the role they are listed in, a lowercase identifier ("actor", "director",
   * "artist", "albumartist", "composer", ...); empty for any role. The people of music are its
   * artists, given as items of the type "person" like anyone else credited.
   */
  String getRole() const;
  /*!
   * For variant labels, their type, such as "edition", as the content type declares it. A listing
   * with a variant label as parent lists the items with variants labelled so, with only those
   * variants, as for the detail "variants".
   */
  String getLabelType() const;
  //! For categories, their type, such as "genre"; the values are given with addCategory()
  String getCategoryType() const;
  //! The media type the listed items are, or for collections are of: "movie" for movie genres
  String getMediaType() const;
  /*!
   * The node whose children are listed; None for the top level. For people, an item is the one
   * they are credited on: the album artists of an album, the cast of a movie.
   */
  Reference* getParent() const;
  /*!
   * Whether the nodes of the kind anywhere within the parent are listed, such as every episode of
   * a TV show, rather than its immediate children only. A backend that can't answer that refuses
   * the request, and Kodi lists the parent's children level by level instead.
   */
  bool isRecursive() const { return m_request.recursive; }
  //! The query (library query JSON, as a smart playlist saves it); empty for all items
  String getQuery() const;
  Sort* getSort() const;
  int getStart() const;
  //! The end of the page; -1 for all
  int getEnd() const;
  //! Only the items with these ids, such as items that changed; empty for any
  std::vector<String> getIds() const { return m_request.ids; }
  /*!
   * What the items should carry beyond the base set every listing gives: "art", "people"
   * (everyone credited, in every role), "ratings" (the scores of every rating source), "tags",
   * "externalids", "streamdetails", "variants" (Item.addVariant()), "total" (Item.setTotal()).
   * Empty for the base set only; a backend may answer with more, and names Kodi adds later are
   * left out by older add-ons.
   */
  std::vector<String> getDetails() const;
  /*!
   * Whether Kodi has the items already and needs only the details asked for: each item may then
   * carry just its id and them. A backend may ignore it and answer complete items.
   */
  bool isDetailsOnly() const;
  //! Whether Kodi gave up on the request, so the backend can stop
  bool isCancelled() const;

  //! An item of the listing; in a listing of extras or related items, addRelated() instead, and
  //! in a listing between people and items addCredited()
  void addItem(const Item* item);
  /*!
   * A node answering a listing between people and items: a person credited on the parent item, or
   * an item the parent person is credited on, with the person link: its role ("actor", "director",
   * "composer", ...), its label (such as the character an actor plays) and its position (such as
   * the order of the cast; -1 for none). Someone credited in several roles on one item is added
   * once per role. A node in another role than the one asked for is left out.
   */
  void addCredited(const Item* item,
                   const String& role,
                   const String& label = emptyString,
                   int position = -1);
  /*!
   * An item answering a listing of extras or related items (getRelation()), with its related type
   * named from the parent: an owned type ("extra", "trailer") for an extra, which is an item of
   * the type "extra" or "extrafolder"; another type ("sequel", "prequel", "soundtrack",
   * "soundtrackof", "spinoff", "spunofffrom") for a related item. The position orders the extras;
   * -1 for none. An item of another type or a type of the other relation is left out.
   */
  void addRelated(const Item* item, const String& relatedType, int position = -1);
  //! A value of a category listing, of the type getCategoryType() names
  void addCategory(const Category* category);
  /*!
   * The total of the listing: the number of items the request matches without its page or limit,
   * for a request with one (getStart(), getEnd(), the query's limit), where the backend knows it.
   */
  void setTotal(int total);
  //! The backend can't answer the request completely, so it answers nothing
  void refuse();

#ifndef SWIG
  enum class Result
  {
    ANSWERED,
    REFUSED,
    FAILED,
  };

  void Finish(Result result);
  //! Waits for the answer until \p timeout; nullopt if there is none by then
  std::optional<Result> Wait(std::chrono::milliseconds timeout);
  void Cancel() { m_cancelled = true; }
  const std::vector<std::shared_ptr<CFileItem>>& GetItems() const { return m_items; }
  std::optional<int> GetTotal() const { return m_total; }

private:
  KODI::LIBRARIES::ListRequest m_request;
  std::string m_query;
  std::string m_backendId;
  std::vector<std::shared_ptr<CFileItem>> m_items;
  std::optional<int> m_total;
  bool m_refused{false};
  std::atomic<bool> m_cancelled{false};
  CEvent m_finished{true};
  Result m_result{Result::FAILED};
#endif
};

/*!
 * \brief What Kodi asks a backend for one of its items, or one of its people (type "person", by
 * the id it lists them with). The backend answers with setItem() and returns.
 */
class ItemRequest : public AddonClass
{
public:
#ifndef SWIG
  ItemRequest(const KODI::MEDIA::ItemReference& reference,
              std::string backendId,
              std::set<KODI::LIBRARIES::Detail> details = {});
#endif
  ~ItemRequest() override;

  Reference* getReference() const;
  //! What the item should carry beyond the base set; as ListRequest.getDetails()
  std::vector<String> getDetails() const;
  //! The item, with the same data list() gives; without it, the backend doesn't have the item
  void setItem(const Item* item);

#ifndef SWIG
  void Finish(bool answered);
  //! Nullopt if there is no answer by \p timeout
  std::optional<bool> Wait(std::chrono::milliseconds timeout);
  //! Null if the backend gave none
  std::shared_ptr<CFileItem> GetItem() const { return m_item; }

private:
  KODI::MEDIA::ItemReference m_reference;
  std::string m_backendId;
  std::set<KODI::LIBRARIES::Detail> m_details;
  std::shared_ptr<CFileItem> m_item;
  CEvent m_finished{true};
  bool m_answered{false};
#endif
};

/*!
 * \brief What Kodi asks a backend when playback of one of its items starts: where to play a source
 * of it from. The backend answers with addPlaybackOption() and returns.
 */
class SourceRequest : public AddonClass
{
public:
#ifndef SWIG
  SourceRequest(const KODI::MEDIA::ItemReference& reference, String sourceId);
#endif
  ~SourceRequest() override;

  Reference* getReference() const;
  //! The id of the source, as the backend gave it to Source()
  String getSourceId() const { return m_sourceId; }
  //! One way to play the source; once per option, the preferred first. Without any, the item
  //! isn't played.
  void addPlaybackOption(const PlaybackOption* option);

#ifndef SWIG
  void Finish(bool answered);
  //! Nullopt if there is no answer by \p timeout
  std::optional<bool> Wait(std::chrono::milliseconds timeout);
  const std::vector<KODI::LIBRARIES::PlaybackOption>& GetOptions() const { return m_options; }

private:
  KODI::MEDIA::ItemReference m_reference;
  String m_sourceId;
  std::vector<KODI::LIBRARIES::PlaybackOption> m_options;
  CEvent m_finished{true};
  bool m_answered{false};
#endif
};

/*!
 * \brief What Kodi asks a backend about how its server is reached, for the images it gives
 * relative to the server (a path without a protocol, such as "Items/4711/Images/Primary"). The
 * backend answers with setBaseUrl() and returns. Kodi keeps the answer in memory only.
 */
class AccessRequest : public AddonClass
{
public:
#ifndef SWIG
  AccessRequest();
#endif
  ~AccessRequest() override;

  //! The URL the relative paths are added to, such as "https://server:8096/"
  void setBaseUrl(const String& url);
  //! Query parameters every request needs, such as {"api_key": ...}
  void setQuery(const Properties& query);
  //! HTTP headers every request needs, such as {"Authorization": ...}
  void setHeaders(const Properties& headers);

#ifndef SWIG
  void Finish(bool answered);
  //! Nullopt if there is no answer by \p timeout
  std::optional<bool> Wait(std::chrono::milliseconds timeout);
  //! Nullopt if the backend gave no base URL
  std::optional<KODI::LIBRARIES::Access> GetAccess() const;

private:
  KODI::LIBRARIES::Access m_access;
  CEvent m_finished{true};
  bool m_answered{false};
#endif
};

/*!
 * \brief What Kodi asks a backend for the art types it keeps for one of its items, for the user to
 * choose images of. The backend answers with addArtType() and returns.
 */
class ArtTypesRequest : public AddonClass
{
public:
#ifndef SWIG
  explicit ArtTypesRequest(const KODI::MEDIA::ItemReference& reference);
#endif
  ~ArtTypesRequest() override;

  Reference* getReference() const;
  //! An art type the item can have: "poster", "fanart", ...
  void addArtType(const String& artType);

#ifndef SWIG
  void Finish(bool answered);
  //! Nullopt if there is no answer by \p timeout
  std::optional<bool> Wait(std::chrono::milliseconds timeout);
  const std::vector<std::string>& GetArtTypes() const { return m_artTypes; }

private:
  KODI::MEDIA::ItemReference m_reference;
  std::vector<std::string> m_artTypes;
  CEvent m_finished{true};
  bool m_answered{false};
#endif
};

/*!
 * \brief What Kodi asks a backend for the images of an art type of one of its items, for the user
 * to choose from, or for those in one of its folders of them. The backend answers with addImage()
 * and addFolder() and returns.
 */
class ArtRequest : public AddonClass
{
public:
#ifndef SWIG
  ArtRequest(const KODI::MEDIA::ItemReference& reference, String artType, String folder);
#endif
  ~ArtRequest() override;

  Reference* getReference() const;
  //! "poster", "fanart", ...
  String getArtType() const { return m_artType; }
  //! The id of the folder the user opened, as addFolder() gave it; empty for the art type's choices
  String getFolder() const { return m_folder; }
  //! An image to choose from, by its URL; a label to show, if it has one
  void addImage(const String& url, const String& label = emptyString);
  /*!
   * A folder of more images to choose from, such as those of one provider, by an id of the
   * backend's own; opening it asks listArt() again, with the id as getFolder(). A thumbnail to
   * show, if it has one.
   */
  void addFolder(const String& id, const String& label, const String& thumb = emptyString);

#ifndef SWIG
  void Finish(bool answered);
  //! Nullopt if there is no answer by \p timeout
  std::optional<bool> Wait(std::chrono::milliseconds timeout);
  //! The images and folders it added, as ILibraryBackend::GetArtChoices() lists them
  void GetChoices(CFileItemList& choices) const;

private:
  struct Choice
  {
    std::string path;
    std::string label;
    std::string thumb;
    bool folder{false};
  };
  KODI::MEDIA::ItemReference m_reference;
  String m_artType;
  String m_folder;
  std::vector<Choice> m_choices;
  CEvent m_finished{true};
  bool m_answered{false};
#endif
};

/*!
 * \brief kodilibrary.Backend: a library backend served by a library backend add-on. Subclass it,
 * override the methods for what the backend offers, register it with kodilibrary.register() and
 * call serve(). Kodi calls the methods on the thread that runs serve(), one after another.
 */
class Backend : public AddonCallback
{
public:
  Backend();
  ~Backend() override;

  //! Lists what \p request asks for. Without an override, every request is refused.
  virtual void list(ListRequest* request);

  /*!
   * Gives the one item \p request asks for, such as the item a listing of its children is named
   * after, e.g. from its cache. Without an override, every request is refused.
   */
  virtual void getItem(ItemRequest* request);

  /*!
   * Gives where to play a source of one of its items from, when playback starts. Without an
   * override, its items can't be played.
   */
  virtual void resolveSource(SourceRequest* request);

  /*!
   * Tells how its server is reached, for the images it gives relative to the server; asked once a
   * session and again when the server refuses Kodi. Without an override, such images can't be
   * shown.
   */
  virtual void describeAccess(AccessRequest* request);

  /*!
   * Tells Kodi that how its server is reached changed, such as after a new token; Kodi asks
   * describeAccess() again when it needs it. Returns at once and can be called on any thread.
   */
  void notifyAccessChanged();

  /*!
   * Tells Kodi its items changed: play state, details or art, also after it stored a change
   * Kodi asked for. Kodi lists them again. Call it once per change; it returns at once and can be
   * called on any thread. \p aspects names what changed, if the add-on knows, as capabilities are
   * named ("progress", "userrating", "chooseart", "editdetails"); without them, anything may have.
   */
  void notifyChanged(const std::vector<Reference*>& references,
                     const std::vector<String>& aspects = std::vector<String>());
  //! Tells Kodi it has new items; as notifyChanged()
  void notifyAdded(const std::vector<Reference*>& references);
  //! Tells Kodi items are gone; as notifyChanged()
  void notifyRemoved(const std::vector<Reference*>& references);
  /*!
   * Tells Kodi items got a new identity, such as a new id after a refresh: each pair is the old
   * item and the item it is now, and Kodi shows the new one where the old one was. A change of an
   * item's information alone keeps its identity; report it with notifyChanged(). Returns at once
   * and can be called on any thread, as notifyChanged().
   */
  void notifyReplaced(const std::vector<Tuple<Reference*, Reference*>>& replacements);
  /*!
   * Tells Kodi much of a content type ("movies", "tvshows", "musicvideos", "music" or one of its
   * own) changed, such as after a scan on its server; as notifyChanged()
   */
  void notifyContentChanged(const String& contentType);
  /*!
   * Tells Kodi whether it can answer, such as whether its server can be reached. While it can't,
   * Kodi shows it unavailable and asks it nothing; as notifyChanged()
   */
  void notifyState(bool online);

  /*!
   * Stores what changed of one of its items, for the capabilities the add-on declares it stores
   * ("progress": play count, last played, resume point; "userrating"; "chooseart";
   * "editdetails": title, sort title). Raise an exception if it can't be stored; without an
   * override, nothing is.
   */
  virtual void update(Reference* reference, ItemChanges* changes);

  /*!
   * Looks up the information of one of its items again, for an add-on that declares "refresh".
   * Raise an exception if it can't; without an override, it can't.
   */
  virtual void refresh(Reference* reference);

  /*!
   * Removes one of its items from its library, for an add-on that declares "delete"; what happens
   * to the item's files is its own decision. Raise an exception if it can't; without an override,
   * it can't.
   */
  virtual void remove(Reference* reference);

  /*!
   * Names the art types it keeps for one of its items, for an add-on that declares "chooseart".
   * Without an override, there are none, and there is nothing to choose.
   */
  virtual void listArtTypes(ArtTypesRequest* request);

  /*!
   * Offers the images of an art type of one of its items to choose from, and folders with more of
   * them, for an add-on that declares "chooseart". Without an override, there are none.
   */
  virtual void listArt(ArtRequest* request);

  /*!
   * Answers Kodi's calls until Kodi stops the add-on, then disconnects the backend. Calls wait
   * while the add-on doesn't serve.
   */
  void serve();

#ifndef SWIG
  //! \brief Serves the add-on's backend as \p instanceId; see kodilibrary.register().
  bool Register(const String& instanceId);
  //! \brief Queues a call from Kodi for the thread that serves. False if it can't be queued.
  bool Queue(Callback* call);
  //! \brief Runs list() for a call from Kodi; on the thread that serves.
  void CallList(ListRequest* request);
  //! \brief Runs getItem() for a call from Kodi; on the thread that serves.
  void CallGetItem(ItemRequest* request);

  //! \brief Runs describeAccess() for a call from Kodi; on the thread that serves.
  void CallDescribeAccess(AccessRequest* request);
  //! \brief Runs resolveSource() for a call from Kodi; on the thread that serves.
  void CallResolveSource(SourceRequest* request);

  //! \brief Runs update() for a call from Kodi; on the thread that serves.
  void CallUpdate(UpdateCall* call);
  //! \brief Runs listArtTypes() for a call from Kodi; on the thread that serves.
  void CallListArtTypes(ArtTypesRequest* request);
  //! \brief Runs listArt() for a call from Kodi; on the thread that serves.
  void CallListArt(ArtRequest* request);
  //! \brief Runs refresh() or remove() for a call from Kodi; on the thread that serves.
  void CallItem(ItemCall* call);

private:
  void Disconnect();

  CEvent m_wake;
  AddonClass::Ref<xbmc::Monitor> m_monitor;
  std::shared_ptr<CBackendConnection> m_connection;
  std::string m_addonId;
  //! "<add-on id>/<instance>", once registered
  std::string m_backendId;
#endif
};

} // namespace kodilibrary
} // namespace XBMCAddon

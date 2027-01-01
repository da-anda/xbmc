/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "FileItemList.h"
#include "ServiceBroker.h"
#include "URL.h"
#include "XBDateTime.h"
#include "filesystem/Directory.h"
#include "filesystem/MediaDirectory.h"
#include "filesystem/SpecialProtocol.h"
#include "interfaces/AnnouncementEvents.h"
#include "library/DatabaseBackend.h"
#include "library/LibraryChanges.h"
#include "library/LibraryCredits.h"
#include "library/LibraryManager.h"
#include "library/LibraryRelated.h"
#include "library/LibraryTotals.h"
#include "library/LibraryVariants.h"
#include "library/MediaPath.h"
#include "media/LibraryItemReference.h"
#include "media/LibraryItemSource.h"
#include "media/LibraryQuery.h"
#include "music/Artist.h"
#include "music/MusicDatabase.h"
#include "music/Song.h"
#include "music/tags/MusicInfoTag.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "test/TestLibrary.h"
#include "utils/ArtTypes.h"
#include "utils/Variant.h"
#include "video/VideoDatabase.h"
#include "video/VideoManagerTypes.h"
#include "video/VideoThumbLoader.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <memory>
#include <variant>
#include <vector>

#include <gtest/gtest.h>

using namespace KODI;
using namespace KODI::LIBRARIES;
using enum MEDIA::TYPE;

namespace
{
ListRequest Request(Kind kind, MEDIA::TYPE of)
{
  ListRequest request;
  request.kind = std::move(kind);
  request.of = of;
  return request;
}
} // namespace

TEST(TestDatabaseBackend, PathOfItems)
{
  EXPECT_EQ("videodb://movies/titles/", CDatabaseBackend::PathOf(Request(Kind{MOVIE}, MOVIE)));
  EXPECT_EQ("musicdb://albums/", CDatabaseBackend::PathOf(Request(Kind{ALBUM}, ALBUM)));
}

TEST(TestDatabaseBackend, PathOfGroups)
{
  EXPECT_EQ("videodb://movies/genres/",
            CDatabaseBackend::PathOf(Request(Kind{Facet::CATEGORY, "genre"}, MOVIE)));
  EXPECT_EQ("videodb://movies/directors/",
            CDatabaseBackend::PathOf(Request(Kind{Facet::PERSON, "director"}, MOVIE)));
  EXPECT_EQ("videodb://movies/years/", CDatabaseBackend::PathOf(Request(Kind{Facet::YEAR}, MOVIE)));
  // No role the database groups by
  EXPECT_FALSE(CDatabaseBackend::PathOf(Request(Kind{Facet::PERSON, "composer"}, MOVIE)));
}

TEST(TestDatabaseBackend, PathBelowOneOfItsItems)
{
  ListRequest request{Request(Kind{SEASON}, SEASON)};
  request.parent = Node{{std::string{MEDIA::LOCAL_VIDEO_LIBRARY}, TV_SHOW, "5"}, Kind{TV_SHOW}};
  EXPECT_EQ("videodb://tvshows/titles/5/?tvshowid=5", CDatabaseBackend::PathOf(request));

  request = Request(Kind{SONG}, SONG);
  request.parent = Node{{std::string{MEDIA::LOCAL_MUSIC_LIBRARY}, ARTIST, "3"}, Kind{ARTIST}};
  EXPECT_FALSE(CDatabaseBackend::PathOf(request)) << "an artist's songs are below its albums";
  request.recursive = true;
  EXPECT_EQ("musicdb://songs/?artistid=3", CDatabaseBackend::PathOf(request));
}

TEST(TestDatabaseBackend, PathOfAQuery)
{
  MEDIA::CLibraryQuery query;
  ASSERT_TRUE(query.LoadFromJson(
      R"({"type":"movies","rules":{"and":[{"field":"title","operator":"is","value":"A"}]}})"));
  ListRequest request{Request(Kind{MOVIE}, MOVIE)};
  request.query = &query;

  const std::optional<std::string> path{CDatabaseBackend::PathOf(request)};
  ASSERT_TRUE(path);
  const CURL url{*path};
  EXPECT_EQ("videodb://movies/titles/", url.GetWithoutOptions());
  EXPECT_TRUE(url.HasOption("xsp"));
}

TEST(TestDatabaseBackend, ListsTheLibrary)
{
  CTestLibrary library{"TestDatabaseBackend"};
  ASSERT_GT(library.AddMovie("Movie one"), 0);
  ASSERT_GT(library.AddMovie("Movie two"), 0);

  CDatabaseBackend backend{CDatabaseBackend::Database::VIDEO};
  CFileItemList items;
  ASSERT_TRUE(backend.List(Request(Kind{MOVIE}, MOVIE), items));
  std::vector<std::string> labels;
  for (const auto& item : items)
    labels.push_back(item->GetLabel());
  std::ranges::sort(labels);
  EXPECT_EQ((std::vector<std::string>{"Movie one", "Movie two"}), labels);
}

TEST(TestDatabaseBackend, AValueAsTheParentNarrowsItsQuery)
{
  CTestLibrary library{"TestDatabaseBackendValue"};
  for (const auto& [title, genre] :
       {std::pair{"Movie one", "Drama"}, std::pair{"Movie two", "Comedy"}})
  {
    CVideoInfoTag tag{KODI::TEST::VideoTag(library.Video(),
                                           std::string{"/videos/movies/"} + title + ".mkv", title)};
    tag.m_genre = {genre};
    ASSERT_GT(library.Video().SetDetailsForMovie(tag, ART::Artwork{}), 0);
  }

  CDatabaseBackend backend{CDatabaseBackend::Database::VIDEO};
  ListRequest request{Request(Kind{MOVIE}, MOVIE)};
  request.parent = Node{{"", NONE, "Drama"}, Kind{Facet::CATEGORY, "genre"}, {{"tmdb", "18"}}};
  CFileItemList movies;
  ASSERT_TRUE(backend.List(request, movies));
  ASSERT_EQ(1, movies.Size()) << "by the text: the database keeps no ids of genres";
  EXPECT_EQ("Movie one", movies[0]->GetLabel());
}

TEST(TestDatabaseBackend, GivesTheTotalsOfALimitedListingAndOfItsPeople)
{
  CTestLibrary library{"TestDatabaseBackendTotals"};
  for (const std::string title : {"Movie one", "Movie two"})
  {
    CVideoInfoTag tag{
        KODI::TEST::VideoTag(library.Video(), "/videos/movies/" + title + ".mkv", title)};
    tag.m_director = {"Ada Director"};
    ASSERT_GT(library.Video().SetDetailsForMovie(tag, ART::Artwork{}), 0);
  }

  CDatabaseBackend backend{CDatabaseBackend::Database::VIDEO};
  ListRequest request{Request(Kind{MOVIE}, MOVIE)};
  request.sorting.limitEnd = 1;
  CFileItemList movies;
  ASSERT_TRUE(backend.List(request, movies));
  EXPECT_EQ(1, movies.Size());
  EXPECT_EQ(2, TotalOf(movies)) << "the movies it matches, without the limit";

  ListRequest people{Request(Kind{Facet::PERSON, "director"}, MOVIE)};
  people.details = {Detail::TOTAL};
  CFileItemList directors;
  ASSERT_TRUE(backend.List(people, directors));
  ASSERT_EQ(1, directors.Size());
  EXPECT_EQ(2, TotalOf(*directors[0])) << "the movies the director directed";
}

TEST(TestDatabaseBackend, ListsTheMoviesOfAnEditionByItsVersionType)
{
  CTestLibrary library{"TestDatabaseBackendEditions"};
  const int movie{library.AddMovie("Movie one")};
  ASSERT_GT(movie, 0);
  ASSERT_GT(library.AddMovie("Movie two"), 0);
  const int cut{library.Video().AddVideoVersionType("Director's Cut", VideoAssetTypeOwner::USER,
                                                    VideoAssetType::VERSION)};
  ASSERT_GT(cut, 0);
  CFileItem version{"/videos/movies/Movie one DC.mkv", false};
  ASSERT_TRUE(library.Video().AddVideoAsset(VideoDbContentType::MOVIES, movie, cut,
                                            VideoAssetType::VERSION, version));

  CDatabaseBackend backend{CDatabaseBackend::Database::VIDEO};
  ListRequest request{Request(Kind{MOVIE}, MOVIE)};
  request.parent = Node{{"", NONE, "director's cut"}, Kind{Facet::VARIANT, "edition"}};
  CFileItemList items;
  ASSERT_TRUE(backend.List(request, items)) << "an edition is a version type, by its name";
  ASSERT_EQ(1, items.Size());
  EXPECT_EQ("Movie one", items[0]->GetLabel());

  request.parent->reference.id = "Extended";
  CFileItemList none;
  EXPECT_FALSE(backend.List(request, none)) << "a version type the database doesn't have";
  request.parent = Node{{"", NONE, "Blu-ray"}, Kind{Facet::VARIANT, "release"}};
  EXPECT_FALSE(backend.List(request, none)) << "the database keeps no releases";
}

TEST(TestDatabaseBackend, ListsTheVersionsOfALocalMovieAsItsVariants)
{
  CTestLibrary library{"TestDatabaseBackendVariants"};
  const int movie{library.AddMovie("Movie one")};
  ASSERT_GT(movie, 0);
  ASSERT_GT(library.AddMovie("Movie two"), 0);
  const int cut{library.Video().AddVideoVersionType("Director's Cut", VideoAssetTypeOwner::USER,
                                                    VideoAssetType::VERSION)};
  CFileItem version{"/videos/movies/Movie one DC.mkv", false};
  ASSERT_TRUE(library.Video().AddVideoAsset(VideoDbContentType::MOVIES, movie, cut,
                                            VideoAssetType::VERSION, version));
  const CFileItem movieFile{"/videos/movies/Movie one.mkv", false};
  const int defaultFile{library.Video().GetFileId(movieFile)};
  ASSERT_GT(defaultFile, 0);

  CDatabaseBackend backend{CDatabaseBackend::Database::VIDEO};
  ListRequest request{Request(Kind{MOVIE}, MOVIE)};
  request.ids = {std::to_string(movie)};
  request.details = {Detail::VARIANTS};
  CFileItemList items;
  ASSERT_TRUE(backend.List(request, items));
  ASSERT_EQ(3, items.Size()) << "the movie and its two versions";
  const auto listedMovie{std::ranges::find_if(items,
                                              [&movie](const auto& item)
                                              {
                                                return MEDIA::ReferenceOf(*item) ==
                                                       MEDIA::ItemReference{"database/video", MOVIE,
                                                                            std::to_string(movie)};
                                              })};
  ASSERT_NE(items.end(), listedMovie);
  EXPECT_TRUE(HasVariants(**listedMovie)) << "it tells that it has variants, as backends do";

  // With "flatten versions" on, the movie must still be listed only once
  const auto settings{CServiceBroker::GetSettingsComponent()->GetSettings()};
  settings->SetBool(CSettings::SETTING_VIDEOLIBRARY_FLATTENVERSIONS, true);
  CFileItemList flattened;
  const bool listedFlattened{backend.List(request, flattened)};
  settings->SetBool(CSettings::SETTING_VIDEOLIBRARY_FLATTENVERSIONS, false);
  ASSERT_TRUE(listedFlattened);
  EXPECT_EQ(3, flattened.Size());

  const MEDIA::ItemReference defaultVariant{"database/video", MOVIE,
                                            "variant:" + std::to_string(defaultFile)};
  const auto it{std::ranges::find_if(items, [&defaultVariant](const auto& item)
                                     { return MEDIA::ReferenceOf(*item) == defaultVariant; })};
  ASSERT_NE(items.end(), it) << "the default version is a variant too";
  EXPECT_EQ(std::to_string(movie), VariantOf(**it));
  EXPECT_TRUE((*it)->GetVideoInfoTag()->IsDefaultVideoVersion());
  EXPECT_TRUE(backend.Can(**it, MEDIA::Capability::CHOOSE_ART));
  EXPECT_FALSE(backend.Can(**it, MEDIA::Capability::DELETE)) << "the default version stays";
  EXPECT_FALSE(backend.Can(**it, MEDIA::Capability::EDIT_DETAILS)) << "edited on its movie";

  // A variant listed through the library shows its version's art, else the movie's
  ASSERT_TRUE(library.Video().SetArtForItem(movie, MOVIE, ART::TYPE::POSTER, "/movie.jpg"));
  ASSERT_TRUE(library.Video().SetArtForItem(defaultFile, MEDIA::TYPE::VIDEO_VERSION,
                                            ART::TYPE::POSTER, "/version.jpg"));
  CFileItem listed{**it};
  CVideoThumbLoader().FillLibraryArt(listed);
  EXPECT_EQ("/version.jpg", listed.GetArt(ART::TYPE::POSTER));

  const auto byVersion{backend.GetItem(defaultVariant, {})};
  ASSERT_TRUE(byVersion);
  EXPECT_EQ(defaultVariant, MEDIA::ReferenceOf(*byVersion));

  // Asking with a version's reference gives the same variants
  ListRequest ofVersion{request};
  ofVersion.ids = {"variant:" + std::to_string(library.Video().GetFileId(version))};
  CFileItemList siblings;
  ASSERT_TRUE(backend.List(ofVersion, siblings));
  EXPECT_EQ(3, siblings.Size()) << "the movie and its two versions";

  // When variants replace the movie in a listing, each keeps its own file and version type
  ListVariantsInPlace(items);
  ASSERT_EQ(2, items.Size());
  const auto cutVariant{std::ranges::find_if(
      items, [](const auto& item) { return !item->GetVideoInfoTag()->IsDefaultVideoVersion(); })};
  ASSERT_NE(items.end(), cutVariant);
  EXPECT_EQ(version.GetPath(), (*cutVariant)->GetVideoInfoTag()->m_strFileNameAndPath);
  EXPECT_EQ(version.GetPath(), (*cutVariant)->GetDynPath());
  EXPECT_EQ("Director's Cut", (*cutVariant)->GetVideoInfoTag()->GetAssetInfo().GetTitle());
  EXPECT_EQ((VariantLabels{{"edition", "Director's Cut"}}), LabelsOf(**cutVariant))
      << "its version type is its edition";
  EXPECT_NE(defaultFile, (*cutVariant)->GetVideoInfoTag()->m_iFileId);

  request.ids = {std::to_string(library.AddMovie("Movie three"))};
  CFileItemList single;
  ASSERT_TRUE(backend.List(request, single));
  ASSERT_EQ(1, single.Size()) << "a movie with one version has no variants";
  EXPECT_FALSE(HasVariants(*single[0]));
}

TEST(TestDatabaseBackend, NamesALocalVersionOrExtraByItsVersion)
{
  CFileItem item{"videodb://movies/titles/7", false};
  CVideoInfoTag& tag{*item.GetVideoInfoTag()};
  tag.SetMediaType(MEDIA::TYPE::MOVIE);
  tag.m_iDbId = 7;
  tag.m_iFileId = 12;
  tag.GetAssetInfo().SetType(VideoAssetType::VERSION);

  tag.SetIsDefaultVideoVersion(true);
  EXPECT_EQ((MEDIA::ItemReference{"database/video", MEDIA::TYPE::MOVIE, "7"}),
            CDatabaseBackend::ReferenceOf(item))
      << "the default version is the movie";

  tag.SetIsDefaultVideoVersion(false);
  const std::optional<MEDIA::ItemReference> variant{CDatabaseBackend::ReferenceOf(item)};
  EXPECT_EQ((MEDIA::ItemReference{"database/video", MEDIA::TYPE::MOVIE, "variant:12"}), variant);
  EXPECT_EQ(12, CDatabaseBackend::AssetKeyOf(*variant));
  EXPECT_FALSE(CDatabaseBackend::IdOf(*variant));

  tag.GetAssetInfo().SetType(VideoAssetType::EXTRA);
  const std::optional<MEDIA::ItemReference> extra{CDatabaseBackend::ReferenceOf(item)};
  EXPECT_EQ((MEDIA::ItemReference{"database/video", MEDIA::TYPE::EXTRA, "12"}), extra)
      << "its type tells it is a video asset";
  EXPECT_EQ(12, CDatabaseBackend::AssetKeyOf(*extra));
  EXPECT_FALSE(CDatabaseBackend::IdOf(*extra)) << "extras have no table of their own";

  EXPECT_FALSE(CDatabaseBackend::AssetKeyOf(
      MEDIA::ItemReference{"database/video", MEDIA::TYPE::MOVIE, "7"}));
  EXPECT_FALSE(CDatabaseBackend::AssetKeyOf(
      MEDIA::ItemReference{"database/video", MEDIA::TYPE::EPISODE, "variant:12"}));
  EXPECT_FALSE(CDatabaseBackend::AssetKeyOf(
      MEDIA::ItemReference{"x.backend/1", MEDIA::TYPE::MOVIE, "variant:12"}));
}

TEST(TestDatabaseBackend, ListsTheExtrasOfAMovie)
{
  CTestLibrary library{"TestDatabaseBackendExtras"};
  const int movie{library.AddMovie("Movie one")};
  const int other{library.AddMovie("Movie two")};
  ASSERT_GT(movie, 0);
  ASSERT_GT(other, 0);
  const int trailer{library.Video().AddVideoVersionType("Trailer", VideoAssetTypeOwner::USER,
                                                        VideoAssetType::EXTRA)};
  CFileItem extra{"/videos/movies/Movie one trailer.mkv", false};
  CFileItem otherExtra{"/videos/movies/Movie two trailer.mkv", false};
  ASSERT_TRUE(library.Video().AddVideoAsset(VideoDbContentType::MOVIES, movie, trailer,
                                            VideoAssetType::EXTRA, extra));
  ASSERT_TRUE(library.Video().AddVideoAsset(VideoDbContentType::MOVIES, other, trailer,
                                            VideoAssetType::EXTRA, otherExtra));
  const int extraFile{library.Video().GetFileId(extra)};

  CDatabaseBackend backend{CDatabaseBackend::Database::VIDEO};
  ListRequest request{Request(Kind{EXTRA}, EXTRA)};
  request.parent = Node{{"database/video", MOVIE, std::to_string(movie)}, Kind{MOVIE}};
  request.relation = Relation{true};
  CFileItemList extras;
  ASSERT_TRUE(backend.List(request, extras));
  ASSERT_EQ(1, extras.Size()) << "only the movie's own";
  EXPECT_EQ((MEDIA::ItemReference{"database/video", EXTRA, std::to_string(extraFile)}),
            MEDIA::ReferenceOf(*extras[0]));
  EXPECT_EQ(std::string{RELATED::EXTRA}, RelatedTypeOf(*extras[0]));

  request.relation = Relation{true, std::string{RELATED::TRAILER}};
  CFileItemList trailers;
  ASSERT_TRUE(backend.List(request, trailers));
  EXPECT_TRUE(trailers.IsEmpty()) << "the database names no other related type for its extras";

  const std::shared_ptr<CFileItem> named{
      backend.GetItem({"database/video", MOVIE, std::to_string(movie)}, {})};
  ASSERT_TRUE(named);
  EXPECT_TRUE(HasExtras(*named)) << "it tells that it has extras, as backends do";

  // A version's extras are its movie's
  const int cut{library.Video().AddVideoVersionType("Director's Cut", VideoAssetTypeOwner::USER,
                                                    VideoAssetType::VERSION)};
  CFileItem version{"/videos/movies/Movie one DC.mkv", false};
  ASSERT_TRUE(library.Video().AddVideoAsset(VideoDbContentType::MOVIES, movie, cut,
                                            VideoAssetType::VERSION, version));
  request.parent->reference.id = "variant:" + std::to_string(library.Video().GetFileId(version));
  request.relation = Relation{true};
  CFileItemList ofVersion;
  ASSERT_TRUE(backend.List(request, ofVersion));
  EXPECT_EQ(1, ofVersion.Size());
}

TEST(TestDatabaseBackend, ListsVersionsAndExtrasByTheirIds)
{
  CTestLibrary library{"TestDatabaseBackendVersionIds"};
  const int movie{library.AddMovie("Movie one")};
  ASSERT_GT(movie, 0);
  const int cut{library.Video().AddVideoVersionType("Director's Cut", VideoAssetTypeOwner::USER,
                                                    VideoAssetType::VERSION)};
  const int trailer{library.Video().AddVideoVersionType("Trailer", VideoAssetTypeOwner::USER,
                                                        VideoAssetType::EXTRA)};
  CFileItem version{"/videos/movies/Movie one DC.mkv", false};
  CFileItem extra{"/videos/movies/Movie one trailer.mkv", false};
  ASSERT_TRUE(library.Video().AddVideoAsset(VideoDbContentType::MOVIES, movie, cut,
                                            VideoAssetType::VERSION, version));
  ASSERT_TRUE(library.Video().AddVideoAsset(VideoDbContentType::MOVIES, movie, trailer,
                                            VideoAssetType::EXTRA, extra));
  const int versionFile{library.Video().GetFileId(version)};
  const int extraFile{library.Video().GetFileId(extra)};

  CDatabaseBackend backend{CDatabaseBackend::Database::VIDEO};
  ListRequest request{Request(Kind{MOVIE}, MOVIE)};
  request.ids = {std::to_string(movie), "variant:" + std::to_string(versionFile)};
  CFileItemList movies;
  ASSERT_TRUE(backend.List(request, movies));
  ASSERT_EQ(2, movies.Size());
  std::vector<std::optional<MEDIA::ItemReference>> references;
  for (const auto& item : movies)
    references.push_back(MEDIA::ReferenceOf(*item));
  const auto lists{[&references](const MEDIA::ItemReference& reference)
                   { return std::ranges::find(references, reference) != references.end(); }};
  EXPECT_TRUE(lists({"database/video", MOVIE, std::to_string(movie)}));
  EXPECT_TRUE(lists({"database/video", MOVIE, "variant:" + std::to_string(versionFile)}));

  const auto listed{
      backend.GetItem({"database/video", EXTRA, std::to_string(extraFile)}, {})};
  ASSERT_TRUE(listed);
  EXPECT_EQ(extra.GetPath(), listed->GetVideoInfoTag()->m_strFileNameAndPath);
  ItemChanges rated;
  rated.userRating = 6;
  EXPECT_TRUE(backend.UpdateItem(
      {"database/video", MOVIE, "variant:" + std::to_string(versionFile)}, rated));
  EXPECT_EQ(6, backend.GetItem({"database/video", MOVIE, std::to_string(movie)}, {})
                   ->GetVideoInfoTag()
                   ->m_iUserRating)
      << "a version is rated with its movie";
}

TEST(TestDatabaseBackend, ListsThePeopleOfMusicInARoleAndTheRoles)
{
  CTestLibrary library{"TestDatabaseBackendRoles"};
  const int song{library.AddSong("Song", "Album", "Band")};
  ASSERT_GT(song, 0);
  ASSERT_GT(library.Music().AddSongContributor(song, "Composer", "Clara Composer", ""), 0);

  CLibraryManager manager;
  manager.Register(std::make_shared<CDatabaseBackend>(CDatabaseBackend::Database::MUSIC));
  EXPECT_EQ(true, manager.HasPeopleInRole("Composer", SONG)) << "its artists in that role";
  EXPECT_EQ(false, manager.HasPeopleInRole("conductor", SONG));
  EXPECT_EQ(true, manager.HasPeopleInRole("albumartist", ALBUM));

  CFileItemList everyone;
  ASSERT_TRUE(manager.List(Request(Kind{Facet::PERSON}, ALBUM), everyone));
  std::vector<std::string> names;
  for (const auto& item : everyone)
    names.push_back(item->GetLabel());
  std::ranges::sort(names);
  EXPECT_EQ((std::vector<std::string>{"Band", "Clara Composer"}), names) << "any role";

  CFileItemList roles;
  ASSERT_TRUE(manager.List(Request(Kind{Facet::ROLE}, ALBUM), roles));
  std::vector<std::string> labels;
  for (const auto& item : roles)
    labels.push_back(item->GetLabel());
  std::ranges::sort(labels);
  EXPECT_EQ((std::vector<std::string>{"Artist", "Composer"}), labels);
}

TEST(TestDatabaseBackend, ListsTheItemsAddedLast)
{
  CTestLibrary library{"TestDatabaseBackendAddedLast"};
  ASSERT_GT(library.AddMovie("Movie one"), 0);
  ASSERT_GT(library.AddMovie("Movie two"), 0);

  CDatabaseBackend backend{CDatabaseBackend::Database::VIDEO};
  CFileItemList items;
  ListRequest request{Request(Kind{MOVIE}, MOVIE)};
  request.sorting = {SortBy::DATE_ADDED, SortOrder::DESCENDING};
  request.sorting.limitEnd = 1;
  ASSERT_TRUE(backend.List(request, items));
  EXPECT_EQ(1, items.Size());
}

TEST(TestDatabaseBackend, EachDatabaseServesItsOwnContent)
{
  CDatabaseBackend video{CDatabaseBackend::Database::VIDEO};
  CDatabaseBackend music{CDatabaseBackend::Database::MUSIC};
  EXPECT_EQ("database/video", video.GetId());
  EXPECT_EQ("database/music", music.GetId());
  EXPECT_EQ((std::vector<std::string>{"movies", "tvshows", "musicvideos"}), video.GetContentTypes());
  EXPECT_EQ((std::vector<std::string>{"music"}), music.GetContentTypes());

  CFileItemList items;
  EXPECT_FALSE(video.List(Request(Kind{ALBUM}, ALBUM), items));
  EXPECT_FALSE(music.List(Request(Kind{MOVIE}, MOVIE), items));
  EXPECT_FALSE(music.HasContent(Content::MOVIES));
}

TEST(TestDatabaseBackend, ListsItemsByTheirIds)
{
  CTestLibrary library{"TestDatabaseBackendIds"};
  const int idMovie{library.AddMovie("Movie one", "Saga")};
  ASSERT_GT(library.AddMovie("Movie two"), 0);
  const int idSong{library.AddSong("Song one", "Album one", "Artist one")};
  ASSERT_GT(idMovie, 0);
  ASSERT_GT(idSong, 0);

  CDatabaseBackend video{CDatabaseBackend::Database::VIDEO};
  CFileItemList movies;
  ListRequest byId{Request(Kind{MOVIE}, MOVIE)};
  byId.ids = {std::to_string(idMovie)};
  ASSERT_TRUE(video.List(byId, movies));
  ASSERT_EQ(1, movies.Size());
  EXPECT_EQ("Movie one", movies[0]->GetLabel());

  CDatabaseBackend music{CDatabaseBackend::Database::MUSIC};
  CFileItemList songs;
  byId = Request(Kind{SONG}, SONG);
  byId.ids = {std::to_string(idSong)};
  ASSERT_TRUE(music.List(byId, songs));
  ASSERT_EQ(1, songs.Size());
  EXPECT_EQ("Song one", songs[0]->GetLabel());

  byId.ids = {"not an id"};
  EXPECT_FALSE(music.List(byId, songs));

  const auto movie{
      video.GetItem({std::string{MEDIA::LOCAL_VIDEO_LIBRARY}, MOVIE, std::to_string(idMovie)}, {})};
  ASSERT_TRUE(movie);
  EXPECT_EQ("Movie one", movie->GetLabel());
  EXPECT_FALSE(music.GetItem({std::string{MEDIA::LOCAL_MUSIC_LIBRARY}, SONG, "not an id"}, {}));
}

TEST(TestDatabaseBackend, NamesALocalVideoByItsDatabaseId)
{
  CFileItem item{"videodb://movies/titles/7", false};
  item.GetVideoInfoTag()->SetMediaType(MOVIE);
  item.GetVideoInfoTag()->m_iDbId = 7;

  const std::optional<MEDIA::ItemReference> reference{CDatabaseBackend::ReferenceOf(item)};
  ASSERT_TRUE(reference);
  EXPECT_TRUE(reference->IsLocal());
  EXPECT_EQ(MOVIE, reference->type);
  EXPECT_EQ("7", reference->id);
}

TEST(TestDatabaseBackend, NamesALocalMusicItemByItsDatabaseId)
{
  CFileItem item{"musicdb://albums/3/", true};
  item.GetMusicInfoTag()->SetDatabaseId(3, ALBUM);

  EXPECT_EQ((MEDIA::ItemReference{std::string{MEDIA::LOCAL_MUSIC_LIBRARY}, ALBUM, "3"}),
            CDatabaseBackend::ReferenceOf(item));
}

TEST(TestDatabaseBackend, NamesNoItemWithoutADatabaseId)
{
  CFileItem item{"/movies/a.mkv", false};
  item.GetVideoInfoTag()->SetMediaType(MOVIE);
  EXPECT_FALSE(CDatabaseBackend::ReferenceOf(item));
  EXPECT_FALSE(CDatabaseBackend::ReferenceOf(CFileItem{"/movies/", true}));
}

TEST(TestDatabaseBackend, NamesNoPluginListingClaimingADatabaseId)
{
  CFileItem video{"plugin://plugin.video.test/movie/1", false};
  video.GetVideoInfoTag()->SetMediaType(MOVIE);
  video.GetVideoInfoTag()->m_iDbId = 1;
  EXPECT_FALSE(CDatabaseBackend::ReferenceOf(video));

  CFileItem song{"plugin://plugin.audio.test/song/1", false};
  song.GetMusicInfoTag()->SetDatabaseId(1, SONG);
  EXPECT_FALSE(CDatabaseBackend::ReferenceOf(song));
}

TEST(TestDatabaseBackend, NamesALibraryItemWithAPluginFile)
{
  CFileItem item{"plugin://plugin.video.test/movie/1", false};
  item.GetVideoInfoTag()->SetMediaType(MOVIE);
  item.GetVideoInfoTag()->m_iDbId = 1;
  item.GetVideoInfoTag()->m_strFileNameAndPath = item.GetPath();
  EXPECT_TRUE(CDatabaseBackend::ReferenceOf(item));
}

TEST(TestDatabaseBackend, GivesTheArtOfItsItemsAskedFor)
{
  CTestLibrary library{"TestDatabaseBackendArt"};
  const int idMovie{library.AddMovie("Movie")};
  const int idSong{library.AddSong("Song", "Album", "Artist")};
  ASSERT_TRUE(library.Video().SetArtForItem(idMovie, MOVIE, ART::TYPE::POSTER, "/poster.jpg"));
  const int idAlbum{std::stoi(
      library.Music().GetSingleValue("SELECT idAlbum FROM album WHERE strAlbum = 'Album'"))};
  ASSERT_TRUE(library.Music().SetArtForItem(idAlbum, ALBUM, ART::TYPE::THUMB, "/cover.jpg"));

  CDatabaseBackend video{CDatabaseBackend::Database::VIDEO};
  const MEDIA::ItemReference movie{"database/video", MOVIE, std::to_string(idMovie)};
  EXPECT_FALSE(video.GetItem(movie, {})->HasArt(ART::TYPE::POSTER));
  EXPECT_EQ("/poster.jpg", video.GetItem(movie, {Detail::ART})->GetArt(ART::TYPE::POSTER));

  // A song shows its album's thumb
  CDatabaseBackend music{CDatabaseBackend::Database::MUSIC};
  const auto song{music.GetItem({"database/music", SONG, std::to_string(idSong)}, {Detail::ART})};
  ASSERT_TRUE(song);
  EXPECT_EQ("/cover.jpg", song->GetArt(ART::TYPE::THUMB));
}

TEST(TestDatabaseBackend, OffersAndStoresTheArtOfLocalMusic)
{
  CTestLibrary library{"TestDatabaseBackendMusicArt"};
  library.AddSong("Song", "Album", "Artist");
  CMusicDatabase& db{library.Music()};
  ASSERT_TRUE(db.ExecuteQuery("UPDATE album SET strImage = "
                              "'<thumb aspect=\"thumb\">http://example.com/cover.jpg</thumb>'"));
  const std::string idAlbum{db.GetSingleValue("SELECT idAlbum FROM album")};
  const MEDIA::ItemReference album{"database/music", ALBUM, idAlbum};

  CDatabaseBackend music{CDatabaseBackend::Database::MUSIC};
  EXPECT_TRUE(music.GetArtOptions(album, ART::TYPE::FANART).mirror);
  EXPECT_FALSE(music.GetArtOptions(album, ART::TYPE::THUMB).mirror);

  CFileItemList choices;
  ASSERT_TRUE(music.GetArtChoices(album, ART::TYPE::THUMB, "", choices));
  ASSERT_EQ(1, choices.Size());
  EXPECT_EQ("http://example.com/cover.jpg", choices[0]->GetPath());

  ItemChanges changes;
  changes.art.emplace(ART::TYPE::THUMB, ItemChanges::Art{"http://example.com/cover.jpg", false});
  ASSERT_TRUE(music.UpdateItem(album, changes));
  EXPECT_EQ("http://example.com/cover.jpg",
            db.GetArtForItem(std::stoi(idAlbum), ALBUM, ART::TYPE::THUMB));

  changes.art[ART::TYPE::THUMB] = {};
  ASSERT_TRUE(music.UpdateItem(album, changes));
  EXPECT_EQ("", db.GetArtForItem(std::stoi(idAlbum), ALBUM, ART::TYPE::THUMB));
}

TEST(TestDatabaseBackend, GivesLocalSetsByTheirIds)
{
  CTestLibrary library{"TestDatabaseBackendSets"};
  ASSERT_GT(library.AddMovie("Movie", "Set"), 0);
  const std::string idSet{library.Video().GetSingleValue("SELECT idSet FROM sets")};

  CDatabaseBackend video{CDatabaseBackend::Database::VIDEO};
  const auto set{video.GetItem({"database/video", VIDEO_COLLECTION, idSet}, {})};
  ASSERT_TRUE(set);
  EXPECT_EQ("Set", set->GetVideoInfoTag()->m_strTitle);
  EXPECT_EQ((MEDIA::ItemReference{"database/video", VIDEO_COLLECTION, idSet}),
            MEDIA::ReferenceOf(*set));
}

TEST(TestDatabaseBackend, OffersAndStoresTheArtOfLocalVideos)
{
  CTestLibrary library{"TestDatabaseBackendVideoArt"};
  const int idMovie{library.AddMovie("Movie", "Set")};
  const int idShow{library.AddTvShow("Show")};
  ASSERT_GT(library.AddEpisode(idShow, "Show", "Pilot", 1), 0);
  CVideoDatabase& db{library.Video()};
  const std::string idSet{db.GetSingleValue("SELECT idSet FROM sets")};
  const std::string idSeason{db.GetSingleValue("SELECT idSeason FROM seasons WHERE season = 1")};
  ASSERT_TRUE(db.SetArtForItem(idMovie, MOVIE, ART::TYPE::THUMB, "/thumb.jpg"));

  CDatabaseBackend video{CDatabaseBackend::Database::VIDEO};
  const MEDIA::ItemReference movie{"database/video", MOVIE, std::to_string(idMovie)};
  EXPECT_TRUE(video.GetArtOptions(movie, ART::TYPE::FANART).mirror);
  const std::vector<std::string> types{video.GetArtTypes(movie)};
  EXPECT_NE(types.end(), std::ranges::find(types, ART::TYPE::POSTER));

  // Without a poster, the movie's own thumb is offered as one
  CFileItemList choices;
  ASSERT_TRUE(video.GetArtChoices(movie, ART::TYPE::POSTER, "", choices));
  EXPECT_NE(choices.end(), std::ranges::find_if(choices, [](const auto& choice)
                                                { return choice->GetPath() == "/thumb.jpg"; }));

  ItemChanges changes;
  changes.art.emplace(ART::TYPE::POSTER, ItemChanges::Art{"/poster.jpg", true});
  ASSERT_TRUE(video.UpdateItem(movie, changes));
  EXPECT_EQ("/poster.jpg", db.GetArtForItem(idMovie, MOVIE, ART::TYPE::POSTER));

  for (const MEDIA::ItemReference& item :
       {MEDIA::ItemReference{"database/video", VIDEO_COLLECTION, idSet},
        MEDIA::ItemReference{"database/video", TV_SHOW, std::to_string(idShow)},
        MEDIA::ItemReference{"database/video", SEASON, idSeason}})
  {
    CFileItemList offered;
    EXPECT_TRUE(video.GetArtChoices(item, ART::TYPE::POSTER, "", offered))
        << MEDIA::NameOf(item.type);
    EXPECT_TRUE(video.UpdateItem(item, changes)) << MEDIA::NameOf(item.type);
  }
  EXPECT_EQ("/poster.jpg", db.GetArtForItem(std::stoi(idSeason), SEASON, ART::TYPE::POSTER));
}

TEST(TestDatabaseBackend, ListsThePicturesAndFoldersInAnArtFolder)
{
  const std::string root{CSpecialProtocol::TranslatePath("special://temp/TestDatabaseBackendArt/")};
  XFILE::CDirectory::Create(root);
  XFILE::CDirectory::Create(root + "more/");
  std::ofstream(root + "cover.jpg") << "jpg";
  std::ofstream(root + "notes.txt") << "txt";

  CDatabaseBackend music{CDatabaseBackend::Database::MUSIC};
  CFileItemList choices;
  ASSERT_TRUE(music.GetArtChoices({"database/music", ALBUM, "1"}, ART::TYPE::THUMB, root, choices));
  XFILE::CDirectory::RemoveRecursive(root);

  ASSERT_EQ(2, choices.Size());
  const auto picture{std::ranges::find_if(choices, [](const auto& c) { return !c->IsFolder(); })};
  ASSERT_NE(choices.end(), picture);
  EXPECT_EQ(root + "cover.jpg", (*picture)->GetPath());
  EXPECT_EQ(root + "cover.jpg", (*picture)->GetArt(ART::TYPE::THUMB));
}

TEST(TestDatabaseBackend, NamesItsItemsWithTheItemsHoldingThem)
{
  CTestLibrary library{"TestDatabaseBackendNames"};
  const int idShow{library.AddTvShow("Show")};
  const int idEpisode{library.AddEpisode(idShow, "Show", "Pilot", 1)};
  const int idSong{library.AddSong("Song one", "Album one", "Artist one")};
  ASSERT_GT(idEpisode, 0);
  ASSERT_GT(idSong, 0);

  CDatabaseBackend video{CDatabaseBackend::Database::VIDEO};
  const auto episode{video.GetItem({"database/video", EPISODE, std::to_string(idEpisode)}, {})};
  ASSERT_TRUE(episode);
  EXPECT_TRUE(episode->HasProperty(MEDIA::PROPERTY_BACKEND)) << "named on the item itself";
  const std::vector<MEDIA::ItemReference> holders{MEDIA::HoldersOf(*episode)};
  ASSERT_EQ(2u, holders.size());
  EXPECT_EQ(SEASON, holders[0].type);
  EXPECT_EQ(std::to_string(episode->GetVideoInfoTag()->m_iIdSeason), holders[0].id);
  EXPECT_EQ((MEDIA::ItemReference{"database/video", TV_SHOW, std::to_string(idShow)}), holders[1]);

  CDatabaseBackend music{CDatabaseBackend::Database::MUSIC};
  const auto song{music.GetItem({"database/music", SONG, std::to_string(idSong)}, {})};
  ASSERT_TRUE(song);
  EXPECT_EQ((std::vector<MEDIA::ItemReference>{
                {"database/music", ALBUM, std::to_string(song->GetMusicInfoTag()->GetAlbumId())}}),
            MEDIA::HoldersOf(*song));

  CFileItemList songs;
  ASSERT_TRUE(
      XFILE::CDirectory::GetDirectory("musicdb://songs/", songs, "", XFILE::DIR_FLAG_DEFAULTS));
  ASSERT_EQ(1, songs.Size());
  EXPECT_EQ("database/music", songs[0]->GetProperty(MEDIA::PROPERTY_BACKEND).asString())
      << "the database's own listings name their items too";
}

TEST(TestDatabaseBackend, NamesAPlayedFileAsTheSongOfIt)
{
  CTestLibrary library{"TestDatabaseBackendSongOfFile"};
  const int idSong{library.AddSong("Song one", "Album one", "Artist one")};
  ASSERT_GT(idSong, 0);

  CFileItem played{"/music/Song one.flac", false};
  played.GetMusicInfoTag()->SetTitle("Title from the file's tags");
  CDatabaseBackend::NameSongOfFile(played);
  EXPECT_EQ((MEDIA::ItemReference{"database/music", SONG, std::to_string(idSong)}),
            MEDIA::ReferenceOf(played));
  EXPECT_EQ("Song one", played.GetMusicInfoTag()->GetTitle()) << "as the library has it";

  CFileItem unknown{"/music/Not in the library.flac", false};
  CDatabaseBackend::NameSongOfFile(unknown);
  EXPECT_FALSE(MEDIA::ReferenceOf(unknown));
}

TEST(TestDatabaseBackend, ListsWhatIsBelowItsItems)
{
  CTestLibrary library{"TestDatabaseBackendBelow"};
  const int idShow{library.AddTvShow("Show")};
  ASSERT_GT(library.AddEpisode(idShow, "Show", "Pilot", 1), 0);
  ASSERT_GT(library.AddEpisode(idShow, "Show", "Second", 2), 0);
  ASSERT_GT(library.AddMovie("Movie one", "Saga"), 0);
  ASSERT_GT(library.AddMovie("Movie two", "Saga"), 0);
  ASSERT_GT(library.AddMovie("Movie three"), 0);
  const int idSong{library.AddSong("Song one", "Album one", "Artist one", 1)};
  ASSERT_GT(library.AddSong("Song two", "Album one", "Artist one", 2), 0);
  ASSERT_GT(library.AddSong("Song three", "Album two", "Artist one", 1), 0);
  CSong song;
  ASSERT_TRUE(library.Music().GetSong(idSong, song));
  const int idArtist{song.artistCredits[0].GetArtistId()};
  const int idSet{library.Video().GetSingleValueInt("SELECT idSet FROM sets")};
  const int idSeason{library.Video().GetSeasonId(idShow, 1)};

  CDatabaseBackend video{CDatabaseBackend::Database::VIDEO};
  CDatabaseBackend music{CDatabaseBackend::Database::MUSIC};
  const auto below{[](CDatabaseBackend& backend, MEDIA::TYPE parentType, int parentId,
                      MEDIA::TYPE type, bool recursive = false) -> std::optional<int>
                   {
                     ListRequest request{Request(Kind{type}, type)};
                     request.parent = Node{{std::string{CDatabaseBackend::LibraryOf(parentType)},
                                            parentType, std::to_string(parentId)},
                                           Kind{parentType}};
                     request.recursive = recursive;
                     CFileItemList items;
                     if (!backend.List(request, items))
                       return std::nullopt;
                     for (const auto& item : items)
                       EXPECT_EQ(type, MEDIA::ReferenceOf(*item)->type) << item->GetLabel();
                     return items.Size();
                   }};

  EXPECT_EQ(2, below(music, ARTIST, idArtist, ALBUM));
  EXPECT_EQ(3, below(music, ARTIST, idArtist, SONG, true));
  EXPECT_FALSE(below(music, ARTIST, idArtist, SONG)) << "songs are below its albums";
  EXPECT_EQ(2, below(music, ALBUM, song.idAlbum, SONG)) << "the songs of every disc";
  EXPECT_EQ(2, below(video, VIDEO_COLLECTION, idSet, MOVIE));
  EXPECT_EQ(1, below(video, TV_SHOW, idShow, SEASON)) << "no \"All seasons\" entry";
  EXPECT_EQ(2, below(video, TV_SHOW, idShow, EPISODE, true));
  EXPECT_EQ(2, below(video, SEASON, idSeason, EPISODE));
  EXPECT_FALSE(below(video, EPISODE, idSeason, MOVIE)) << "an episode has nothing below it";

  CFileItemList songs;
  ASSERT_TRUE(XFILE::CDirectory::GetDirectory(
      CMediaPath::WithinPath({"database/music", ALBUM, std::to_string(song.idAlbum)}, SONG), songs,
      "", XFILE::DIR_FLAG_DEFAULTS));
  EXPECT_EQ(2, songs.Size()) << "the library's paths below a local item list it too";
}

TEST(TestDatabaseBackend, ResolvesItsItemsToTheirFiles)
{
  CTestLibrary library{"TestDatabaseBackendResolve"};
  const int idMovie{library.AddMovie("Movie one")};
  const int idSong{library.AddSong("Song one", "Album one", "Artist one")};
  ASSERT_GT(idMovie, 0);
  ASSERT_GT(idSong, 0);
  const MEDIA::ItemReference movie{"database/video", MOVIE, std::to_string(idMovie)};
  const MEDIA::ItemReference song{"database/music", SONG, std::to_string(idSong)};

  CDatabaseBackend video{CDatabaseBackend::Database::VIDEO};
  const auto listed{video.GetItem(movie, {})};
  ASSERT_TRUE(listed);
  const std::optional<MEDIA::ItemSource> source{MEDIA::SourceOf(*listed)};
  ASSERT_TRUE(source) << "listed with its source";
  const std::vector<PlaybackOption> movieOptions{video.ResolveSource(movie, source->id)};
  ASSERT_EQ(1u, movieOptions.size());
  EXPECT_EQ(listed->GetVideoInfoTag()->m_strFileNameAndPath, movieOptions[0].url);

  CDatabaseBackend music{CDatabaseBackend::Database::MUSIC};
  const std::vector<PlaybackOption> songOptions{music.ResolveSource(song, std::to_string(idSong))};
  ASSERT_EQ(1u, songOptions.size());
  EXPECT_EQ("/music/Song one.flac", songOptions[0].url);

  // As a favourite or PlayMedia() play a local item by its library path
  CFileItem played{CMediaPath::IdentityPath(movie, false), false};
  ASSERT_TRUE(XFILE::CMediaDirectory{}.Resolve(played));
  EXPECT_EQ(movieOptions[0].url, played.GetDynPath());
}

TEST(TestDatabaseBackend, GivesAnArtistOrAnAlbumWithItsInformation)
{
  CTestLibrary library{"TestDatabaseBackendMusicDetails"};
  const int idSong{library.AddSong("Song one", "Album one", "Artist one")};
  ASSERT_GT(idSong, 0);
  CSong song;
  ASSERT_TRUE(library.Music().GetSong(idSong, song));
  const int idArtist{song.artistCredits[0].GetArtistId()};
  CMusicDatabase& db{library.Music()};
  ASSERT_TRUE(db.ExecuteQuery(db.PrepareSQL(
      "UPDATE artist SET strBiography = 'A biography' WHERE idArtist = %i", idArtist)));
  ASSERT_TRUE(db.ExecuteQuery(
      db.PrepareSQL("UPDATE album SET strReview = 'A review' WHERE idAlbum = %i", song.idAlbum)));

  CDatabaseBackend music{CDatabaseBackend::Database::MUSIC};
  const auto artist{music.GetItem({"database/music", ARTIST, std::to_string(idArtist)}, {})};
  ASSERT_TRUE(artist);
  EXPECT_EQ("Artist one", artist->GetLabel());
  EXPECT_EQ("A biography", artist->GetProperty("artist_description").asString());

  const auto album{music.GetItem({"database/music", ALBUM, std::to_string(song.idAlbum)}, {})};
  ASSERT_TRUE(album);
  EXPECT_EQ("Album one", album->GetLabel());
  EXPECT_EQ("A review", album->GetProperty("album_description").asString());
}

TEST(TestDatabaseBackend, ListsAnArtistsDiscographyWithTheAlbumsInNoLibrary)
{
  CTestLibrary library{"TestDatabaseBackendDiscography"};
  const int idSong{library.AddSong("Song one", "Album one", "Artist one")};
  ASSERT_GT(idSong, 0);
  CSong song;
  ASSERT_TRUE(library.Music().GetSong(idSong, song));
  const int idArtist{song.artistCredits[0].GetArtistId()};
  CDiscoAlbum scraped;
  scraped.strAlbum = "Album never bought";
  scraped.strYear = "1999";
  ASSERT_GT(library.Music().AddArtistDiscography(idArtist, scraped), 0);

  CDatabaseBackend music{CDatabaseBackend::Database::MUSIC};
  ListRequest request;
  request.parent = Node{{"database/music", ARTIST, std::to_string(idArtist)}, Kind{ARTIST}};
  request.relation = Relation{false, std::string{RELATED::DISCOGRAPHY}};
  CFileItemList discography;
  ASSERT_TRUE(music.List(request, discography));
  ASSERT_EQ(2, discography.Size());

  const auto& owned{discography[0]->GetLabel() == "Album one" ? discography[0] : discography[1]};
  const auto& scrapedOnly{owned == discography[0] ? discography[1] : discography[0]};
  EXPECT_EQ((MEDIA::ItemReference{"database/music", ALBUM, std::to_string(song.idAlbum)}),
            MEDIA::ReferenceOf(*owned));
  EXPECT_FALSE(owned->HasProperty(MEDIA::PROPERTY_UNAVAILABLE));
  EXPECT_EQ("Album never bought", scrapedOnly->GetLabel());
  EXPECT_FALSE(MEDIA::ReferenceOf(*scrapedOnly)) << "an album in no library";
  EXPECT_TRUE(scrapedOnly->GetProperty(MEDIA::PROPERTY_UNAVAILABLE).asBoolean());
  EXPECT_EQ(1999, scrapedOnly->GetMusicInfoTag()->GetYear());
  for (const auto& item : discography)
    EXPECT_EQ(std::string{RELATED::DISCOGRAPHY}, RelatedTypeOf(*item));

  request.parent = Node{{"database/music", ALBUM, std::to_string(song.idAlbum)}, Kind{ALBUM}};
  CFileItemList none;
  EXPECT_FALSE(music.List(request, none)) << "only artists have a discography";
}

TEST(TestDatabaseBackend, GivesTheDetailsAskedFor)
{
  CTestLibrary library{"TestDatabaseBackendDetails"};
  CVideoInfoTag details{
      TEST::VideoTag(library.Video(), "/videos/movies/Movie one.mkv", "Movie one")};
  SActorInfo actor;
  actor.strName = "An Actor";
  actor.strRole = "A Role";
  details.m_cast.push_back(actor);
  const int idMovie{library.Video().SetDetailsForMovie(details, ART::Artwork{})};
  ASSERT_GT(idMovie, 0);
  const MEDIA::ItemReference movie{"database/video", MOVIE, std::to_string(idMovie)};

  CDatabaseBackend video{CDatabaseBackend::Database::VIDEO};
  EXPECT_TRUE(video.GetItem(movie, {})->GetVideoInfoTag()->m_cast.empty())
      << "a listing has no cast";
  const auto withCast{video.GetItem(movie, {Detail::PEOPLE})};
  ASSERT_TRUE(withCast);
  ASSERT_EQ(1u, withCast->GetVideoInfoTag()->m_cast.size());
  EXPECT_EQ("An Actor", withCast->GetVideoInfoTag()->m_cast[0].strName);
  EXPECT_EQ(idMovie, withCast->GetVideoInfoTag()->m_iDbId);
}

TEST(TestDatabaseBackend, GivesOnlyTheDetailsOfItemsKodiHas)
{
  CTestLibrary library{"TestDatabaseBackendDetailsOnly"};
  CVideoInfoTag details{
      TEST::VideoTag(library.Video(), "/videos/movies/Movie one.mkv", "Movie one")};
  details.m_tags = {"Favourite"};
  details.SetUniqueID("tt0000001", "imdb", true);
  const int idMovie{library.Video().SetDetailsForMovie(details, ART::Artwork{})};
  ASSERT_GT(idMovie, 0);

  CDatabaseBackend video{CDatabaseBackend::Database::VIDEO};
  ListRequest request{Request(Kind{MOVIE}, MOVIE)};
  request.ids = {std::to_string(idMovie)};
  request.details = {Detail::TAGS, Detail::EXTERNAL_IDS};
  request.detailsOnly = true;
  CFileItemList items;
  ASSERT_TRUE(video.List(request, items));
  ASSERT_EQ(1, items.Size());
  EXPECT_EQ((MEDIA::ItemReference{"database/video", MOVIE, std::to_string(idMovie)}),
            MEDIA::ReferenceOf(*items[0]));
  const CVideoInfoTag& tag{*items[0]->GetVideoInfoTag()};
  EXPECT_EQ(std::vector<std::string>{"Favourite"}, tag.m_tags);
  EXPECT_EQ("tt0000001", tag.GetUniqueID("imdb"));
  EXPECT_TRUE(tag.m_strTitle.empty()) << "nothing of the base set";
  EXPECT_GT(tag.m_iFileId, 0) << "its file, for its streams";

  request.detailsOnly = false;
  CFileItemList listed;
  ASSERT_TRUE(video.List(request, listed));
  ASSERT_EQ(1, listed.Size());
  EXPECT_EQ("Movie one", listed[0]->GetVideoInfoTag()->m_strTitle);
  EXPECT_EQ(std::vector<std::string>{"Favourite"}, listed[0]->GetVideoInfoTag()->m_tags)
      << "a listing by ids gives the details asked for too";
}

TEST(TestDatabaseBackend, ListsThePeopleOfASongOrAnAlbumWithTheirCredits)
{
  CTestLibrary library{"TestDatabaseBackendCredits"};
  const int idSong{library.AddSong("Song one", "Album one", "Artist one")};
  ASSERT_GT(idSong, 0);
  CSong song;
  ASSERT_TRUE(library.Music().GetSong(idSong, song));

  CDatabaseBackend music{CDatabaseBackend::Database::MUSIC};
  ListRequest request;
  request.kind = Kind{Facet::PERSON};
  request.of = SONG;
  request.parent = Node{{"database/music", SONG, std::to_string(idSong)}, Kind{SONG}};
  CFileItemList people;
  ASSERT_TRUE(music.List(request, people));
  ASSERT_EQ(1, people.Size());
  EXPECT_EQ("Artist one", people[0]->GetLabel());
  EXPECT_EQ((Credit{"artist", "", 0}), CreditOf(*people[0]));
  EXPECT_EQ(MEDIA::MediaType{ARTIST}, MEDIA::ReferenceOf(*people[0])->type)
      << "the local library's artists, which have their albums as children";

  request.of = ALBUM;
  request.parent = Node{{"database/music", ALBUM, std::to_string(song.idAlbum)}, Kind{ALBUM}};
  request.kind = Kind{Facet::PERSON, "albumartist"};
  CFileItemList albumArtists;
  ASSERT_TRUE(music.List(request, albumArtists));
  ASSERT_EQ(1, albumArtists.Size());
  EXPECT_EQ("albumartist", CreditOf(*albumArtists[0])->role);

  request.kind = Kind{Facet::PERSON, "composer"};
  CFileItemList composers;
  ASSERT_TRUE(music.List(request, composers));
  EXPECT_TRUE(composers.IsEmpty()) << "nobody in a role the album has none in";
}

TEST(TestDatabaseBackend, ListsThePeopleOfAVideoWithTheirCredits)
{
  CTestLibrary library{"TestDatabaseBackendVideoCredits"};
  CVideoInfoTag details{
      TEST::VideoTag(library.Video(), "/videos/movies/Movie one.mkv", "Movie one")};
  SActorInfo actor;
  actor.strName = "An Actor";
  actor.strRole = "A Captain";
  actor.order = 0;
  details.m_cast.push_back(actor);
  details.m_director = {"A Director"};
  details.m_writingCredits = {"A Writer"};
  const int idMovie{library.Video().SetDetailsForMovie(details, ART::Artwork{})};
  ASSERT_GT(idMovie, 0);

  CDatabaseBackend video{CDatabaseBackend::Database::VIDEO};
  ListRequest request;
  request.kind = Kind{Facet::PERSON};
  request.of = MOVIE;
  request.parent = Node{{"database/video", MOVIE, std::to_string(idMovie)}, Kind{MOVIE}};
  CFileItemList people;
  ASSERT_TRUE(video.List(request, people));
  ASSERT_EQ(3, people.Size());
  EXPECT_EQ("An Actor", people[0]->GetLabel());
  EXPECT_EQ((Credit{"actor", "A Captain", 0}), CreditOf(*people[0]));
  EXPECT_EQ((Credit{"director", "", 0}), CreditOf(*people[1]));
  EXPECT_EQ((Credit{"writer", "", 0}), CreditOf(*people[2]));
  EXPECT_EQ(MEDIA::TYPE::DIRECTOR, MEDIA::ReferenceOf(*people[1])->type);

  request.kind = Kind{Facet::PERSON, "director"};
  CFileItemList directors;
  ASSERT_TRUE(video.List(request, directors));
  ASSERT_EQ(1, directors.Size());
  EXPECT_EQ("A Director", directors[0]->GetLabel());
}

TEST(TestDatabaseBackend, ListsThePersonsItemsWithTheirCredits)
{
  CTestLibrary library{"TestDatabaseBackendFilmography"};
  CVideoInfoTag details{
      TEST::VideoTag(library.Video(), "/videos/movies/Movie one.mkv", "Movie one")};
  SActorInfo actor;
  actor.strName = "Someone";
  actor.strRole = "A Captain";
  actor.order = 2;
  details.m_cast.push_back(actor);
  details.m_director = {"Someone"};
  const int idMovie{library.Video().SetDetailsForMovie(details, ART::Artwork{})};
  ASSERT_GT(idMovie, 0);

  CDatabaseBackend video{CDatabaseBackend::Database::VIDEO};
  ListRequest people;
  people.kind = Kind{Facet::PERSON, "actor"};
  people.of = MOVIE;
  people.parent = Node{{"database/video", MOVIE, std::to_string(idMovie)}, Kind{MOVIE}};
  CFileItemList cast;
  ASSERT_TRUE(video.List(people, cast));
  ASSERT_EQ(1, cast.Size());
  const MEDIA::ItemReference someone{*MEDIA::ReferenceOf(*cast[0])};

  ListRequest request{Request(Kind{MOVIE}, MOVIE)};
  request.parent = Node{someone, Kind{Facet::PERSON}};
  CFileItemList filmography;
  ASSERT_TRUE(video.List(request, filmography));
  ASSERT_EQ(2, filmography.Size()) << "once as actor, once as director";
  EXPECT_EQ("Movie one", filmography[0]->GetLabel());

  request.parent->kind.subtype = "actor";
  CFileItemList asActor;
  ASSERT_TRUE(video.List(request, asActor));
  ASSERT_EQ(1, asActor.Size());
  EXPECT_EQ((Credit{"actor", "A Captain", 2}), CreditOf(*asActor[0]));
}

TEST(TestDatabaseBackend, ListsAnArtistsAlbumsAndSongsWithTheirCredits)
{
  CTestLibrary library{"TestDatabaseBackendDiscography"};
  const int idSong{library.AddSong("Song one", "Album one", "Artist one")};
  ASSERT_GT(idSong, 0);
  CSong song;
  ASSERT_TRUE(library.Music().GetSong(idSong, song));
  const MEDIA::ItemReference artist{"database/music", ARTIST,
                                    std::to_string(song.artistCredits[0].GetArtistId())};

  CDatabaseBackend music{CDatabaseBackend::Database::MUSIC};
  ListRequest albums{Request(Kind{ALBUM}, ALBUM)};
  albums.parent = Node{artist, Kind{Facet::PERSON, "albumartist"}};
  CFileItemList listed;
  ASSERT_TRUE(music.List(albums, listed));
  ASSERT_EQ(1, listed.Size());
  EXPECT_EQ("albumartist", CreditOf(*listed[0])->role);

  ListRequest songs{Request(Kind{SONG}, SONG)};
  songs.parent = Node{artist, Kind{Facet::PERSON}};
  CFileItemList credited;
  ASSERT_TRUE(music.List(songs, credited));
  ASSERT_EQ(1, credited.Size());
  EXPECT_EQ("Artist", CreditOf(*credited[0])->role) << "as the music database names the role";
}

TEST(TestDatabaseBackend, StoresAUserRating)
{
  CTestLibrary library{"TestDatabaseBackendRating"};
  const int idMovie{library.AddMovie("Movie one")};
  const int idSong{library.AddSong("Song one", "Album one", "Artist one")};
  ASSERT_GT(idMovie, 0);
  ASSERT_GT(idSong, 0);
  const MEDIA::ItemReference movie{std::string{MEDIA::LOCAL_VIDEO_LIBRARY}, MOVIE,
                                   std::to_string(idMovie)};
  const MEDIA::ItemReference song{std::string{MEDIA::LOCAL_MUSIC_LIBRARY}, SONG,
                                  std::to_string(idSong)};

  CDatabaseBackend video{CDatabaseBackend::Database::VIDEO};
  CDatabaseBackend music{CDatabaseBackend::Database::MUSIC};
  ItemChanges changes;
  changes.userRating = 7;
  EXPECT_TRUE(video.UpdateItem(movie, changes));
  EXPECT_TRUE(music.UpdateItem(song, changes));
  EXPECT_EQ(7, video.GetItem(movie, {})->GetVideoInfoTag()->m_iUserRating);
  EXPECT_EQ(7, music.GetItem(song, {})->GetMusicInfoTag()->GetUserrating());

  // Not another database's item
  EXPECT_FALSE(video.UpdateItem(song, changes));
}

TEST(TestDatabaseBackend, StoresATitleAndASortTitle)
{
  CTestLibrary library{"TestDatabaseBackendTitles"};
  const int idMovie{library.AddMovie("Movie one")};
  const int idSong{library.AddSong("Song one", "Album one", "Artist one")};
  ASSERT_GT(idMovie, 0);
  const MEDIA::ItemReference movie{std::string{MEDIA::LOCAL_VIDEO_LIBRARY}, MOVIE,
                                   std::to_string(idMovie)};

  CDatabaseBackend video{CDatabaseBackend::Database::VIDEO};
  ItemChanges changes;
  changes.title = "Renamed";
  changes.sortTitle = "Sorted";
  EXPECT_TRUE(video.UpdateItem(movie, changes));
  const auto stored{video.GetItem(movie, {})};
  ASSERT_TRUE(stored);
  EXPECT_EQ("Renamed", stored->GetVideoInfoTag()->m_strTitle);
  EXPECT_EQ("Sorted", stored->GetVideoInfoTag()->m_strSortTitle);

  // Songs have no title to edit
  CDatabaseBackend music{CDatabaseBackend::Database::MUSIC};
  EXPECT_FALSE(music.UpdateItem(
      {std::string{MEDIA::LOCAL_MUSIC_LIBRARY}, SONG, std::to_string(idSong)}, changes));
}

TEST(TestDatabaseBackend, StoresThePlayStateOfAnItemOrOfItsVersion)
{
  CTestLibrary library{"TestDatabaseBackendPlayState"};
  const int idMovie{library.AddMovie("Movie one")};
  const int idSong{library.AddSong("Song one", "Album one", "Artist one")};
  const int cut{library.Video().AddVideoVersionType("Director's Cut", VideoAssetTypeOwner::USER,
                                                    VideoAssetType::VERSION)};
  CFileItem version{"/videos/movies/Movie one DC.mkv", false};
  ASSERT_TRUE(library.Video().AddVideoAsset(VideoDbContentType::MOVIES, idMovie, cut,
                                            VideoAssetType::VERSION, version));
  const MEDIA::ItemReference movie{"database/video", MOVIE, std::to_string(idMovie)};
  const MEDIA::ItemReference variant{
      "database/video", MOVIE, "variant:" + std::to_string(library.Video().GetFileId(version))};
  const MEDIA::ItemReference song{"database/music", SONG, std::to_string(idSong)};

  CDatabaseBackend video{CDatabaseBackend::Database::VIDEO};
  ItemChanges watched;
  watched.playCount = 1;
  watched.lastPlayed = CDateTime::GetCurrentDateTime();
  watched.resume.emplace();
  EXPECT_TRUE(video.UpdateItem(movie, watched));
  ItemChanges resumed;
  resumed.resume = ItemChanges::Resume{600.0, 3600.0};
  EXPECT_TRUE(video.UpdateItem(variant, resumed));

  EXPECT_EQ(1, video.GetItem(movie, {})->GetVideoInfoTag()->GetPlayCount());
  EXPECT_FALSE(video.GetItem(movie, {})->GetVideoInfoTag()->GetResumePoint().IsPartWay());
  const auto listed{video.GetItem(variant, {})};
  EXPECT_EQ(0, listed->GetVideoInfoTag()->GetPlayCount()) << "a version keeps its own";
  EXPECT_EQ(600.0, listed->GetVideoInfoTag()->GetResumePoint().timeInSeconds);

  CDatabaseBackend music{CDatabaseBackend::Database::MUSIC};
  ItemChanges played;
  played.playCount = 3;
  played.lastPlayed = CDateTime::GetCurrentDateTime();
  EXPECT_TRUE(music.UpdateItem(song, played));
  EXPECT_EQ(3, music.GetItem(song, {})->GetMusicInfoTag()->GetPlayCount());
}

TEST(TestDatabaseBackend, MarksTheEpisodesOfAShowAsAWhole)
{
  CTestLibrary library{"TestDatabaseBackendHolderPlayState"};
  const int idShow{library.AddTvShow("Show")};
  const int idPilot{library.AddEpisode(idShow, "Show", "Pilot", 1)};
  const int idSecond{library.AddEpisode(idShow, "Show", "Second", 2)};
  ASSERT_GT(idSecond, 0);
  const MEDIA::ItemReference show{"database/video", TV_SHOW, std::to_string(idShow)};
  const MEDIA::ItemReference pilot{"database/video", EPISODE, std::to_string(idPilot)};
  const MEDIA::ItemReference second{"database/video", EPISODE, std::to_string(idSecond)};

  CDatabaseBackend video{CDatabaseBackend::Database::VIDEO};
  EXPECT_TRUE(video.HandlesAsWhole(MEDIA::Capability::PROGRESS, TV_SHOW));
  EXPECT_TRUE(video.HandlesAsWhole(MEDIA::Capability::PROGRESS, VIDEO_COLLECTION));
  EXPECT_FALSE(CDatabaseBackend{CDatabaseBackend::Database::MUSIC}.HandlesAsWhole(
      MEDIA::Capability::PROGRESS, ALBUM));

  ItemChanges played;
  played.playCount = 3;
  played.lastPlayed = CDateTime::GetCurrentDateTime();
  ASSERT_TRUE(video.UpdateItem(pilot, played));
  ItemChanges resumed;
  resumed.resume = ItemChanges::Resume{600.0, 3600.0};
  ASSERT_TRUE(video.UpdateItem(second, resumed));

  ItemChanges watched;
  watched.playCount = 1;
  watched.lastPlayed = CDateTime::GetCurrentDateTime();
  watched.resume.emplace();
  EXPECT_TRUE(video.UpdateItem(show, watched));
  EXPECT_EQ(3, video.GetItem(pilot, {})->GetVideoInfoTag()->GetPlayCount())
      << "a watched episode keeps its play count";
  EXPECT_EQ(1, video.GetItem(second, {})->GetVideoInfoTag()->GetPlayCount());
  EXPECT_FALSE(video.GetItem(second, {})->GetVideoInfoTag()->GetResumePoint().IsPartWay());

  ItemChanges unwatched;
  unwatched.playCount = 0;
  unwatched.resume.emplace();
  EXPECT_TRUE(video.UpdateItem(show, unwatched));
  EXPECT_EQ(0, video.GetItem(pilot, {})->GetVideoInfoTag()->GetPlayCount());
  EXPECT_EQ(0, video.GetItem(second, {})->GetVideoInfoTag()->GetPlayCount());

  EXPECT_FALSE(video.UpdateItem(show, resumed)) << "a holder is only marked as a whole";
}

TEST(TestDatabaseBackend, RemovesAVersionOrAnItem)
{
  CTestLibrary library{"TestDatabaseBackendRemove"};
  const int idMovie{library.AddMovie("Movie one")};
  const int cut{library.Video().AddVideoVersionType("Director's Cut", VideoAssetTypeOwner::USER,
                                                    VideoAssetType::VERSION)};
  CFileItem version{"/videos/movies/Movie one DC.mkv", false};
  ASSERT_TRUE(library.Video().AddVideoAsset(VideoDbContentType::MOVIES, idMovie, cut,
                                            VideoAssetType::VERSION, version));
  const MEDIA::ItemReference movie{"database/video", MOVIE, std::to_string(idMovie)};
  const MEDIA::ItemReference variant{
      "database/video", MOVIE, "variant:" + std::to_string(library.Video().GetFileId(version))};

  CDatabaseBackend video{CDatabaseBackend::Database::VIDEO};
  EXPECT_TRUE(video.RemoveItem(variant));
  EXPECT_FALSE(video.GetItem(variant, {}));
  EXPECT_TRUE(video.GetItem(movie, {})) << "the movie keeps its other versions";
  EXPECT_TRUE(video.RemoveItem(movie));
  EXPECT_FALSE(video.GetItem(movie, {}));
}

namespace
{
namespace LIBRARY = ANNOUNCEMENT::EVENT::LIBRARY;

//! A video database backend reporting to changes it can flush and announcing to a list
class TestDatabaseBackendReports : public ::testing::Test
{
protected:
  TestDatabaseBackendReports() { m_manager.Register(m_backend); }

  std::vector<ANNOUNCEMENT::LibraryBackendEvent> Flushed()
  {
    m_changes->Flush();
    std::vector<ANNOUNCEMENT::LibraryBackendEvent> events;
    for (const auto& announcement : m_announced)
    {
      if (const auto* event = std::get_if<ANNOUNCEMENT::LibraryBackendEvent>(&announcement))
        events.push_back(*event);
    }
    return events;
  }

  CTestLibrary m_library{"TestDatabaseBackendReports"};
  CLibraryManager m_manager;
  std::vector<ANNOUNCEMENT::Announcement> m_announced;
  std::shared_ptr<CLibraryChanges> m_changes{
      std::make_shared<CLibraryChanges>(m_manager,
                                        std::chrono::milliseconds{0},
                                        [this](const ANNOUNCEMENT::Announcement& announcement)
                                        { m_announced.push_back(announcement); })};
  std::shared_ptr<CDatabaseBackend> m_backend{
      std::make_shared<CDatabaseBackend>(CDatabaseBackend::Database::VIDEO, m_changes)};
};
} // namespace

TEST_F(TestDatabaseBackendReports, AChangedItemIsListedAgainWithItsOwnPath)
{
  const int idMovie{m_library.AddMovie("Movie one")};
  ASSERT_GT(idMovie, 0);
  m_backend->Report(LIBRARY::Update{.type = MOVIE, .id = idMovie});

  const auto events{Flushed()};
  ASSERT_EQ(2u, events.size()) << "the movie, and the refresh of the sets showing it";
  const auto* update{std::get_if<LIBRARY::Update>(&events[0])};
  ASSERT_NE(nullptr, update);
  ASSERT_NE(nullptr, update->item);
  EXPECT_EQ(idMovie, update->item->GetVideoInfoTag()->m_iDbId);
  EXPECT_FALSE(update->item->GetPath().starts_with("media://")) << "local items keep their paths";
  EXPECT_EQ(std::string{MEDIA::LOCAL_VIDEO_LIBRARY}, MEDIA::ReferenceOf(*update->item)->backend);
}

TEST_F(TestDatabaseBackendReports, AVersionsChangeIsReportedForItsVariant)
{
  const int idMovie{m_library.AddMovie("Movie one")};
  const int cut{m_library.Video().AddVideoVersionType("Director's Cut", VideoAssetTypeOwner::USER,
                                                      VideoAssetType::VERSION)};
  CFileItem version{"/videos/movies/Movie one DC.mkv", false};
  ASSERT_TRUE(m_library.Video().AddVideoAsset(VideoDbContentType::MOVIES, idMovie, cut,
                                              VideoAssetType::VERSION, version));
  const int file{m_library.Video().GetFileId(version)};

  auto written{std::make_shared<CFileItem>()};
  CVideoInfoTag& tag{*written->GetVideoInfoTag()};
  tag.SetMediaType(MOVIE);
  tag.m_iDbId = idMovie;
  tag.m_iFileId = file;
  tag.GetAssetInfo().SetType(VideoAssetType::VERSION);
  m_backend->Report(LIBRARY::Update{.type = MOVIE, .id = idMovie, .item = written});

  const auto events{Flushed()};
  ASSERT_EQ(3u, events.size());
  const auto* update{std::get_if<LIBRARY::Update>(&events[0])};
  ASSERT_NE(nullptr, update);
  ASSERT_NE(nullptr, update->item);
  EXPECT_EQ((MEDIA::ItemReference{"database/video", MOVIE, "variant:" + std::to_string(file)}),
            MEDIA::ReferenceOf(*update->item));
  const auto* movie{std::get_if<LIBRARY::Update>(&events[1])};
  ASSERT_NE(nullptr, movie);
  ASSERT_NE(nullptr, movie->item);
  EXPECT_EQ((MEDIA::ItemReference{"database/video", MOVIE, std::to_string(idMovie)}),
            MEDIA::ReferenceOf(*movie->item))
      << "its movie too, which shows the progress of its versions";
}

TEST_F(TestDatabaseBackendReports, AnAnnouncedRatingAffectsOnlyTheItemsType)
{
  const int idMovie{m_library.AddMovie("Movie one", "Saga")};
  ASSERT_GT(idMovie, 0);
  CVariant changed{CVariant::VariantTypeObject};
  changed["userrating"] = 5;
  m_backend->Report(LIBRARY::Update{.type = MOVIE, .id = idMovie, .properties = changed});

  const auto events{Flushed()};
  ASSERT_EQ(1u, events.size());
  const auto* update{std::get_if<LIBRARY::Update>(&events[0])};
  ASSERT_NE(nullptr, update);
  ASSERT_EQ(1u, update->affected.size());
  EXPECT_EQ(MOVIE, update->affected[0]);
}

TEST_F(TestDatabaseBackendReports, AScanIsReportedOnceWhenItEnds)
{
  m_backend->Report(LIBRARY::ScanStarted{});
  m_backend->Report(LIBRARY::Update{.type = MOVIE, .id = 1, .added = true});
  EXPECT_TRUE(Flushed().empty()) << "nothing while the scan runs";

  m_backend->Report(LIBRARY::ScanFinished{});
  const auto events{Flushed()};
  ASSERT_EQ(1u, events.size());
  const auto* refresh{std::get_if<LIBRARY::Refresh>(&events[0])};
  ASSERT_NE(nullptr, refresh);
  EXPECT_TRUE(refresh->affected.empty()) << "everything of the backend";
}

TEST_F(TestDatabaseBackendReports, ARefreshIsReportedAsTheItemItAddedInPlaceOfTheOld)
{
  const int idMovie{m_library.AddMovie("Movie one")};
  ASSERT_GT(idMovie, 0);
  m_backend->Report(LIBRARY::Remove{.type = MOVIE, .id = idMovie - 1, .refresh = true});
  m_backend->Report(LIBRARY::Update{.type = MOVIE, .id = idMovie, .added = true, .refresh = true});
  m_backend->Report(LIBRARY::Replace{.type = MOVIE, .id = idMovie - 1, .newId = idMovie});

  const auto events{Flushed()};
  ASSERT_EQ(2u, events.size()) << "no refresh of the listings for the removal and the addition";
  const auto* holding{std::get_if<LIBRARY::Refresh>(&events[1])};
  ASSERT_NE(nullptr, holding);
  EXPECT_EQ(std::vector<MEDIA::MediaType>{VIDEO_COLLECTION}, holding->affected)
      << "only the sets showing it";
  const auto* update{std::get_if<LIBRARY::Update>(&events[0])};
  ASSERT_NE(nullptr, update);
  ASSERT_NE(nullptr, update->item);
  EXPECT_EQ((MEDIA::ItemReference{"database/video", MOVIE, std::to_string(idMovie)}),
            MEDIA::ReferenceOf(*update->item));
  EXPECT_EQ((MEDIA::ItemReference{"database/video", MOVIE, std::to_string(idMovie - 1)}),
            update->replaces);
}

TEST_F(TestDatabaseBackendReports, ARefreshThatRemovedTheItemIsReportedAsARemoval)
{
  m_backend->Report(LIBRARY::Remove{.type = MOVIE, .id = 5, .refresh = true});
  m_backend->Report(LIBRARY::Replace{.type = MOVIE, .id = 5});

  const auto events{Flushed()};
  ASSERT_EQ(1u, events.size());
  const auto* refresh{std::get_if<LIBRARY::Refresh>(&events[0])};
  ASSERT_NE(nullptr, refresh);
  EXPECT_FALSE(refresh->affected.empty());
}

TEST_F(TestDatabaseBackendReports, AFileOfNoLibraryIsntReported)
{
  m_backend->Report(LIBRARY::Update{.type = MOVIE, .id = -1});
  EXPECT_TRUE(Flushed().empty());
}

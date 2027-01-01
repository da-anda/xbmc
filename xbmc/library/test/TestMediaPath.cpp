/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "URL.h"
#include "library/LibraryNode.h"
#include "library/MediaPath.h"
#include "utils/URIUtils.h"

#include <gtest/gtest.h>

using namespace KODI;
using namespace KODI::LIBRARIES;
using Level = CMediaPath::Level;
using enum MEDIA::TYPE;

namespace
{
CMediaPath Parsed(std::string_view path)
{
  const std::optional<CMediaPath> parsed{CMediaPath::Parse(path)};
  EXPECT_TRUE(parsed) << path;
  return parsed.value_or(CMediaPath{});
}

//! The paths going up from \p path leads to, up to the root
std::vector<std::string> GoingUp(std::string path)
{
  std::vector<std::string> paths;
  std::string parent;
  while (URIUtils::GetParentPath(path, parent) && paths.size() < 10)
  {
    paths.push_back(parent);
    path = parent;
  }
  return paths;
}
} // namespace

TEST(TestMediaPath, Levels)
{
  EXPECT_EQ(Level::ROOT, Parsed("media://").GetLevel());
  EXPECT_EQ(Level::BACKENDS, Parsed("media://backends/").GetLevel());
  EXPECT_EQ(Level::INSTANCE, Parsed("media://backends/library.backend.test/srv1/").GetLevel());
  EXPECT_EQ(Level::CONTENT,
            Parsed("media://backends/library.backend.test/srv1/content/").GetLevel());
  EXPECT_EQ(Level::VIEWS, Parsed("media://backends/library.backend.test/srv1/views/").GetLevel());
  EXPECT_EQ(Level::SECTION, Parsed("media://backends/p/i/content/movies/").GetLevel());
  EXPECT_EQ(Level::NODE, Parsed("media://backends/p/i/content/movies/category/genre/").GetLevel());
  EXPECT_EQ(Level::NODE,
            Parsed("media://backends/p/i/content/movies/category/genre/g1/").GetLevel());
  EXPECT_EQ(Level::ITEM, Parsed("media://backends/p/i/items/tvshow/s1/").GetLevel());
}

TEST(TestMediaPath, Invalid)
{
  EXPECT_FALSE(CMediaPath::Parse("videodb://movies/"));
  EXPECT_FALSE(CMediaPath::Parse("media://nosuchsection/"));
  // As below an instance, a node with an identity isn't reached below its combined listing
  EXPECT_FALSE(CMediaPath::Parse("media://tvshows/tvshow/s1/"));
  // A name doesn't tell one person from another
  EXPECT_FALSE(CMediaPath::Parse("media://movies/actors/Bob%20Actor/"));
  EXPECT_FALSE(CMediaPath::Parse("media://backends/provider/"));
  EXPECT_FALSE(CMediaPath::Parse("media://backends/provider/1/other/"));
  EXPECT_FALSE(CMediaPath::Parse("media://backends/p/i/content/nosuchsection/"));
  EXPECT_FALSE(CMediaPath::Parse("media://backends/p/i/content/movies/nosuchnode/"));
  EXPECT_FALSE(CMediaPath::Parse("media://backends/p/i/items/movie/"));
  EXPECT_FALSE(CMediaPath::Parse("media://backends/p/i/items/tvshow/s1/se1/"));
  // A node with an identity isn't reached below its listing
  EXPECT_FALSE(CMediaPath::Parse("media://backends/p/i/content/tvshows/tvshow/s1/"));
}

TEST(TestMediaPath, Parts)
{
  const CMediaPath value{
      Parsed("media://backends/library.backend.test/srv1/content/movies/category/genre/"
             "Science%20Fiction/")};
  EXPECT_EQ("library.backend.test/srv1", value.GetBackend());
  EXPECT_EQ("movies", value.GetSection());
  EXPECT_EQ("category", value.GetNode());
  EXPECT_EQ("genre", value.GetSubtype());
  EXPECT_EQ("Science Fiction", value.GetId());

  const CMediaPath item{Parsed("media://backends/p/i/items/season/a%2Fb/")};
  EXPECT_EQ("season", item.GetType());
  EXPECT_EQ("a/b", item.GetId());
}

TEST(TestMediaPath, RoundTrip)
{
  for (const char* path :
       {"media://", "media://backends/", "media://backends/p/i/", "media://backends/p/i/content/",
        "media://backends/p/i/content/movies/movie/",
        "media://backends/p/i/content/movies/category/genre/Science%20Fiction/",
        "media://backends/p/i/items/tvshow/s1/", "media://backends/p/i/views/"})
  {
    EXPECT_EQ(path, Parsed(path).ToString());
  }
}

TEST(TestMediaPath, Filter)
{
  CMediaPath path{CMediaPath::OfBackend("p/i", "movies", "movie")};
  path.SetFilter(R"({"type":"movies"})");
  const CMediaPath parsed{Parsed(path.ToString())};
  EXPECT_EQ(R"({"type":"movies"})", parsed.GetFilter());
  EXPECT_EQ("movie", parsed.GetNode());
}

TEST(TestMediaPath, IdentityPathsDontDependOnTheListing)
{
  EXPECT_EQ("media://backends/p/i/items/tvshow/s1/",
            CMediaPath::IdentityPath({"p/i", TV_SHOW, "s1"}, true));
  EXPECT_EQ("media://backends/p/i/items/movie/m%201",
            CMediaPath::IdentityPath({"p/i", MOVIE, "m 1"}, false));
}

TEST(TestMediaPath, ABackendsOwnTypeHasAnIdentityPath)
{
  const MEDIA::ItemReference rom{"p/i", MEDIA::MediaType::Of("x-rom"), "r1"};
  ASSERT_TRUE(CMediaPath::HasIdentityPath(rom.type));
  EXPECT_EQ("media://backends/p/i/items/x-rom/r1", CMediaPath::IdentityPath(rom, false));

  const CMediaPath path{Parsed("media://backends/p/i/items/x-rom/r1")};
  EXPECT_EQ(Level::ITEM, path.GetLevel());
  EXPECT_EQ("x-rom", path.GetType());
  // Its children aren't known until custom types can be collections
  EXPECT_FALSE(path.ToRequest());

  // A name that is neither Kodi's nor a backend's own type
  EXPECT_FALSE(CMediaPath::Parse("media://backends/p/i/items/rom/r1"));
}

TEST(TestMediaPath, ArtChoicesAreBelowTheItem)
{
  const MEDIA::ItemReference movie{"p/i", MOVIE, "m 1"};
  EXPECT_EQ("media://backends/p/i/items/movie/m%201/artchoices/poster/",
            CMediaPath::ArtChoicesPath(movie, "poster"));
  EXPECT_EQ("media://backends/p/i/items/movie/m%201/artchoices/poster/tmdb%2f2/",
            CMediaPath::ArtChoicesPath(movie, "poster", "tmdb/2"));

  const CMediaPath path{
      Parsed("media://backends/p/i/items/movie/m%201/artchoices/poster/tmdb%2f2/")};
  EXPECT_EQ(Level::ART_CHOICES, path.GetLevel());
  EXPECT_EQ("p/i", path.GetBackend());
  EXPECT_EQ("movie", path.GetType());
  EXPECT_EQ("m 1", path.GetId());
  EXPECT_EQ("poster", path.GetArtType());
  EXPECT_EQ("tmdb/2", path.GetArtFolder());
  EXPECT_FALSE(path.ToRequest());
  EXPECT_EQ("", Parsed("media://backends/p/i/items/movie/m1/artchoices/poster/").GetArtFolder());

  EXPECT_FALSE(CMediaPath::Parse("media://backends/p/i/items/movie/m1/artchoices/"));
  EXPECT_FALSE(CMediaPath::Parse("media://backends/p/i/items/movie/m1/art/poster/"));
  EXPECT_FALSE(CMediaPath::Parse("media://backends/p/i/items/movie/m1/artchoices/poster/f/g/"));
}

TEST(TestMediaPath, TheNodesOfATypeWithinANodeAreListedRecursively)
{
  const MEDIA::ItemReference show{"p/i", TV_SHOW, "s 1"};
  EXPECT_EQ("media://backends/p/i/items/tvshow/s%201/within/episode/",
            CMediaPath::WithinPath(show, EPISODE));

  const CMediaPath path{Parsed("media://backends/p/i/items/tvshow/s%201/within/episode/")};
  EXPECT_EQ(Level::ITEM, path.GetLevel());
  EXPECT_EQ("episode", path.GetWithin());
  EXPECT_EQ("s 1", path.GetId());
  EXPECT_EQ("", Parsed("media://backends/p/i/items/tvshow/s1/").GetWithin());

  const std::optional<ListRequest> request{path.ToRequest()};
  ASSERT_TRUE(request);
  EXPECT_EQ(Kind{EPISODE}, request->kind);
  EXPECT_EQ(MEDIA::MediaType{EPISODE}, request->of);
  EXPECT_EQ((Node{show, Kind{TV_SHOW}}), request->parent);
  EXPECT_TRUE(request->recursive);
  EXPECT_FALSE(Parsed("media://backends/p/i/items/tvshow/s1/").ToRequest()->recursive);
  EXPECT_EQ((ListingContext{MEDIA::MediaSection::VIDEO, "episode", "tvshow"}),
            path.ToListingContext());

  const std::optional<ListRequest> songs{
      Parsed("media://backends/p/i/items/artist/a1/within/song/").ToRequest()};
  ASSERT_TRUE(songs);
  EXPECT_EQ(Kind{SONG}, songs->kind);
  EXPECT_TRUE(songs->recursive);

  EXPECT_FALSE(CMediaPath::Parse("media://backends/p/i/items/tvshow/s1/within/"));
  EXPECT_FALSE(CMediaPath::Parse("media://backends/p/i/items/tvshow/s1/within/unknown/"));
  EXPECT_FALSE(CMediaPath::Parse("media://backends/p/i/items/tvshow/s1/episodes/"));
}

TEST(TestMediaPath, TheVariantsOfAnItemAreBelowIt)
{
  const MEDIA::ItemReference movie{"p/i", MOVIE, "m 1"};
  EXPECT_EQ("media://backends/p/i/items/movie/m%201/variant/", CMediaPath::VariantsPath(movie));

  const CMediaPath variants{Parsed("media://backends/p/i/items/movie/m%201/variant/")};
  EXPECT_EQ(Level::ITEM, variants.GetLevel());
  EXPECT_TRUE(variants.IsVariants());
  EXPECT_EQ("m 1", variants.GetId());
  const std::optional<ListRequest> request{variants.ToRequest()};
  ASSERT_TRUE(request) << "the item, with its variants in its place";
  EXPECT_EQ(Kind{MOVIE}, request->kind);
  EXPECT_EQ(std::vector<std::string>{"m 1"}, request->ids);
  EXPECT_EQ((std::set<Detail>{Detail::VARIANTS, Detail::STREAM_DETAILS}), request->details)
      << "the variants with their streams";
  EXPECT_FALSE(request->parent);

  EXPECT_FALSE(CMediaPath::Parse("media://backends/p/i/items/movie/m1/variant/dc"))
      << "a variant has an identity path of its own, not one below its item";

  const std::optional<ListingContext> context{variants.ToListingContext()};
  ASSERT_TRUE(context);
  EXPECT_EQ((ListingContext{MEDIA::MediaSection::VIDEO, "movie", "movie"}), *context)
      << "the variants of an item are below it, of its type";
  const std::optional<LibraryListing> listing{CLibrarySortOptions::Get(*context)};
  ASSERT_TRUE(listing);
  EXPECT_EQ("videonavversions", listing->viewState) << "viewed as a movie's versions";
  EXPECT_EQ(SortBy::LABEL, listing->sortBy);

  EXPECT_EQ("videonavversions",
            CLibrarySortOptions::Get(
                *Parsed("media://backends/p/i/items/episode/e1/variant/").ToListingContext())
                ->viewState)
      << "any video's variants";

  const std::optional<ListingContext> songs{
      Parsed("media://backends/p/i/items/song/s1/variant/").ToListingContext()};
  ASSERT_TRUE(songs);
  EXPECT_EQ("song", songs->parent);
  EXPECT_EQ(CLibrarySortOptions::Get({MEDIA::MediaSection::MUSIC, "song"})->sortOptions.size(),
            CLibrarySortOptions::Get(*songs)->sortOptions.size())
      << "a type without an entry for its variants takes its own";
}

TEST(TestMediaPath, TheExtrasAndRelatedItemsOfAnItemAreBelowIt)
{
  const MEDIA::ItemReference movie{"p/i", MOVIE, "m1"};
  EXPECT_EQ("media://backends/p/i/items/movie/m1/extra/",
            CMediaPath::RelatedPath(movie, Relation{true}));
  EXPECT_EQ("media://backends/p/i/items/movie/m1/related/sequel/",
            CMediaPath::RelatedPath(movie, Relation{false, "sequel"}));

  const CMediaPath extras{Parsed("media://backends/p/i/items/movie/m1/extra/")};
  EXPECT_EQ(Level::ITEM, extras.GetLevel());
  EXPECT_EQ(Relation{true}, extras.GetRelation());
  const std::optional<ListRequest> request{extras.ToRequest()};
  ASSERT_TRUE(request);
  EXPECT_EQ(Kind{EXTRA}, request->kind);
  EXPECT_EQ((Node{{"p/i", MOVIE, "m1"}, Kind{MOVIE}}), request->parent) << "the item is the parent";
  EXPECT_EQ(Relation{true}, request->relation);

  const CMediaPath trailers{Parsed("media://backends/p/i/items/movie/m1/extra/trailer/")};
  EXPECT_EQ((Relation{true, "trailer"}), trailers.GetRelation());
  EXPECT_EQ("media://backends/p/i/items/movie/m1/extra/trailer/", trailers.ToString());

  const std::optional<ListRequest> related{
      Parsed("media://backends/p/i/items/movie/m1/related/").ToRequest()};
  ASSERT_TRUE(related);
  EXPECT_EQ(Kind{}, related->kind) << "related items can be of any type";
  EXPECT_EQ(Relation{false}, related->relation);

  EXPECT_FALSE(CMediaPath::Parse("media://backends/p/i/items/movie/m1/extra/sequel/"))
      << "a type that isn't owned lists no extras";
  EXPECT_FALSE(CMediaPath::Parse("media://backends/p/i/items/movie/m1/related/trailer/"));
  EXPECT_FALSE(CMediaPath::Parse("media://backends/p/i/items/movie/m1/related/x-unknown/"));
  EXPECT_FALSE(CMediaPath::Parse("media://backends/p/i/items/movie/m1/extra/trailer/more/"));

  // Extras have identity paths; a folder of them lists its extras and folders
  EXPECT_EQ("media://backends/p/i/items/extra/x1",
            CMediaPath::IdentityPath({"p/i", EXTRA, "x1"}, false));
  const std::optional<ListRequest> folder{
      Parsed("media://backends/p/i/items/extrafolder/f1/").ToRequest()};
  ASSERT_TRUE(folder);
  EXPECT_EQ(Kind{EXTRA}, folder->kind);
  EXPECT_EQ((Node{{"p/i", EXTRA_FOLDER, "f1"}, Kind{EXTRA_FOLDER}}), folder->parent);
  EXPECT_FALSE(folder->relation);

  const std::optional<LibraryListing> listing{CLibrarySortOptions::Get(*extras.ToListingContext())};
  ASSERT_TRUE(listing);
  EXPECT_EQ(SortBy::NONE, listing->sortBy) << "extras in the order of their backend";
  ASSERT_TRUE(CLibrarySortOptions::Get(
      *Parsed("media://backends/p/i/items/movie/m1/related/").ToListingContext()));
}

TEST(TestMediaPath, ValuePath)
{
  const CMediaPath path{CMediaPath::OfBackend("p/i", "movies", "category").SubtypePath("genre")};
  EXPECT_EQ("media://backends/p/i/content/movies/category/genre/Action/", path.ValuePath("Action"));

  CMediaPath filtered{path};
  filtered.SetFilter(R"({"type":"movies"})");
  const CMediaPath value{Parsed(filtered.ValuePath("Action"))};
  EXPECT_EQ("Action", value.GetId());
  EXPECT_EQ(R"({"type":"movies"})", value.GetFilter());
}

TEST(TestMediaPath, RequestOfTitles)
{
  const std::optional<ListRequest> request{
      Parsed("media://backends/p/i/content/movies/movie/").ToRequest()};
  ASSERT_TRUE(request);
  EXPECT_EQ(Kind{MOVIE}, request->kind);
  EXPECT_EQ(MOVIE, request->of);
  EXPECT_FALSE(request->parent);

  // A movie has no children
  EXPECT_FALSE(Parsed("media://backends/p/i/items/movie/m1").ToRequest());
}

TEST(TestMediaPath, RequestOfValues)
{
  const std::optional<ListRequest> genres{
      Parsed("media://backends/p/i/content/movies/category/genre/").ToRequest()};
  ASSERT_TRUE(genres);
  EXPECT_EQ((Kind{Facet::CATEGORY, "genre"}), genres->kind);
  EXPECT_EQ(MOVIE, genres->of);

  const std::optional<ListRequest> ofGenre{
      Parsed("media://backends/p/i/content/movies/category/genre/g1/").ToRequest()};
  ASSERT_TRUE(ofGenre);
  EXPECT_EQ(Kind{MOVIE}, ofGenre->kind);
  EXPECT_EQ((Node{{"p/i", NONE, "g1"}, Kind{Facet::CATEGORY, "genre"}}), ofGenre->parent);

  const std::optional<ListRequest> ofYear{
      Parsed("media://backends/p/i/content/tvshows/year/1999/").ToRequest()};
  ASSERT_TRUE(ofYear);
  EXPECT_EQ(Kind{TV_SHOW}, ofYear->kind);
  EXPECT_EQ((Node{{"p/i", NONE, "1999"}, Kind{Facet::YEAR}}), ofYear->parent);

  const std::optional<ListRequest> directed{
      Parsed("media://backends/p/i/content/movies/person/p1/role/director/").ToRequest()};
  ASSERT_TRUE(directed);
  EXPECT_EQ(Kind{MOVIE}, directed->kind);
  EXPECT_EQ((Node{{"p/i", PERSON, "p1"}, Kind{Facet::PERSON, std::string{ROLE::DIRECTOR}}}),
            directed->parent);
}

TEST(TestMediaPath, APersonsItemsAreBelowThePersonNarrowedByRole)
{
  const std::optional<ListRequest> people{
      Parsed("media://backends/p/i/content/movies/person/").ToRequest()};
  ASSERT_TRUE(people);
  EXPECT_EQ(Kind{Facet::PERSON}, people->kind) << "in any role";
  EXPECT_EQ(MEDIA::MediaType{MOVIE}, people->of);

  const CMediaPath credited{Parsed("media://backends/p/i/content/movies/person/p%201/")};
  EXPECT_EQ("p 1", credited.GetId());
  EXPECT_EQ("", credited.GetSubtype());
  EXPECT_EQ((Node{{"p/i", PERSON, "p 1"}, Kind{Facet::PERSON}}), credited.ToRequest()->parent);

  const std::optional<ListRequest> roles{
      Parsed("media://backends/p/i/content/movies/role/").ToRequest()};
  ASSERT_TRUE(roles);
  EXPECT_EQ(Kind{Facet::ROLE}, roles->kind);
  EXPECT_EQ("media://backends/p/i/content/movies/role/director/",
            Parsed("media://backends/p/i/content/movies/role/").ValuePath("Director"))
      << "a role as Kodi names it";

  const CMediaPath directors{Parsed("media://backends/p/i/content/movies/role/Director/")};
  EXPECT_EQ("director", directors.GetSubtype());
  EXPECT_EQ((Kind{Facet::PERSON, "director"}), directors.ToRequest()->kind);
  EXPECT_EQ("media://backends/p/i/content/movies/person/p1/role/director/",
            directors.ValuePath("p1"))
      << "a role's people lead to their items in the role";

  EXPECT_EQ("media://movies/role/director/",
            CMediaPath::OfKind("", "movies", Kind{Facet::PERSON, "director"})->ToString());
  EXPECT_EQ("media://movies/person/",
            CMediaPath::OfKind("", "movies", Kind{Facet::PERSON})->ToString());
  EXPECT_EQ("media://backends/b/1/content/movies/person/p1/role/director/",
            Parsed("media://movies/role/director/").WithBackend("b/1").ValuePath("p1"));
  EXPECT_FALSE(CMediaPath::Parse("media://movies/person/p1/")) << "people are below their backend";
  EXPECT_FALSE(CMediaPath::Parse("media://backends/p/i/content/movies/person/p1/director/"));
  EXPECT_FALSE(CMediaPath::Parse("media://backends/p/i/content/movies/role/director/p1/"));
}

TEST(TestMediaPath, APersonHasAnIdentityPath)
{
  const MEDIA::ItemReference person{"p/i", PERSON, "p 1"};
  EXPECT_EQ("media://backends/p/i/items/person/p%201", CMediaPath::IdentityPath(person, false));
  const CMediaPath path{Parsed("media://backends/p/i/items/person/p%201")};
  EXPECT_EQ(Level::ITEM, path.GetLevel());
  EXPECT_EQ("person", path.GetType());
  EXPECT_EQ("p 1", path.GetId());
}

TEST(TestMediaPath, TheArtistsOfMusicArePeopleInRoles)
{
  const std::optional<ListRequest> roles{
      Parsed("media://backends/p/i/content/music/role/").ToRequest()};
  ASSERT_TRUE(roles);
  EXPECT_EQ(Kind{Facet::ROLE}, roles->kind);
  EXPECT_EQ(MEDIA::MediaType{ALBUM}, roles->of) << "the roles people have on music";

  const std::optional<ListRequest> composers{
      Parsed("media://backends/p/i/content/music/role/Composer/").ToRequest()};
  ASSERT_TRUE(composers);
  EXPECT_EQ((Kind{Facet::PERSON, "composer"}), composers->kind);
  EXPECT_FALSE(composers->parent);

  const std::optional<ListRequest> albums{
      Parsed("media://backends/p/i/content/music/person/a1/role/albumartist/").ToRequest()};
  ASSERT_TRUE(albums);
  EXPECT_EQ(Kind{ALBUM}, albums->kind);
  EXPECT_EQ((Node{{"p/i", PERSON, "a1"}, Kind{Facet::PERSON, "albumartist"}}), albums->parent);

  EXPECT_EQ("media://backends/p/i/content/music/role/",
            CMediaPath::OfKind("p/i", "music", Kind{Facet::ROLE})->ToString());
  EXPECT_EQ("media://music/person/",
            CMediaPath::OfKind("", "music", Kind{Facet::PERSON})->ToString())
      << "the artists in any role the rules name";
  EXPECT_EQ((ListingContext{MEDIA::MediaSection::MUSIC, "role"}),
            Parsed("media://backends/p/i/content/music/role/").ToListingContext());
  EXPECT_FALSE(CMediaPath::Parse("media://backends/p/i/content/music/artists/"));
}

TEST(TestMediaPath, ListingContextOfNodesAndItems)
{
  const auto contextOf = [](std::string_view path)
  { return Parsed(path).ToListingContext().value_or(ListingContext{}); };

  EXPECT_EQ((ListingContext{MEDIA::MediaSection::VIDEO, "movie"}),
            contextOf("media://backends/p/i/content/movies/movie/"));
  EXPECT_EQ((ListingContext{MEDIA::MediaSection::VIDEO, "actor"}),
            contextOf("media://backends/p/i/content/movies/role/actor/"));
  EXPECT_EQ((ListingContext{MEDIA::MediaSection::VIDEO, "person"}),
            contextOf("media://backends/p/i/content/movies/person/"));
  EXPECT_EQ((ListingContext{MEDIA::MediaSection::VIDEO, "movie", "year"}),
            contextOf("media://backends/p/i/content/movies/year/1999/"));
  EXPECT_EQ((ListingContext{MEDIA::MediaSection::VIDEO, "episode", "season"}),
            contextOf("media://backends/p/i/items/season/s1/"));
  EXPECT_EQ((ListingContext{MEDIA::MediaSection::MUSIC, "genre"}),
            contextOf("media://backends/p/i/content/music/category/genre/"));
  EXPECT_EQ((ListingContext{MEDIA::MediaSection::MUSIC, "song", "album"}),
            contextOf("media://backends/p/i/items/album/a1/"));
  EXPECT_FALSE(Parsed("media://backends/p/i/items/movie/m1").ToListingContext());
}

TEST(TestMediaPath, RequestOfItems)
{
  const std::optional<ListRequest> seasons{
      Parsed("media://backends/p/i/items/tvshow/s1/").ToRequest()};
  ASSERT_TRUE(seasons);
  EXPECT_EQ(Kind{SEASON}, seasons->kind);
  EXPECT_EQ((Node{{"p/i", TV_SHOW, "s1"}, Kind{TV_SHOW}}), seasons->parent);

  const std::optional<ListRequest> episodes{
      Parsed("media://backends/p/i/items/season/se1/").ToRequest()};
  ASSERT_TRUE(episodes);
  EXPECT_EQ(Kind{EPISODE}, episodes->kind);

  const std::optional<ListRequest> setMovies{
      Parsed("media://backends/p/i/items/set/c1/").ToRequest()};
  ASSERT_TRUE(setMovies);
  EXPECT_EQ(Kind{MOVIE}, setMovies->kind);

  const std::optional<ListRequest> songs{
      Parsed("media://backends/p/i/items/album/al1/").ToRequest()};
  ASSERT_TRUE(songs);
  EXPECT_EQ(Kind{SONG}, songs->kind);
}

TEST(TestMediaPath, KodisContentTypesAreVideoOrAudio)
{
  EXPECT_EQ(MediaGroup::VIDEO, CMediaPath::GroupOf("movies"));
  EXPECT_EQ(MediaGroup::VIDEO, CMediaPath::GroupOf("musicvideos"));
  EXPECT_EQ(MediaGroup::AUDIO, CMediaPath::GroupOf("music"));
  EXPECT_EQ(std::nullopt, CMediaPath::GroupOf("homevideos"));
}

TEST(TestMediaPath, Combined)
{
  const CMediaPath section{Parsed("media://movies/")};
  EXPECT_EQ(Level::SECTION, section.GetLevel());
  EXPECT_TRUE(section.IsCombined());
  EXPECT_EQ("movies", section.GetSection());

  const CMediaPath value{Parsed("media://movies/category/genre/Science%20Fiction/")};
  EXPECT_EQ(Level::NODE, value.GetLevel());
  EXPECT_TRUE(value.IsCombined());
  EXPECT_EQ("category", value.GetNode());
  EXPECT_EQ("genre", value.GetSubtype());
  EXPECT_EQ("Science Fiction", value.GetId());
  EXPECT_EQ("media://movies/category/genre/Science%20Fiction/", value.ToString());

  EXPECT_FALSE(Parsed("media://backends/p/i/content/movies/").IsCombined());
  EXPECT_EQ("media://tvshows/tvshow/", CMediaPath::Combined("tvshows", "tvshow").ToString());
  EXPECT_EQ("media://movies/year/2002/", CMediaPath::Combined("movies", "year").ValuePath("2002"));
}

TEST(TestMediaPath, RequestOfACombinedValue)
{
  const std::optional<ListRequest> request{
      Parsed("media://movies/category/genre/Drama/").ToRequest()};
  ASSERT_TRUE(request);
  EXPECT_EQ(MEDIA::TYPE::MOVIE, request->kind.type);
  ASSERT_TRUE(request->parent);
  // No backend: the value is a name, not one backend's id
  EXPECT_EQ((MEDIA::ItemReference{"", MEDIA::TYPE::NONE, "Drama"}), request->parent->reference);
}

TEST(TestMediaPath, ArtRelativeToTheServerKeepsItsPathAndQuery)
{
  const std::string path{CMediaPath::ArtPath("library.backend.jellyfin/srv-4f2a.anna",
                                             "Items/4711/Images/Primary?tag=ab")};
  EXPECT_EQ("media://backends/library.backend.jellyfin/srv-4f2a.anna/art/"
            "Items/4711/Images/Primary?tag=ab",
            path);
  EXPECT_EQ((std::pair<std::string, std::string>{"library.backend.jellyfin/srv-4f2a.anna",
                                                 "Items/4711/Images/Primary?tag=ab"}),
            CMediaPath::SplitArtPath(path));
  EXPECT_FALSE(CMediaPath::Parse(path)) << "not browsed";

  EXPECT_FALSE(CMediaPath::SplitArtPath("media://backends/library.backend.test/srv1/art/"));
  EXPECT_FALSE(CMediaPath::SplitArtPath(
      CMediaPath::IdentityPath({"library.backend.test/srv1", MEDIA::TYPE::MOVIE, "m1"}, false)));
}

TEST(TestMediaPath, AnArtPathSurvivesBeingParsedAsAURL)
{
  const std::string relative{"image/image%3A%2F%2Fsmb%253a%252f%252fnas%252fposter.jpg%2F"};
  const std::string path{CMediaPath::ArtPath("library.backend.kodi/host-8080.kodi", relative)};
  EXPECT_EQ(relative, CMediaPath::SplitArtPath(CURL{path}.Get())->second);
}

TEST(TestMediaPath, TheLabelsOfVariantsAreBelowTheirType)
{
  const CMediaPath types{Parsed("media://backends/p/i/content/movies/variant/")};
  EXPECT_EQ(Level::NODE, types.GetLevel());
  EXPECT_TRUE(types.ListsSubtypes());
  EXPECT_FALSE(types.ToRequest()) << "Kodi lists the declared types itself";
  EXPECT_EQ("media://backends/p/i/content/movies/variant/edition/",
            types.SubtypePath("edition").ToString());
  EXPECT_EQ((std::vector<std::string_view>{"edition", "release"}),
            CMediaPath::SubtypesOf("movies", Facet::VARIANT));

  const CMediaPath editions{Parsed("media://backends/p/i/content/movies/variant/edition/")};
  EXPECT_FALSE(editions.ListsSubtypes());
  EXPECT_EQ("edition", editions.GetSubtype());
  const std::optional<ListRequest> labels{editions.ToRequest()};
  ASSERT_TRUE(labels);
  EXPECT_EQ((Kind{Facet::VARIANT, "edition"}), labels->kind);
  EXPECT_EQ(MEDIA::MediaType{MOVIE}, labels->of);
  EXPECT_EQ("media://backends/p/i/content/movies/variant/edition/Director%27s%20Cut/",
            editions.ValuePath("Director's Cut"));

  const std::optional<ListRequest> cuts{
      Parsed("media://backends/p/i/content/movies/variant/edition/Director%27s%20Cut/")
          .ToRequest()};
  ASSERT_TRUE(cuts);
  EXPECT_EQ(Kind{MOVIE}, cuts->kind);
  EXPECT_EQ((Node{{"p/i", NONE, "Director's Cut"}, Kind{Facet::VARIANT, "edition"}}), cuts->parent);
  EXPECT_EQ(std::set<Detail>{Detail::VARIANTS}, cuts->details) << "the variants, in place";

  EXPECT_EQ("media://movies/variant/release/",
            CMediaPath::OfKind("", "movies", Kind{Facet::VARIANT, "release"})->ToString());
  EXPECT_FALSE(CMediaPath::OfKind("", "movies", Kind{Facet::VARIANT, "region"}))
      << "a type movies don't declare";
  EXPECT_FALSE(CMediaPath::Parse("media://backends/p/i/content/movies/variant/region/"));
  EXPECT_FALSE(CMediaPath::Parse("media://backends/p/i/content/movies/variant/edition/a/b/"));
}

TEST(TestMediaPath, CategoriesAreBelowTheirType)
{
  EXPECT_EQ((std::vector<std::string_view>{"genre", "studio", "country"}),
            CMediaPath::SubtypesOf("movies", Facet::CATEGORY));
  EXPECT_EQ((std::vector<std::string_view>{"genre"}),
            CMediaPath::SubtypesOf("music", Facet::CATEGORY))
      << "music carries record labels, moods and styles without browsing them";

  const CMediaPath types{Parsed("media://backends/p/i/content/movies/category/")};
  EXPECT_TRUE(types.ListsSubtypes());
  EXPECT_EQ(Facet::CATEGORY, types.GetFacet());
  EXPECT_FALSE(types.ToRequest()) << "Kodi lists the declared types itself";

  const std::optional<ListRequest> genres{Parsed("media://movies/category/genre/").ToRequest()};
  ASSERT_TRUE(genres);
  EXPECT_EQ((Kind{Facet::CATEGORY, "genre"}), genres->kind);
  EXPECT_EQ(MEDIA::MediaType{MOVIE}, genres->of);

  EXPECT_EQ("media://movies/category/country/",
            CMediaPath::OfKind("", "movies", Kind{Facet::CATEGORY, "country"})->ToString());
  EXPECT_FALSE(CMediaPath::OfKind("", "tvshows", Kind{Facet::CATEGORY, "country"}))
      << "a type TV shows don't carry";
  EXPECT_FALSE(CMediaPath::Parse("media://music/category/mood/")) << "carried, not browsed";
  EXPECT_FALSE(CMediaPath::Parse("media://movies/category/genre/a/b/"));
}

TEST(TestMediaPath, ASectionListsEachBrowsedCategoryTypeAsAnEntry)
{
  std::vector<std::string> entries;
  for (const CMediaPath& entry : CMediaPath::EntriesOf("", "tvshows"))
    entries.push_back(entry.ToString());
  EXPECT_EQ((std::vector<std::string>{"media://tvshows/tvshow/", "media://tvshows/category/genre/",
                                      "media://tvshows/category/studio/", "media://tvshows/year/",
                                      "media://tvshows/person/", "media://tvshows/role/",
                                      "media://tvshows/tag/", "media://tvshows/variant/"}),
            entries);
  EXPECT_EQ(135, CMediaPath::LabelOfSubtype(Facet::CATEGORY, "genre"));
}

TEST(TestMediaPath, TagsAreValuesOfTheirOwnFacet)
{
  const std::optional<ListRequest> tags{Parsed("media://movies/tag/").ToRequest()};
  ASSERT_TRUE(tags);
  EXPECT_EQ(Kind{Facet::TAG}, tags->kind);

  const std::optional<ListRequest> tagged{Parsed("media://movies/tag/Favourites/").ToRequest()};
  ASSERT_TRUE(tagged);
  EXPECT_EQ((Node{{"", NONE, "Favourites"}, Kind{Facet::TAG}}), tagged->parent);
}

TEST(TestMediaPath, ACombinedCategoryValueNamesItsExternalIds)
{
  const std::string path{
      "media://movies/category/genre/Science%20Fiction/?id=imdb%3ain0000134&id=tmdb%3a878"};
  const CMediaPath value{Parsed(path)};
  EXPECT_EQ("Science Fiction", value.GetId());
  EXPECT_EQ((MEDIA::ExternalIds{{"imdb", "in0000134"}, {"tmdb", "878"}}), value.GetExternalIds());
  EXPECT_EQ(path, value.ToString());

  const std::optional<ListRequest> request{value.ToRequest()};
  ASSERT_TRUE(request);
  ASSERT_TRUE(request->parent);
  EXPECT_EQ("Science Fiction", request->parent->reference.id);
  EXPECT_EQ(value.GetExternalIds(), request->parent->externalIds);

  CMediaPath genres{Parsed("media://movies/category/genre/")};
  genres.SetFilter(R"({"type":"movies"})");
  EXPECT_EQ(
      "media://movies/category/genre/Drama/?filter=%7b%22type%22%3a%22movies%22%7d&id=tmdb%3a18",
      genres.ValuePath("Drama", {{"tmdb", "18"}}));
}

TEST(TestMediaPath, AnIdentityPathLeadsUpToTheNodeOfItsType)
{
  EXPECT_EQ((std::vector<std::string>{"media://backends/p/i/content/tvshows/tvshow/",
                                      "media://backends/p/i/content/tvshows/",
                                      "media://backends/p/i/content/", "media://backends/p/i/",
                                      "media://backends/", "media://"}),
            GoingUp("media://backends/p/i/items/tvshow/s1/"));
  EXPECT_EQ("media://backends/p/i/content/movies/movie/",
            URIUtils::GetParentPath("media://backends/p/i/items/movie/m1"));
  // A type without a node of its own leads to its section, one of no section to the content
  EXPECT_EQ("media://backends/p/i/content/tvshows/",
            URIUtils::GetParentPath("media://backends/p/i/items/season/se1/"));
  EXPECT_EQ("media://backends/p/i/content/",
            URIUtils::GetParentPath("media://backends/p/i/items/person/a1/"));
}

TEST(TestMediaPath, AnItemsHolderPathIsThatOfTheHolderOfItsType)
{
  const MEDIA::ItemReference episode{"p/i", EPISODE, "e1"};
  EXPECT_EQ("media://backends/p/i/items/season/se1/",
            CMediaPath::HolderPathOf(episode, {{"p/i", TV_SHOW, "s1"}, {"p/i", SEASON, "se1"}}));
  EXPECT_EQ("", CMediaPath::HolderPathOf(episode, {{"p/i", TV_SHOW, "s1"}}))
      << "a show holds seasons, not episodes";
}

TEST(TestMediaPath, AnItemsRelationsAreBelowIt)
{
  const CMediaPath path{
      Parsed("media://backends/p/i/items/episode/e1/relations/?relation=set%2Csequel")};
  EXPECT_TRUE(path.IsRelations());
  EXPECT_FALSE(path.IsIdentityPath());
  EXPECT_EQ((std::vector<std::string>{"set", "sequel"}), path.GetRelationFilter());
  EXPECT_FALSE(path.ToRequest()) << "Kodi puts it together from several listings";
  EXPECT_EQ("media://backends/p/i/items/episode/e1/relations/?relation=set%2csequel",
            CMediaPath::RelationsPath({"p/i", EPISODE, "e1"}, {"set", "sequel"}));
  EXPECT_EQ("media://backends/p/i/items/tvshow/s1/relations/",
            CMediaPath::RelationsPath({"p/i", TV_SHOW, "s1"}));
  EXPECT_EQ("media://backends/p/i/items/tvshow/s1/",
            URIUtils::GetParentPath("media://backends/p/i/items/tvshow/s1/relations/"));
  EXPECT_TRUE(Parsed("media://backends/p/i/items/tvshow/s1/").IsIdentityPath());
}

TEST(TestMediaPath, AListingBelowAnItemLeadsUpToTheItemIfItIsAFolder)
{
  EXPECT_EQ("media://backends/p/i/items/tvshow/s1/",
            URIUtils::GetParentPath("media://backends/p/i/items/tvshow/s1/within/episode/"));
  EXPECT_EQ("media://backends/p/i/content/movies/movie/",
            URIUtils::GetParentPath("media://backends/p/i/items/movie/m1/variant/"));
  EXPECT_EQ("media://backends/p/i/items/movie/m1/extra/",
            URIUtils::GetParentPath("media://backends/p/i/items/movie/m1/extra/trailer/"));
  EXPECT_EQ("media://backends/p/i/content/movies/movie/",
            URIUtils::GetParentPath("media://backends/p/i/items/movie/m1/extra/"));
  EXPECT_EQ("media://backends/p/i/items/tvshow/s1/artchoices/poster/",
            URIUtils::GetParentPath("media://backends/p/i/items/tvshow/s1/artchoices/poster/f1/"));
  EXPECT_EQ("media://backends/p/i/items/tvshow/s1/",
            URIUtils::GetParentPath("media://backends/p/i/items/tvshow/s1/artchoices/poster/"));
}

TEST(TestMediaPath, ABrowsePathLeadsUpAsItIsBuilt)
{
  EXPECT_EQ((std::vector<std::string>{"media://backends/p/i/content/movies/category/genre/",
                                      "media://backends/p/i/content/movies/category/",
                                      "media://backends/p/i/content/movies/",
                                      "media://backends/p/i/content/", "media://backends/p/i/",
                                      "media://backends/", "media://"}),
            GoingUp("media://backends/p/i/content/movies/category/genre/Action/?filter=x"));
  EXPECT_EQ(
      "media://backends/p/i/content/movies/person/a1/",
      URIUtils::GetParentPath("media://backends/p/i/content/movies/person/a1/role/director/"));
  EXPECT_EQ("media://backends/p/i/content/movies/role/",
            URIUtils::GetParentPath("media://backends/p/i/content/movies/role/director/"));
  EXPECT_EQ((std::vector<std::string>{"media://movies/category/", "media://movies/", "media://"}),
            GoingUp("media://movies/category/genre/"));
}

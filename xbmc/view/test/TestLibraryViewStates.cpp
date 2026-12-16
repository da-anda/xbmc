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
#include "guilib/WindowIDs.h"
#include "music/GUIViewStateMusic.h"
#include "settings/AdvancedSettings.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "utils/ContentNames.h"
#include "utils/ItemProperties.h"
#include "utils/SortUtils.h"
#include "video/GUIViewStateVideo.h"
#include "view/ViewState.h"
#include "view/ViewStateNames.h"
#include "view/ViewStateSettings.h"

#include <array>
#include <memory>
#include <string>
#include <utility>

#include <fmt/format.h>
#include <gtest/gtest.h>

using namespace KODI;

namespace
{
constexpr std::array GLOBAL_STATES{VIEW::STATE::MUSIC_NAV_ARTISTS,
                                   VIEW::STATE::MUSIC_NAV_ALBUMS,
                                   VIEW::STATE::MUSIC_NAV_SONGS,
                                   VIEW::STATE::VIDEO_NAV_ACTORS,
                                   VIEW::STATE::VIDEO_NAV_YEARS,
                                   VIEW::STATE::VIDEO_NAV_GENRES,
                                   VIEW::STATE::VIDEO_NAV_TITLES,
                                   VIEW::STATE::VIDEO_NAV_EPISODES,
                                   VIEW::STATE::VIDEO_NAV_TVSHOWS,
                                   VIEW::STATE::VIDEO_NAV_SEASONS,
                                   VIEW::STATE::VIDEO_NAV_MUSICVIDEOS,
                                   VIEW::STATE::VIDEO_FILES,
                                   VIEW::STATE::MUSIC_FILES};

/*!
 * \brief Exposes what a view state set up: its sort methods with their label masks, the sort
 * method and view mode it starts with, and the global view state it saves to.
 */
template<class ViewState>
class Probe : public ViewState
{
public:
  explicit Probe(const CFileItemList& items) : ViewState(items) {}

  std::string Describe()
  {
    std::string text{fmt::format("view {} sort {}\n", ViewName(this->m_currentViewAsControl),
                                 this->m_currentSortMethod)};
    for (const GUIViewSortDetails& method : this->m_sortMethods)
    {
      const SortDescription& sort{method.m_sortDescription};
      const LABEL_MASKS& masks{method.m_labelMasks};
      text += fmt::format("{} {} {} {} \"{}\" \"{}\" \"{}\" \"{}\"\n", SortName(sort.sortBy),
                          sort.sortOrder == SortOrder::ASCENDING    ? "asc"
                          : sort.sortOrder == SortOrder::DESCENDING ? "desc"
                                                                    : "none",
                          static_cast<int>(sort.sortAttributes), method.m_buttonLabel,
                          masks.m_strLabelFile, masks.m_strLabel2File, masks.m_strLabelFolder,
                          masks.m_strLabel2Folder);
    }
    this->SaveViewState();
    text += fmt::format("saves to {}\n", m_savedTo);
    return text;
  }

protected:
  void SaveViewToDb(const std::string& path, int windowID, CViewState* viewState) override
  {
    m_savedTo = "the listing only";
    for (const char* name : GLOBAL_STATES)
    {
      if (viewState == CViewStateSettings::GetInstance().Get(name))
        m_savedTo = name;
    }
  }

private:
  static std::string SortName(SortBy sortBy)
  {
    const std::string& name{SortUtils::SortMethodToString(sortBy)};
    return name.empty() ? std::to_string(static_cast<int>(sortBy)) : name;
  }

  static std::string ViewName(int viewMode)
  {
    if (viewMode == DEFAULT_VIEW_LIST)
      return "list";
    for (size_t i = 0; i < GLOBAL_STATES.size(); ++i)
    {
      if (viewMode == static_cast<int>(1000 + i))
        return GLOBAL_STATES[i];
    }
    return std::to_string(viewMode);
  }

  std::string m_savedTo{"nothing"};
};

std::unique_ptr<CFileItemList> Listing(const std::string& path, const std::string& content = {})
{
  auto items{std::make_unique<CFileItemList>(path)};
  items->SetContent(content);
  return items;
}

//! A smart playlist whose order is \p sortBy, ascending
std::unique_ptr<CFileItemList> PlaylistListing(const std::string& path,
                                               const std::string& content,
                                               SortBy sortBy)
{
  auto items{Listing(path, content)};
  items->SetProperty(ITEM::PROPERTY::SORT_ORDER, static_cast<int>(sortBy));
  items->SetProperty(ITEM::PROPERTY::SORT_ASCENDING, true);
  return items;
}

//! A listing whose first item is a music video of the video database
std::unique_ptr<CFileItemList> MusicVideoListing(const std::string& path)
{
  auto items{Listing(path)};
  items->Add(std::make_shared<CFileItem>("videodb://musicvideos/titles/5", false));
  return items;
}

template<class ViewState>
std::string Describe(const CFileItemList& items)
{
  return Probe<ViewState>(items).Describe();
}
} // namespace

/*!
 * \brief Pins the sort methods, label masks, defaults and global view states of the library
 * listings, so moving them elsewhere keeps every listing as it is.
 *
 * Every global view state gets a view mode of its own (1000 + its index) and a descending sort by date added, so the output shows which state a listing reads.
 */
class TestLibraryViewStates : public testing::Test
{
protected:
  void SetUp() override
  {
    const auto settings{CServiceBroker::GetSettingsComponent()->GetSettings()};
    m_ignoreArticles = settings->GetBool(CSettings::SETTING_FILELISTS_IGNORETHEWHENSORTING);
    m_artistSortName = settings->GetBool(CSettings::SETTING_MUSICLIBRARY_USEARTISTSORTNAME);
    m_originalDate = settings->GetBool(CSettings::SETTING_MUSICLIBRARY_USEORIGINALDATE);
    m_showParent = settings->GetBool(CSettings::SETTING_FILELISTS_SHOWPARENTDIRITEMS);
    m_trackFormat = settings->GetString(CSettings::SETTING_MUSICFILES_TRACKFORMAT);
    m_libraryTrackFormat = settings->GetString(CSettings::SETTING_MUSICFILES_LIBRARYTRACKFORMAT);
    m_albumFormat =
        CServiceBroker::GetSettingsComponent()->GetAdvancedSettings()->m_strMusicLibraryAlbumFormat;

    SetSettings(true, "TRACK", "LIBRARYTRACK", false, "ALBUM");
    settings->SetBool(CSettings::SETTING_FILELISTS_SHOWPARENTDIRITEMS, false);

    for (size_t i = 0; i < GLOBAL_STATES.size(); ++i)
    {
      CViewState* state{CViewStateSettings::GetInstance().Get(GLOBAL_STATES[i])};
      m_states.emplace_back(*state);
      state->m_viewMode = static_cast<int>(1000 + i);
      state->m_sortDescription.sortBy = SortBy::DATE_ADDED;
      state->m_sortDescription.sortOrder = SortOrder::DESCENDING;
    }
  }

  void TearDown() override
  {
    const auto settings{CServiceBroker::GetSettingsComponent()->GetSettings()};
    settings->SetBool(CSettings::SETTING_FILELISTS_IGNORETHEWHENSORTING, m_ignoreArticles);
    settings->SetBool(CSettings::SETTING_MUSICLIBRARY_USEARTISTSORTNAME, m_artistSortName);
    settings->SetBool(CSettings::SETTING_MUSICLIBRARY_USEORIGINALDATE, m_originalDate);
    settings->SetBool(CSettings::SETTING_FILELISTS_SHOWPARENTDIRITEMS, m_showParent);
    settings->SetString(CSettings::SETTING_MUSICFILES_TRACKFORMAT, m_trackFormat);
    settings->SetString(CSettings::SETTING_MUSICFILES_LIBRARYTRACKFORMAT, m_libraryTrackFormat);
    CServiceBroker::GetSettingsComponent()->GetAdvancedSettings()->m_strMusicLibraryAlbumFormat =
        m_albumFormat;

    for (size_t i = 0; i < GLOBAL_STATES.size(); ++i)
      *CViewStateSettings::GetInstance().Get(GLOBAL_STATES[i]) = m_states[i];
  }

  //! Sets the settings the library listings read
  static void SetSettings(bool sortSettings,
                          const std::string& trackFormat,
                          const std::string& libraryTrackFormat,
                          bool originalDate,
                          const std::string& albumFormat)
  {
    const auto settings{CServiceBroker::GetSettingsComponent()->GetSettings()};
    settings->SetBool(CSettings::SETTING_FILELISTS_IGNORETHEWHENSORTING, sortSettings);
    settings->SetBool(CSettings::SETTING_MUSICLIBRARY_USEARTISTSORTNAME, sortSettings);
    settings->SetBool(CSettings::SETTING_MUSICLIBRARY_USEORIGINALDATE, originalDate);
    settings->SetString(CSettings::SETTING_MUSICFILES_TRACKFORMAT, trackFormat);
    settings->SetString(CSettings::SETTING_MUSICFILES_LIBRARYTRACKFORMAT, libraryTrackFormat);
    CServiceBroker::GetSettingsComponent()->GetAdvancedSettings()->m_strMusicLibraryAlbumFormat =
        albumFormat;
  }

private:
  bool m_ignoreArticles{false};
  bool m_artistSortName{false};
  bool m_originalDate{false};
  bool m_showParent{false};
  std::string m_trackFormat;
  std::string m_libraryTrackFormat;
  std::string m_albumFormat;
  std::vector<CViewState> m_states;
};

TEST_F(TestLibraryViewStates, VideoDatabaseNodes)
{
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://movies/titles/")),
            R"(view videonavtitles sort 7
sorttitle asc 1 556 "%T" "%R" "%T" "%R"
originaltitle asc 1 20376 "%T" "%R" "%T" "%R"
year asc 0 562 "%T" "%Y" "%T" "%Y"
rating desc 0 563 "%T" "%R" "%T" "%R"
userrating desc 0 38018 "%T" "%r" "%T" "%r"
mpaa asc 0 20074 "%T" "%O" "" ""
time asc 0 180 "%T" "%D" "" ""
dateadded desc 0 570 "%T" "%a" "%T" "%a"
lastplayed desc 0 568 "%T" "%p" "%T" "%p"
playcount desc 0 567 "%T" "%V" "%T" "%V"
saves to videonavtitles
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://movies/sets/1/")),
            R"(view videonavtitles sort 0
year asc 0 562 "%T" "%Y" "" ""
sorttitle asc 1 556 "%T" "%R" "" ""
originaltitle asc 1 20376 "%T" "%R" "" ""
rating desc 0 563 "%T" "%R" "%T" "%R"
userrating desc 0 38018 "%T" "%r" "%T" "%r"
mpaa asc 0 20074 "%T" "%O" "" ""
time asc 0 180 "%T" "%D" "" ""
dateadded asc 0 570 "%T" "%a" "%T" "%a"
lastplayed desc 0 568 "%T" "%p" "%T" "%p"
playcount desc 0 567 "%T" "%V" "%T" "%V"
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://movies/genres/1/")),
            R"(view videonavtitles sort 7
sorttitle asc 1 556 "%T" "%R" "%T" "%R"
originaltitle asc 1 20376 "%T" "%R" "%T" "%R"
year asc 0 562 "%T" "%Y" "%T" "%Y"
rating desc 0 563 "%T" "%R" "%T" "%R"
userrating desc 0 38018 "%T" "%r" "%T" "%r"
mpaa asc 0 20074 "%T" "%O" "" ""
time asc 0 180 "%T" "%D" "" ""
dateadded desc 0 570 "%T" "%a" "%T" "%a"
lastplayed desc 0 568 "%T" "%p" "%T" "%p"
playcount desc 0 567 "%T" "%V" "%T" "%V"
saves to videonavtitles
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://movies/genres/")),
            R"(view videonavgenres sort 0
label desc 0 551 "%T" "%R" "%L" ""
saves to videonavgenres
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://movies/countries/")),
            R"(view videonavgenres sort 0
label desc 0 551 "%T" "%R" "%L" ""
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://movies/studios/")),
            R"(view videonavgenres sort 0
label desc 0 551 "%T" "%R" "%L" ""
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://movies/tags/")),
            R"(view videonavgenres sort 0
label desc 1 551 "%T" "" "%T" ""
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://movies/actors/")),
            R"(view videonavactors sort 0
label desc 0 551 "%T" "%R" "%L" ""
49 asc 0 38026 "%T" "%c" "%L" "%c"
saves to videonavactors
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://movies/directors/")),
            R"(view videonavactors sort 0
label desc 0 551 "%T" "%R" "%L" ""
49 asc 0 38026 "%T" "%c" "%L" "%c"
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://movies/years/")),
            R"(view videonavyears sort 0
label desc 0 562 "%T" "%R" "%L" ""
saves to videonavyears
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://movies/sets/")),
            R"(view videonavgenres sort 0
label desc 1 551 "%T" "%R" "%T" "%R"
sorttitle asc 1 556 "%T" "%R" "%T" "%R"
year asc 0 562 "%T" "%Y" "%T" "%Y"
rating desc 0 563 "%T" "%R" "%T" "%R"
dateadded asc 0 570 "%T" "%a" "%T" "%a"
playcount desc 0 567 "%T" "%V" "%T" "%V"
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://movies/videoversions/")),
            R"(view videonavgenres sort 0
label desc 1 551 "%T" "" "%T" ""
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://tvshows/titles/")),
            R"(view videonavtvshows sort 0
sorttitle desc 1 556 "%T" "%M" "%T" "%M"
originaltitle asc 1 20376 "%T" "%M" "%T" "%M"
totalepisodes asc 1 20360 "%L" "%M" "%L" "%M"
lastplayed desc 1 568 "%T" "%p" "%T" "%p"
dateadded asc 1 570 "%T" "%a" "%T" "%a"
year asc 1 562 "%L" "%Y" "%L" "%Y"
rating desc 1 563 "%T" "%R" "%T" "%R"
userrating desc 1 38018 "%T" "%r" "%T" "%r"
saves to videonavtvshows
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://tvshows/titles/1/")),
            R"(view videonavseasons sort 0
season desc 0 20373 "%L" "" "%L" ""
saves to videonavseasons
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://tvshows/titles/1/2/")),
            R"(view videonavepisodes sort 0
episode desc 0 20359 "%E. %T" "%R" "" ""
rating desc 0 563 "%E. %T" "%R" "" ""
userrating desc 0 38018 "%E. %T" "%r" "" ""
mpaa asc 0 20074 "%E. %T" "%O" "" ""
productioncode asc 0 20368 "%E. %T" "%P" "%E. %T" "%P"
date desc 0 552 "%E. %T" "%J" "%E. %T" "%J"
playcount desc 0 567 "%E. %T" "%V" "" ""
label asc 1 551 "%T" "%R" "" ""
saves to videonavepisodes
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://tvshows/titles/1/-1/")),
            R"(view videonavepisodes sort 0
episode desc 0 20359 "%H. %T" "%R" "" ""
rating desc 0 563 "%H. %T" "%R" "" ""
userrating desc 0 38018 "%H. %T" "%r" "" ""
mpaa asc 0 20074 "%H. %T" "%O" "" ""
productioncode asc 0 20368 "%H. %T" "%P" "%H. %T" "%P"
date desc 0 552 "%H. %T" "%J" "%H. %T" "%J"
playcount desc 0 567 "%H. %T" "%V" "" ""
label asc 1 551 "%T" "%R" "" ""
saves to videonavepisodes
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://inprogresstvshows/")),
            R"(view videonavtvshows sort 0
sorttitle desc 1 556 "%T" "%M" "%T" "%M"
originaltitle asc 1 20376 "%T" "%M" "%T" "%M"
totalepisodes asc 1 20360 "%L" "%M" "%L" "%M"
lastplayed desc 1 568 "%T" "%p" "%T" "%p"
dateadded asc 1 570 "%T" "%a" "%T" "%a"
year asc 1 562 "%L" "%Y" "%L" "%Y"
rating desc 1 563 "%T" "%R" "%T" "%R"
userrating desc 1 38018 "%T" "%r" "%T" "%r"
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://recentlyaddedmovies/")),
            R"(view videonavtitles sort 0
0 none 0 552 "%T" "%R" "" ""
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://recentlyaddedepisodes/")),
            R"(view videonavepisodes sort 0
0 none 0 552 "%Z - %H. %T" "%R" "" ""
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://recentlyaddedmusicvideos/")),
            R"(view videonavmusicvideos sort 0
0 none 0 552 "%A - %T" "%Y" "" ""
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://musicvideos/titles/")),
            R"(view videonavmusicvideos sort 6
label asc 1 551 "%T - %A" "%Y" "" ""
album asc 1 558 "%B - %T - %A" "%Y" "" ""
artist asc 1 557 "%A - %T" "%Y" "" ""
artistyear asc 1 578 "%A - %T" "%Y" "" ""
year asc 0 562 "%T - %A" "%Y" "" ""
time asc 0 180 "%T - %A" "%D" "" ""
dateadded desc 0 570 "%T - %A" "%a" "" ""
playcount desc 0 567 "%T - %A" "%V" "" ""
mpaa asc 0 20074 "%T - %A" "%O" "" ""
userrating desc 0 38018 "%T - %A" "%r" "" ""
track asc 0 554 "TRACK" "%N" "" ""
saves to videonavmusicvideos
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://musicvideos/albums/")),
            R"(view videonavgenres sort 0
label desc 0 551 "%T" "%R" "%L" ""
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://musicvideos/artists/")),
            R"(view videonavactors sort 0
label desc 0 551 "%T" "%R" "%L" ""
49 asc 0 38026 "%T" "%c" "%L" "%c"
saves to videonavactors
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://musicvideos/directors/")),
            R"(view videonavactors sort 0
label desc 0 551 "%T" "%R" "%L" ""
49 asc 0 38026 "%T" "%c" "%L" "%c"
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://")),
            R"(view list sort 0
0 none 0 551 "%F" "%I" "%L" ""
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://movies/")),
            R"(view list sort 0
0 none 0 551 "%F" "%I" "%L" ""
saves to the listing only
)");
}

TEST_F(TestLibraryViewStates, MusicDatabaseNodes)
{
  EXPECT_EQ(Describe<CGUIViewStateMusicDatabase>(*Listing("musicdb://genres/")),
            R"(view list sort 0
genre asc 0 515 "%F" "" "%G" ""
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicDatabase>(*Listing("musicdb://roles/")),
            R"(view list sort 0
0 none 0 576 "%F" "" "%G" ""
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicDatabase>(*Listing("musicdb://years/")),
            R"(view list sort 0
label asc 0 562 "%F" "" "%Y" ""
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicDatabase>(*Listing("musicdb://artists/")),
            R"(view musicnavartists sort 0
artist desc 5 557 "%F" "" "%A" ""
dateadded asc 5 570 "%F" "" "%A" "%a"
saves to musicnavartists
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicDatabase>(*Listing("musicdb://albums/")),
            R"(view musicnavalbums sort 6
album asc 5 558 "%F" "" "ALBUM" "%A"
artist asc 5 557 "%F" "" "ALBUM" "%A"
artistyear asc 5 578 "%F" "" "ALBUM" "%A / %Y"
totaldiscs asc 5 38077 "%F" "" "ALBUM" "%b"
year asc 0 562 "%F" "" "ALBUM" "%Y"
originaldate asc 5 38079 "%F" "" "ALBUM" "%e"
dateadded desc 5 570 "%F" "" "ALBUM" "%a"
playcount desc 0 567 "%F" "" "ALBUM" "%V"
lastplayed desc 0 568 "%F" "" "ALBUM" "%p"
rating desc 0 563 "%F" "" "ALBUM" "%R"
userrating desc 0 38018 "%F" "" "ALBUM" "%r"
saves to musicnavalbums
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicDatabase>(*Listing("musicdb://compilations/")),
            R"(view musicnavalbums sort 6
album asc 5 558 "%F" "" "ALBUM" "%A"
artist asc 5 557 "%F" "" "ALBUM" "%A"
artistyear asc 5 578 "%F" "" "ALBUM" "%A / %Y"
totaldiscs asc 5 38077 "%F" "" "ALBUM" "%b"
year asc 0 562 "%F" "" "ALBUM" "%Y"
originaldate asc 5 38079 "%F" "" "ALBUM" "%e"
dateadded desc 5 570 "%F" "" "ALBUM" "%a"
playcount desc 0 567 "%F" "" "ALBUM" "%V"
lastplayed desc 0 568 "%F" "" "ALBUM" "%p"
rating desc 0 563 "%F" "" "ALBUM" "%R"
userrating desc 0 38018 "%F" "" "ALBUM" "%r"
saves to musicnavalbums
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicDatabase>(*Listing("musicdb://artists/1/")),
            R"(view musicnavalbums sort 6
album asc 5 558 "%F" "" "ALBUM" "%A"
artist asc 5 557 "%F" "" "ALBUM" "%A"
artistyear asc 5 578 "%F" "" "ALBUM" "%A / %Y"
totaldiscs asc 5 38077 "%F" "" "ALBUM" "%b"
year asc 0 562 "%F" "" "ALBUM" "%Y"
originaldate asc 5 38079 "%F" "" "ALBUM" "%e"
dateadded desc 5 570 "%F" "" "ALBUM" "%a"
playcount desc 0 567 "%F" "" "ALBUM" "%V"
lastplayed desc 0 568 "%F" "" "ALBUM" "%p"
rating desc 0 563 "%F" "" "ALBUM" "%R"
userrating desc 0 38018 "%F" "" "ALBUM" "%r"
saves to musicnavalbums
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicDatabase>(*Listing("musicdb://albums/1/")),
            R"(view 0 sort 0
0 none 0 427 "%L" "" "" ""
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicDatabase>(*Listing("musicdb://albums/1/1/")),
            R"(view musicnavsongs sort 11
track asc 0 554 "LIBRARYTRACK" "%D" "" ""
title asc 5 556 "%T - %A" "%D" "" ""
album asc 5 558 "%B - %T - %A" "%D" "" ""
artist asc 5 557 "%A - %T" "%D" "" ""
artistyear asc 5 578 "%A - %T" "%Y" "" ""
label asc 5 551 "LIBRARYTRACK" "%D" "" ""
time asc 0 180 "%T - %A" "%D" "" ""
rating desc 0 563 "%T - %A" "%R" "" ""
userrating desc 0 38018 "%T - %A" "%r" "" ""
year asc 0 562 "%T - %A" "%Y" "" ""
originaldate asc 0 38079 "%T - %A" "%e" "" ""
dateadded desc 0 570 "%T - %A" "%a" "" ""
playcount desc 0 567 "%T - %A" "%V" "" ""
lastplayed desc 0 568 "LIBRARYTRACK" "%p" "" ""
bpm asc 0 38080 "LIBRARYTRACK" "%f" "" ""
saves to musicnavsongs
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicDatabase>(*Listing("musicdb://artists/1/-1/-2/")),
            R"(view musicnavsongs sort 2
track asc 0 554 "LIBRARYTRACK" "%D" "" ""
title asc 5 556 "%T - %A" "%D" "" ""
album desc 5 558 "%B - %T - %A" "%D" "" ""
artist asc 5 557 "%A - %T" "%D" "" ""
artistyear asc 5 578 "%A - %T" "%Y" "" ""
label asc 5 551 "LIBRARYTRACK" "%D" "" ""
time asc 0 180 "%T - %A" "%D" "" ""
rating desc 0 563 "%T - %A" "%R" "" ""
userrating desc 0 38018 "%T - %A" "%r" "" ""
year asc 0 562 "%T - %A" "%Y" "" ""
originaldate asc 0 38079 "%T - %A" "%e" "" ""
dateadded asc 0 570 "%T - %A" "%a" "" ""
playcount desc 0 567 "%T - %A" "%V" "" ""
lastplayed desc 0 568 "LIBRARYTRACK" "%p" "" ""
bpm asc 0 38080 "LIBRARYTRACK" "%f" "" ""
saves to musicnavsongs
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicDatabase>(*Listing("musicdb://songs/")),
            R"(view musicnavsongs sort 11
track asc 0 554 "LIBRARYTRACK" "%D" "" ""
title asc 5 556 "%T - %A" "%D" "" ""
album asc 5 558 "%B - %T - %A" "%D" "" ""
artist asc 5 557 "%A - %T" "%D" "" ""
artistyear asc 5 578 "%A - %T" "%Y" "" ""
label asc 5 551 "LIBRARYTRACK" "%D" "" ""
time asc 0 180 "%T - %A" "%D" "" ""
rating desc 0 563 "%T - %A" "%R" "" ""
userrating desc 0 38018 "%T - %A" "%r" "" ""
year asc 0 562 "%T - %A" "%Y" "" ""
originaldate asc 0 38079 "%T - %A" "%e" "" ""
dateadded desc 0 570 "%T - %A" "%a" "" ""
playcount desc 0 567 "%T - %A" "%V" "" ""
lastplayed desc 0 568 "LIBRARYTRACK" "%p" "" ""
bpm asc 0 38080 "LIBRARYTRACK" "%f" "" ""
saves to musicnavsongs
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicDatabase>(*Listing("musicdb://singles/")),
            R"(view musicnavsongs sort 9
artist asc 5 557 "%A - %T" "%D" "" ""
artistyear asc 5 578 "%A - %T" "%Y" "" ""
title asc 5 556 "%T - %A" "%D" "" ""
label asc 5 551 "LIBRARYTRACK" "%D" "" ""
time asc 0 180 "%T - %A" "%D" "" ""
rating desc 0 563 "%T - %A" "%R" "" ""
userrating desc 0 38018 "%T - %A" "%r" "" ""
year asc 0 562 "%T - %A" "%Y" "" ""
originaldate asc 0 38079 "%T - %A" "%e" "" ""
dateadded desc 0 570 "%T - %A" "%a" "" ""
playcount desc 0 567 "%T - %A" "%V" "" ""
lastplayed desc 0 568 "LIBRARYTRACK" "%p" "" ""
saves to musicnavsongs
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicDatabase>(*Listing("musicdb://recentlyaddedalbums/")),
            R"(view musicnavalbums sort 0
0 none 0 552 "%F" "" "ALBUM" "%a"
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicDatabase>(*Listing("musicdb://recentlyaddedalbums/-1/")),
            R"(view musicnavsongs sort 0
0 none 0 552 "LIBRARYTRACK" "%a" "" ""
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicDatabase>(*Listing("musicdb://recentlyplayedalbums/")),
            R"(view musicnavalbums sort 0
lastplayed desc 0 568 "%F" "" "ALBUM" "%p"
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicDatabase>(*Listing("musicdb://recentlyplayedalbums/-1/")),
            R"(view musicnavalbums sort 0
lastplayed desc 0 568 "LIBRARYTRACK" "%p" "" ""
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicDatabase>(*Listing("musicdb://top100/albums/")),
            R"(view list sort 0
0 none 0 551 "%F" "" "ALBUM" "%V"
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicDatabase>(*Listing("musicdb://top100/albums/1/")),
            R"(view musicnavsongs sort 11
track asc 0 554 "LIBRARYTRACK" "%D" "" ""
title asc 5 556 "%T - %A" "%D" "" ""
album asc 5 558 "%B - %T - %A" "%D" "" ""
artist asc 5 557 "%A - %T" "%D" "" ""
artistyear asc 5 578 "%A - %T" "%Y" "" ""
label asc 5 551 "LIBRARYTRACK" "%D" "" ""
time asc 0 180 "%T - %A" "%D" "" ""
rating desc 0 563 "%T - %A" "%R" "" ""
userrating desc 0 38018 "%T - %A" "%r" "" ""
year asc 0 562 "%T - %A" "%Y" "" ""
originaldate asc 0 38079 "%T - %A" "%e" "" ""
dateadded desc 0 570 "%T - %A" "%a" "" ""
playcount desc 0 567 "%T - %A" "%V" "" ""
lastplayed desc 0 568 "LIBRARYTRACK" "%p" "" ""
bpm asc 0 38080 "LIBRARYTRACK" "%f" "" ""
saves to musicnavsongs
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicDatabase>(*Listing("musicdb://top100/songs/")),
            R"(view musicnavsongs sort 0
0 none 0 576 "%T - %A" "%V" "" ""
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicDatabase>(*Listing("musicdb://top100/")),
            R"(view list sort 0
0 none 0 551 "%F" "" "%L" ""
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicDatabase>(*Listing("musicdb://")),
            R"(view list sort 0
0 none 0 551 "%F" "" "%L" ""
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicDatabase>(*Listing("musicdb://discs/")),
            R"(view 0 sort 0
0 none 0 427 "%L" "" "" ""
saves to the listing only
)");
}

TEST_F(TestLibraryViewStates, VideoByContent)
{
  EXPECT_EQ(
      Describe<CGUIViewStateVideoMovies>(*Listing("upnp://server/movies/", MEDIA::CONTENT::MOVIES)),
      R"(view videonavtitles sort 7
sorttitle asc 1 556 "%T" "%R" "%T" "%R"
originaltitle asc 1 20376 "%T" "%R" "%T" "%R"
year asc 0 562 "%T" "%Y" "%T" "%Y"
rating desc 0 563 "%T" "%R" "%T" "%R"
userrating desc 0 38018 "%T" "%r" "%T" "%r"
mpaa asc 0 20074 "%T" "%O" "" ""
time asc 0 180 "%T" "%D" "" ""
dateadded desc 0 570 "%T" "%a" "%T" "%a"
playcount desc 0 567 "%T" "%V" "%T" "%V"
saves to videonavtitles
)");
  EXPECT_EQ(Describe<CGUIViewStateVideoMovies>(
                *Listing("special://profile/playlists/video/a.xsp", MEDIA::CONTENT::MOVIES)),
            R"(view videonavtitles sort 9
sorttitle asc 1 556 "%T" "%R" "%T" "%R"
originaltitle asc 1 20376 "%T" "%R" "%T" "%R"
year asc 0 562 "%T" "%Y" "%T" "%Y"
rating desc 0 563 "%T" "%R" "%T" "%R"
userrating desc 0 38018 "%T" "%r" "%T" "%r"
mpaa asc 0 20074 "%T" "%O" "" ""
time asc 0 180 "%T" "%D" "" ""
dateadded asc 0 570 "%T" "%a" "%T" "%a"
playcount desc 0 567 "%T" "%V" "%T" "%V"
playlist asc 0 559 "%T" "%R" "%T" "%R"
saves to videonavtitles
)");
  EXPECT_EQ(Describe<CGUIViewStateVideoMusicVideos>(
                *Listing("upnp://server/mv/", MEDIA::CONTENT::MUSICVIDEOS)),
            R"(view videonavmusicvideos sort 6
label asc 1 551 "%T - %A" "%Y" "" ""
album asc 1 558 "%B - %T - %A" "%Y" "" ""
artist asc 1 557 "%A - %T" "%Y" "" ""
artistyear asc 1 578 "%A - %T" "%Y" "" ""
year asc 0 562 "%T - %A" "%Y" "" ""
time asc 0 180 "%T - %A" "%D" "" ""
dateadded desc 0 570 "%T - %A" "%a" "" ""
playcount desc 0 567 "%T - %A" "%V" "" ""
mpaa asc 0 20074 "%T - %A" "%O" "" ""
userrating desc 0 38018 "%T - %A" "%r" "" ""
track asc 0 554 "TRACK" "%N" "" ""
saves to videonavmusicvideos
)");
  EXPECT_EQ(Describe<CGUIViewStateVideoMusicVideos>(
                *Listing("special://profile/playlists/video/a.xsp", MEDIA::CONTENT::MUSICVIDEOS)),
            R"(view videonavmusicvideos sort 11
label asc 1 551 "%T - %A" "%Y" "" ""
album asc 1 558 "%B - %T - %A" "%Y" "" ""
artist asc 1 557 "%A - %T" "%Y" "" ""
artistyear asc 1 578 "%A - %T" "%Y" "" ""
year asc 0 562 "%T - %A" "%Y" "" ""
time asc 0 180 "%T - %A" "%D" "" ""
dateadded asc 0 570 "%T - %A" "%a" "" ""
playcount desc 0 567 "%T - %A" "%V" "" ""
mpaa asc 0 20074 "%T - %A" "%O" "" ""
userrating desc 0 38018 "%T - %A" "%r" "" ""
track asc 0 554 "TRACK" "%N" "" ""
playlist asc 0 559 "%A - %T" "%Y" "" ""
saves to videonavmusicvideos
)");
  EXPECT_EQ(
      Describe<CGUIViewStateVideoTVShows>(*Listing("upnp://server/tv/", MEDIA::CONTENT::TVSHOWS)),
      R"(view videonavtvshows sort 3
sorttitle asc 1 556 "%T" "%M" "%T" "%M"
totalepisodes asc 1 20360 "%L" "%M" "%L" "%M"
lastplayed desc 1 568 "%T" "%p" "%T" "%p"
dateadded desc 1 570 "%T" "%a" "%T" "%a"
year asc 1 562 "%T" "%Y" "%T" "%Y"
userrating desc 1 38018 "%T" "%r" "%T" "%r"
saves to videonavtvshows
)");
  EXPECT_EQ(Describe<CGUIViewStateVideoTVShows>(
                *Listing("special://profile/playlists/video/a.xsp", MEDIA::CONTENT::TVSHOWS)),
            R"(view videonavtvshows sort 6
sorttitle asc 1 556 "%T" "%M" "%T" "%M"
totalepisodes asc 1 20360 "%L" "%M" "%L" "%M"
lastplayed desc 1 568 "%T" "%p" "%T" "%p"
dateadded asc 1 570 "%T" "%a" "%T" "%a"
year asc 1 562 "%T" "%Y" "%T" "%Y"
userrating desc 1 38018 "%T" "%r" "%T" "%r"
playlist asc 0 559 "%T" "%M" "%T" "%M"
saves to videonavtvshows
)");
  EXPECT_EQ(
      Describe<CGUIViewStateVideoEpisodes>(*Listing("upnp://server/ep/", MEDIA::CONTENT::EPISODES)),
      R"(view videonavepisodes sort 0
episode desc 0 20359 "%Z - %H. %T" "%R" "" ""
rating desc 0 563 "%Z - %H. %T" "%R" "" ""
userrating desc 0 38018 "%Z - %H. %T" "%r" "" ""
mpaa asc 0 20074 "%Z - %H. %T" "%O" "" ""
productioncode asc 0 20368 "%Z - %H. %T" "%P" "" ""
date desc 0 552 "%Z - %H. %T" "%J" "" ""
playcount desc 0 567 "%H. %T" "%V" "" ""
label asc 1 551 "%Z - %H. %T" "%R" "" ""
saves to videonavepisodes
)");
  EXPECT_EQ(Describe<CGUIViewStateVideoEpisodes>(
                *Listing("special://profile/playlists/video/a.xsp", MEDIA::CONTENT::EPISODES)),
            R"(view videonavepisodes sort 8
episode asc 0 20359 "%Z - %H. %T" "%R" "" ""
rating desc 0 563 "%Z - %H. %T" "%R" "" ""
userrating desc 0 38018 "%Z - %H. %T" "%r" "" ""
mpaa asc 0 20074 "%Z - %H. %T" "%O" "" ""
productioncode asc 0 20368 "%Z - %H. %T" "%P" "" ""
date desc 0 552 "%Z - %H. %T" "%J" "" ""
playcount desc 0 567 "%H. %T" "%V" "" ""
label asc 1 551 "%Z - %H. %T" "%R" "" ""
playlist asc 0 559 "%Z - %H. %T" "%R" "" ""
saves to videonavepisodes
)");
}

TEST_F(TestLibraryViewStates, MusicByContent)
{
  EXPECT_EQ(Describe<CGUIViewStateMusicSmartPlaylist>(
                *Listing("upnp://server/songs/", MEDIA::CONTENT::SONGS)),
            R"(view musicnavsongs sort 10
track asc 0 554 "TRACK" "%D" "" ""
title asc 5 556 "%T - %A" "%D" "" ""
album asc 5 558 "%B - %T - %A" "%D" "" ""
artist asc 5 557 "%A - %T" "%D" "" ""
artistyear asc 5 578 "%A - %T" "%Y" "" ""
label asc 5 551 "TRACK" "%D" "" ""
time asc 0 180 "%T - %A" "%D" "" ""
rating desc 0 563 "%T - %A" "%R" "" ""
userrating desc 0 38018 "%T - %A" "%r" "" ""
year asc 0 562 "%T - %A" "%Y" "" ""
dateadded desc 0 570 "%T - %A" "%a" "" ""
playcount desc 0 567 "%T - %A" "%V" "" ""
originaldate asc 0 38079 "%T - %A" "%e" "" ""
bpm asc 0 38080 "%T - %A" "%f" "" ""
saves to musicnavsongs
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicSmartPlaylist>(
                *Listing("special://profile/playlists/music/a.xsp", MEDIA::CONTENT::SONGS)),
            R"(view musicnavsongs sort 14
track asc 0 554 "TRACK" "%D" "" ""
title asc 5 556 "%T - %A" "%D" "" ""
album asc 5 558 "%B - %T - %A" "%D" "" ""
artist asc 5 557 "%A - %T" "%D" "" ""
artistyear asc 5 578 "%A - %T" "%Y" "" ""
label asc 5 551 "TRACK" "%D" "" ""
time asc 0 180 "%T - %A" "%D" "" ""
rating desc 0 563 "%T - %A" "%R" "" ""
userrating desc 0 38018 "%T - %A" "%r" "" ""
year asc 0 562 "%T - %A" "%Y" "" ""
dateadded asc 0 570 "%T - %A" "%a" "" ""
playcount desc 0 567 "%T - %A" "%V" "" ""
originaldate asc 0 38079 "%T - %A" "%e" "" ""
bpm asc 0 38080 "%T - %A" "%f" "" ""
playlist asc 0 559 "TRACK" "%D" "" ""
saves to musicnavsongs
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicSmartPlaylist>(
                *Listing("special://profile/playlists/music/a.xsp", MEDIA::CONTENT::MIXED)),
            R"(view musicnavsongs sort 14
track asc 0 554 "TRACK" "%D" "" ""
title asc 5 556 "%T - %A" "%D" "" ""
album asc 5 558 "%B - %T - %A" "%D" "" ""
artist asc 5 557 "%A - %T" "%D" "" ""
artistyear asc 5 578 "%A - %T" "%Y" "" ""
label asc 5 551 "TRACK" "%D" "" ""
time asc 0 180 "%T - %A" "%D" "" ""
rating desc 0 563 "%T - %A" "%R" "" ""
userrating desc 0 38018 "%T - %A" "%r" "" ""
year asc 0 562 "%T - %A" "%Y" "" ""
dateadded asc 0 570 "%T - %A" "%a" "" ""
playcount desc 0 567 "%T - %A" "%V" "" ""
originaldate asc 0 38079 "%T - %A" "%e" "" ""
bpm asc 0 38080 "%T - %A" "%f" "" ""
playlist asc 0 559 "TRACK" "%D" "" ""
saves to musicnavsongs
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicSmartPlaylist>(
                *Listing("upnp://server/albums/", MEDIA::CONTENT::ALBUMS)),
            R"(view musicnavalbums sort 6
album asc 5 558 "%F" "" "ALBUM" "%A"
artist asc 5 557 "%F" "" "ALBUM" "%A"
artistyear asc 5 578 "%F" "" "ALBUM" "%A / %Y"
totaldiscs asc 5 38077 "%F" "" "ALBUM" "%b"
year asc 0 562 "%F" "" "ALBUM" "%Y"
originaldate asc 5 38079 "%F" "" "ALBUM" "%e"
dateadded desc 5 570 "%F" "" "ALBUM" "%a"
playcount desc 0 567 "%F" "" "ALBUM" "%V"
lastplayed desc 0 568 "%F" "" "ALBUM" "%p"
rating desc 0 563 "%F" "" "ALBUM" "%R"
userrating desc 0 38018 "%F" "" "ALBUM" "%r"
saves to musicnavsongs
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicSmartPlaylist>(
                *Listing("special://profile/playlists/music/a.xsp", MEDIA::CONTENT::ALBUMS)),
            R"(view musicnavalbums sort 11
album asc 5 558 "%F" "" "ALBUM" "%A"
artist asc 5 557 "%F" "" "ALBUM" "%A"
artistyear asc 5 578 "%F" "" "ALBUM" "%A / %Y"
totaldiscs asc 5 38077 "%F" "" "ALBUM" "%b"
year asc 0 562 "%F" "" "ALBUM" "%Y"
originaldate asc 5 38079 "%F" "" "ALBUM" "%e"
dateadded asc 5 570 "%F" "" "ALBUM" "%a"
playcount desc 0 567 "%F" "" "ALBUM" "%V"
lastplayed desc 0 568 "%F" "" "ALBUM" "%p"
rating desc 0 563 "%F" "" "ALBUM" "%R"
userrating desc 0 38018 "%F" "" "ALBUM" "%r"
playlist asc 0 559 "%F" "" "ALBUM" "%D"
saves to musicnavsongs
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicSmartPlaylist>(
                *Listing("upnp://server/artists/", MEDIA::CONTENT::ARTISTS)),
            R"(view musicnavartists sort 0
artist desc 5 557 "%F" "" "%A" ""
dateadded asc 5 570 "%F" "" "%A" "%a"
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicSmartPlaylist>(
                *Listing("special://profile/playlists/music/a.xsp", MEDIA::CONTENT::ARTISTS)),
            R"(view musicnavartists sort 0
artist desc 5 557 "%F" "" "%A" ""
dateadded asc 5 570 "%F" "" "%A" "%a"
saves to the listing only
)");
  EXPECT_EQ(
      Describe<CGUIViewStateMusicSmartPlaylist>(*PlaylistListing(
          "special://profile/playlists/music/a.xsp", MEDIA::CONTENT::ARTISTS, SortBy::ARTIST)),
      R"(view musicnavartists sort 0
artist asc 5 557 "%F" "" "%A" ""
dateadded asc 5 570 "%F" "" "%A" "%a"
saves to the listing only
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicSmartPlaylist>(*PlaylistListing(
                "special://profile/playlists/music/a.xsp", MEDIA::CONTENT::ARTISTS, SortBy::YEAR)),
            R"(view musicnavartists sort 0
artist desc 5 557 "%F" "" "%A" ""
dateadded asc 5 570 "%F" "" "%A" "%a"
saves to the listing only
)");
}

TEST_F(TestLibraryViewStates, MusicVideosInTheMusicWindow)
{
  EXPECT_EQ(
      Describe<CGUIViewStateWindowMusicNav>(*MusicVideoListing("videodb://musicvideos/artists/1/")),
      R"(view musicnavsongs sort 0
label asc 5 551 "%T" "%Y" "" ""
year asc 0 562 "%T" "%Y" "" ""
artist asc 5 557 "%A - %T" "%Y" "" ""
artistyear asc 5 578 "%A - %T" "%Y" "" ""
album asc 5 558 "%B - %T" "%Y" "" ""
track asc 0 554 "TRACK" "%D" "" ""
saves to the listing only
)");
}

TEST_F(TestLibraryViewStates, WithOtherSettings)
{
  SetSettings(false, "TRACK", "", true, "");

  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://movies/titles/")),
            R"(view videonavtitles sort 7
sorttitle asc 0 556 "%T" "%R" "%T" "%R"
originaltitle asc 0 20376 "%T" "%R" "%T" "%R"
year asc 0 562 "%T" "%Y" "%T" "%Y"
rating desc 0 563 "%T" "%R" "%T" "%R"
userrating desc 0 38018 "%T" "%r" "%T" "%r"
mpaa asc 0 20074 "%T" "%O" "" ""
time asc 0 180 "%T" "%D" "" ""
dateadded desc 0 570 "%T" "%a" "%T" "%a"
lastplayed desc 0 568 "%T" "%p" "%T" "%p"
playcount desc 0 567 "%T" "%V" "%T" "%V"
saves to videonavtitles
)");
  EXPECT_EQ(Describe<CGUIViewStateWindowVideoNav>(*Listing("videodb://musicvideos/titles/")),
            R"(view videonavmusicvideos sort 6
label asc 0 551 "%T - %A" "%Y" "" ""
album asc 0 558 "%B - %T - %A" "%Y" "" ""
artist asc 0 557 "%A - %T" "%Y" "" ""
artistyear asc 0 578 "%A - %T" "%Y" "" ""
year asc 0 562 "%T - %A" "%Y" "" ""
time asc 0 180 "%T - %A" "%D" "" ""
dateadded desc 0 570 "%T - %A" "%a" "" ""
playcount desc 0 567 "%T - %A" "%V" "" ""
mpaa asc 0 20074 "%T - %A" "%O" "" ""
userrating desc 0 38018 "%T - %A" "%r" "" ""
track asc 0 554 "TRACK" "%N" "" ""
saves to videonavmusicvideos
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicDatabase>(*Listing("musicdb://albums/")),
            R"(view musicnavalbums sort 5
album asc 0 558 "%F" "" "%B" "%A"
artist asc 0 557 "%F" "" "%B" "%A"
artistyear asc 0 578 "%F" "" "%B" "%A / %Y"
totaldiscs asc 0 38077 "%F" "" "%B" "%b"
year asc 0 562 "%F" "" "%B" "%Y"
dateadded desc 0 570 "%F" "" "%B" "%a"
playcount desc 0 567 "%F" "" "%B" "%V"
lastplayed desc 0 568 "%F" "" "%B" "%p"
rating desc 0 563 "%F" "" "%B" "%R"
userrating desc 0 38018 "%F" "" "%B" "%r"
saves to musicnavalbums
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicDatabase>(*Listing("musicdb://songs/")),
            R"(view musicnavsongs sort 10
track asc 0 554 "TRACK" "%D" "" ""
title asc 0 556 "%T - %A" "%D" "" ""
album asc 0 558 "%B - %T - %A" "%D" "" ""
artist asc 0 557 "%A - %T" "%D" "" ""
artistyear asc 0 578 "%A - %T" "%Y" "" ""
label asc 0 551 "TRACK" "%D" "" ""
time asc 0 180 "%T - %A" "%D" "" ""
rating desc 0 563 "%T - %A" "%R" "" ""
userrating desc 0 38018 "%T - %A" "%r" "" ""
year asc 0 562 "%T - %A" "%Y" "" ""
dateadded desc 0 570 "%T - %A" "%a" "" ""
playcount desc 0 567 "%T - %A" "%V" "" ""
lastplayed desc 0 568 "TRACK" "%p" "" ""
bpm asc 0 38080 "TRACK" "%f" "" ""
saves to musicnavsongs
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicDatabase>(*Listing("musicdb://singles/")),
            R"(view musicnavsongs sort 8
artist asc 0 557 "%A - %T" "%D" "" ""
artistyear asc 0 578 "%A - %T" "%Y" "" ""
title asc 0 556 "%T - %A" "%D" "" ""
label asc 0 551 "TRACK" "%D" "" ""
time asc 0 180 "%T - %A" "%D" "" ""
rating desc 0 563 "%T - %A" "%R" "" ""
userrating desc 0 38018 "%T - %A" "%r" "" ""
year asc 0 562 "%T - %A" "%Y" "" ""
dateadded desc 0 570 "%T - %A" "%a" "" ""
playcount desc 0 567 "%T - %A" "%V" "" ""
lastplayed desc 0 568 "TRACK" "%p" "" ""
saves to musicnavsongs
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicSmartPlaylist>(
                *Listing("special://profile/playlists/music/a.xsp", MEDIA::CONTENT::SONGS)),
            R"(view musicnavsongs sort 13
track asc 0 554 "TRACK" "%D" "" ""
title asc 0 556 "%T - %A" "%D" "" ""
album asc 0 558 "%B - %T - %A" "%D" "" ""
artist asc 0 557 "%A - %T" "%D" "" ""
artistyear asc 0 578 "%A - %T" "%Y" "" ""
label asc 0 551 "TRACK" "%D" "" ""
time asc 0 180 "%T - %A" "%D" "" ""
rating desc 0 563 "%T - %A" "%R" "" ""
userrating desc 0 38018 "%T - %A" "%r" "" ""
year asc 0 562 "%T - %A" "%Y" "" ""
dateadded asc 0 570 "%T - %A" "%a" "" ""
playcount desc 0 567 "%T - %A" "%V" "" ""
bpm asc 0 38080 "%T - %A" "%f" "" ""
playlist asc 0 559 "TRACK" "%D" "" ""
saves to musicnavsongs
)");
  EXPECT_EQ(Describe<CGUIViewStateMusicSmartPlaylist>(
                *Listing("special://profile/playlists/music/a.xsp", MEDIA::CONTENT::ALBUMS)),
            R"(view musicnavalbums sort 10
album asc 0 558 "%F" "" "%B" "%A"
artist asc 0 557 "%F" "" "%B" "%A"
artistyear asc 0 578 "%F" "" "%B" "%A / %Y"
totaldiscs asc 0 38077 "%F" "" "%B" "%b"
year asc 0 562 "%F" "" "%B" "%Y"
dateadded asc 0 570 "%F" "" "%B" "%a"
playcount desc 0 567 "%F" "" "%B" "%V"
lastplayed desc 0 568 "%F" "" "%B" "%p"
rating desc 0 563 "%F" "" "%B" "%R"
userrating desc 0 38018 "%F" "" "%B" "%r"
playlist asc 0 559 "%F" "" "%B" "%D"
saves to musicnavsongs
)");
  EXPECT_EQ(
      Describe<CGUIViewStateVideoMovies>(*Listing("upnp://server/movies/", MEDIA::CONTENT::MOVIES)),
      R"(view videonavtitles sort 7
sorttitle asc 0 556 "%T" "%R" "%T" "%R"
originaltitle asc 0 20376 "%T" "%R" "%T" "%R"
year asc 0 562 "%T" "%Y" "%T" "%Y"
rating desc 0 563 "%T" "%R" "%T" "%R"
userrating desc 0 38018 "%T" "%r" "%T" "%r"
mpaa asc 0 20074 "%T" "%O" "" ""
time asc 0 180 "%T" "%D" "" ""
dateadded desc 0 570 "%T" "%a" "%T" "%a"
playcount desc 0 567 "%T" "%V" "%T" "%V"
saves to videonavtitles
)");
  EXPECT_EQ(
      Describe<CGUIViewStateWindowMusicNav>(*MusicVideoListing("videodb://musicvideos/artists/1/")),
      R"(view musicnavsongs sort 0
label asc 0 551 "%T" "%Y" "" ""
year asc 0 562 "%T" "%Y" "" ""
artist asc 0 557 "%A - %T" "%Y" "" ""
artistyear asc 0 578 "%A - %T" "%Y" "" ""
album asc 0 558 "%B - %T" "%Y" "" ""
track asc 0 554 "TRACK" "%D" "" ""
saves to the listing only
)");
}

TEST_F(TestLibraryViewStates, BackendListingsAsTheLocalLibrary)
{
  const auto labelOf = [](int windowId, const std::string& path)
  {
    const std::unique_ptr<CGUIViewState> viewState{
        CGUIViewState::GetViewState(windowId, *Listing(path))};
    LABEL_MASKS masks;
    viewState->GetSortMethodLabelMasks(masks);
    return std::make_pair(viewState->GetSortMethodLabel(), masks.m_strLabelFile);
  };

  EXPECT_EQ(std::make_pair(20359, std::string{"%E. %T"}),
            labelOf(WINDOW_VIDEO_NAV, "media://backends/p/i/items/season/s1/"));
  EXPECT_EQ(std::make_pair(20373, std::string{"%L"}),
            labelOf(WINDOW_VIDEO_NAV, "media://backends/p/i/items/tvshow/t1/"));
  EXPECT_EQ(std::make_pair(551, std::string{"%T"}),
            labelOf(WINDOW_VIDEO_NAV, "media://backends/p/i/content/movies/category/genre/"));
  EXPECT_EQ(std::make_pair(515, std::string{"%F"}),
            labelOf(WINDOW_MUSIC_NAV, "media://backends/p/i/content/music/category/genre/"));
  // "All seasons" and "All albums"
  EXPECT_EQ(
      20359,
      labelOf(WINDOW_VIDEO_NAV, "media://backends/p/i/items/tvshow/t1/within/episode/").first);
  EXPECT_EQ(558,
            labelOf(WINDOW_MUSIC_NAV, "media://backends/p/i/items/artist/a1/within/song/").first);
}

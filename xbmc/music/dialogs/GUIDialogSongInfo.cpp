/*
 *  Copyright (C) 2005-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "GUIDialogSongInfo.h"

#include "GUIDialogMusicInfo.h"
#include "GUIUserMessages.h"
#include "ServiceBroker.h"
#include "Util.h"
#include "dialogs/ArtChooser.h"
#include "dialogs/GUIDialogBusy.h"
#include "guilib/GUIComponent.h"
#include "guilib/GUIWindowManager.h"
#include "guilib/handlers/library/GUILibraryAnnouncementHandler.h"
#include "input/actions/Action.h"
#include "input/actions/ActionIDs.h"
#include "jobs/JobManager.h"
#include "library/LibraryCredits.h"
#include "library/LibraryManager.h"
#include "library/LibraryNode.h"
#include "media/ItemCapabilities.h"
#include "media/LibraryItemReference.h"
#include "music/MusicFileItemClassify.h"
#include "music/MusicInfoLoader.h"
#include "music/MusicThumbLoader.h"
#include "music/MusicUtils.h"
#include "music/tags/MusicInfoTag.h"
#include "resources/LocalizeStrings.h"
#include "resources/ResourcesComponent.h"
#include "utils/ArtTypes.h"
#include "utils/ArtUtils.h"
#include "utils/Artwork.h"
#include "utils/LibraryItemUpdateJob.h"
#include "utils/StringUtils.h"
#include "utils/UserRatingSteps.h"

#include <algorithm>
#include <string_view>

using namespace KODI;

#define CONTROL_BTN_REFRESH       6
#define CONTROL_USERRATING        7
#define CONTROL_BTN_PLAY 8
#define CONTROL_BTN_GET_THUMB     10
#define CONTROL_ALBUMINFO         12

#define CONTROL_LIST              50

#define TIME_TO_BUSY_DIALOG 500

namespace
{
//! Shows on a song the information of its album or artist: the item's properties of a prefix
void ShowInformationOf(const CFileItem& item, std::string_view prefix, CFileItem& song)
{
  for (const auto& [name, value] : item.GetProperties())
  {
    if (name.starts_with(prefix))
      song.SetProperty(name, value);
  }
}
} // namespace

class CGetSongInfoJob : public CJob
{
public:
  ~CGetSongInfoJob(void) override = default;

  // Fetch full song information including art types list
  bool DoWork() override
  {
    CGUIDialogSongInfo *dialog = CServiceBroker::GetGUI()->GetWindowManager().GetWindow<CGUIDialogSongInfo>(WINDOW_DIALOG_SONG_INFO);
    if (!dialog)
      return false;
    if (dialog->IsCancelled())
      return false;
    CFileItemPtr m_song = dialog->GetCurrentListItem();

    // Fetch tag data from library using filename of item path, or scanning file
    // (if item does not already have this loaded)
    if (!m_song->LoadMusicTag())
    {
      // Stop SongInfoDialog waiting
      dialog->FetchComplete();
      return false;
    }
    if (dialog->IsCancelled())
      return false;
    // The song's album and its first artist as its library has them: the dialog shows their
    // information, and the album opens from it. A song of no library reads its lyrics from its file.
    std::shared_ptr<CFileItem> album;
    CFileItemList people;
    const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(*m_song)};
    if (reference)
    {
      const LIBRARIES::CLibraryManager& manager{CServiceBroker::GetLibraryManager()};
      for (const MEDIA::ItemReference& holder : MEDIA::HoldersOf(*m_song))
      {
        if (holder.type == MEDIA::TYPE::ALBUM && (album = manager.GetItem(holder)))
        {
          ShowInformationOf(*album, "album_", *m_song);
          break;
        }
      }
      manager.ListPeopleOf(*reference, "", people);
      const auto artist{std::ranges::find_if(
          people,
          [](const auto& person)
          {
            const std::optional<LIBRARIES::Credit> credit{LIBRARIES::CreditOf(*person)};
            return credit && StringUtils::EqualsNoCase(credit->role, LIBRARIES::ROLE::ARTIST);
          })};
      if (artist != people.end())
      {
        const std::optional<MEDIA::ItemReference> person{MEDIA::ReferenceOf(**artist)};
        if (const std::shared_ptr<CFileItem> loaded{person ? manager.GetItem(*person) : nullptr})
          ShowInformationOf(*loaded, "artist_", *m_song);
      }
    }
    else
      MUSIC_INFO::CMusicInfoLoader::LoadAdditionalTagInfo(m_song.get());
    dialog->SetAlbum(album);
    dialog->SetPeople(people);
    if (dialog->IsCancelled())
      return false;

    // Load song art.
    // For songs in library this includes related album and artist(s) art.
    // Also fetches artist art for non library songs when artist can be found
    // uniquely by name, otherwise just embedded or cached thumb is fetched.
    CMusicThumbLoader loader;
    loader.LoadItem(m_song.get());
    if (dialog->IsCancelled())
      return false;

    // For songs in library fill vector of possible art types, with current art when it exists
    // for display on the art type selection dialog
    CFileItemList artlist;
    MUSIC_UTILS::FillArtTypesList(*m_song, artlist);
    dialog->SetArtTypeList(artlist);
    if (dialog->IsCancelled())
      return false;

    // Tell waiting SongInfoDialog that job is complete
    dialog->FetchComplete();

    return true;
  }
};

CGUIDialogSongInfo::CGUIDialogSongInfo(void)
    : CGUIDialog(WINDOW_DIALOG_SONG_INFO, "DialogMusicInfo.xml")
    , m_song(new CFileItem)
{
  m_cancelled = false;
  m_artTypeList.Clear();
  SetLoadType(KEEP_IN_MEMORY);
}

CGUIDialogSongInfo::~CGUIDialogSongInfo(void) = default;

bool CGUIDialogSongInfo::OnMessage(CGUIMessage& message)
{
  switch (message.GetMessage())
  {
  case GUI_MSG_WINDOW_DEINIT:
    {
      m_artTypeList.Clear();
      CGUIMessage msg(GUI_MSG_LABEL_RESET, GetID(), CONTROL_LIST);
      OnMessage(msg);
      break;
    }
  case GUI_MSG_WINDOW_INIT:
    CGUIDialog::OnMessage(message);
    Update();
    m_cancelled = false;
    break;

  case GUI_MSG_CLICKED:
    {
      int iControl = message.GetSenderId();
      if (iControl == CONTROL_USERRATING)
      {
        OnSetUserrating();
      }
      else if (iControl == CONTROL_ALBUMINFO)
      {
        if (m_album)
        {
          CFileItem album{*m_album};
          CGUIDialogMusicInfo::ShowFor(&album);
        }
        return true;
      }
      else if (iControl == CONTROL_BTN_GET_THUMB)
      {
        OnGetArt();
        return true;
      }
      else if (iControl == CONTROL_LIST)
      {
        int iAction = message.GetParam1();
        if ((ACTION_SELECT_ITEM == iAction || ACTION_MOUSE_LEFT_CLICK == iAction))
        {
          CGUIMessage msg(GUI_MSG_ITEM_SELECTED, GetID(), iControl);
          CServiceBroker::GetGUI()->GetWindowManager().SendMessage(msg);
          int iItem = msg.GetParam1();
          if (iItem < 0 || iItem >= m_people.Size())
            break;
          CFileItem person{*m_people[iItem]};
          CGUIDialogMusicInfo::ShowFor(&person);
          return true;
        }
      }
      else if (iControl == CONTROL_BTN_PLAY)
      {
        OnPlaySong(m_song);
        return true;
      }
      return false;
    }
    break;

    case GUI_MSG_NOTIFY_ALL:
    {
      if (!IsActive())
        break;
      if (const std::shared_ptr<CFileItem> changed{
              CGUILibraryAnnouncementHandler::LibraryChangeOf(message, *m_song)})
      {
        OnLibraryChange(*changed, CGUILibraryAnnouncementHandler::ChangedAspectsOf(message));
        return true;
      }
    }
    break;
  }

  return CGUIDialog::OnMessage(message);
}

void CGUIDialogSongInfo::OnLibraryChange(const CFileItem& item,
                                         const std::set<MEDIA::Capability>& changed)
{
  // What alone changed, such as the user rating, is in the report; anything else is asked again,
  // with the song's album and people
  if (changed.empty() ||
      m_song->UpdateInfo(item, true, MultipleEpisodes::DONT_GROUP_MULTIPLE_EPISODES, changed) !=
          CFileItem::InfoUpdate::PARTIAL)
  {
    CFileItem shown{item};
    if (!SetSong(&shown))
      return;
  }
  Update();
}

bool CGUIDialogSongInfo::OnAction(const CAction& action)
{
  if (action.GetID() == ACTION_INCREASE_RATING || action.GetID() == ACTION_DECREASE_RATING)
  {
    KODI::UTILS::CUserRatingSteps::GetInstance().ChangeBy(
        *m_song, action.GetID() == ACTION_INCREASE_RATING ? 1 : -1);
    return true;
  }
  else if (action.GetID() == ACTION_SHOW_INFO)
  {
    Close();
    return true;
  }
  return CGUIDialog::OnAction(action);
}

bool CGUIDialogSongInfo::OnBack(int actionID)
{
  m_cancelled = true;
  return CGUIDialog::OnBack(actionID);
}

void CGUIDialogSongInfo::FetchComplete()
{
  //Trigger the event to indicate data has been fetched
  m_event.Set();
}

void CGUIDialogSongInfo::OnInitWindow()
{
  // Enable album info button when we know album
  CONTROL_ENABLE_ON_CONDITION(CONTROL_ALBUMINFO, m_album != nullptr);

  CONTROL_ENABLE_ON_CONDITION(CONTROL_USERRATING,
                              MEDIA::Can(*m_song, MEDIA::Capability::USER_RATING));
  CONTROL_ENABLE_ON_CONDITION(CONTROL_BTN_GET_THUMB,
                              MEDIA::Can(*m_song, MEDIA::Capability::CHOOSE_ART));

  SET_CONTROL_HIDDEN(CONTROL_BTN_REFRESH);
  SET_CONTROL_LABEL(CONTROL_USERRATING, 38023);
  SET_CONTROL_LABEL(CONTROL_BTN_GET_THUMB, 13511);
  SET_CONTROL_LABEL(CONTROL_ALBUMINFO, 10523);
  SET_CONTROL_LABEL(CONTROL_BTN_PLAY, 208);

  CGUIDialog::OnInitWindow();
}

void CGUIDialogSongInfo::Update()
{
  // The role as the label, the person as the second
  CFileItemList items;
  for (const auto& person : m_people)
  {
    auto item{std::make_shared<CFileItem>(*person)};
    item->SetLabel(LIBRARIES::CreditOf(*person)->role);
    item->SetLabel2(person->GetLabel());
    items.Add(std::move(item));
  }
  CGUIMessage message(GUI_MSG_LABEL_BIND, GetID(), CONTROL_LIST, 0, 0, &items);
  OnMessage(message);
}

void CGUIDialogSongInfo::SetAlbum(const std::shared_ptr<CFileItem>& album)
{
  m_album = album;
}

void CGUIDialogSongInfo::SetPeople(const CFileItemList& people)
{
  m_people.Clear();
  // The song's artists show as the song's own
  for (const auto& person : people)
  {
    const std::optional<LIBRARIES::Credit> credit{LIBRARIES::CreditOf(*person)};
    if (credit && !StringUtils::EqualsNoCase(credit->role, LIBRARIES::ROLE::ARTIST))
      m_people.Add(person);
  }
}

bool CGUIDialogSongInfo::SetSong(CFileItem* item)
{
  *m_song = *item;
  m_event.Reset();
  m_cancelled = false;  // SetSong happens before win_init
  // In a separate job fetch song info and fill list of art types.
  int jobid =
      CServiceBroker::GetJobManager()->AddJob(new CGetSongInfoJob(), nullptr, CJob::PRIORITY_LOW);

  // Wait to get all data before show, allowing user to cancel if fetch is slow
  if (!CGUIDialogBusy::WaitOnEvent(m_event, TIME_TO_BUSY_DIALOG))
  {
    // Cancel job still waiting in queue (unlikely)
    CServiceBroker::GetJobManager()->CancelJob(jobid);
    // Flag to stop job already in progress
    m_cancelled = true;
    return false;
  }
  return true;
}

void CGUIDialogSongInfo::SetArtTypeList(CFileItemList& artlist)
{
  m_artTypeList.Copy(artlist);
}

CFileItemPtr CGUIDialogSongInfo::GetCurrentListItem(int offset)
{
  return m_song;
}

std::string CGUIDialogSongInfo::GetContent()
{
  return "songs";
}

// Allow user to choose artwork for the song
void CGUIDialogSongInfo::OnGetArt()
{
  std::string type = MUSIC_UTILS::ShowSelectArtTypeDialog(
      m_artTypeList, CServiceBroker::GetLibraryManager().GetArtOptions(*m_song, "").addArtType);
  if (type.empty())
    return; // Cancelled

  // The library of the item offers the images and stores the choice
  if (const std::optional<std::string> art{ART::ChooseArt(*m_song, type)})
  {
    m_song->SetArt(type, *art);
    for (const auto& artitem : m_artTypeList)
    {
      if (artitem->GetProperty("artType") == type)
      {
        artitem->SetArt(ART::TYPE::THUMB, *art);
        ART::LabelArtChoice(*artitem, ART::GetArtTypeLabel(type), *m_song, type);
        break;
      }
    }
  }

  // Re-open the art type selection dialog as we come back from
  // the image selection dialog
  OnGetArt();
}

void CGUIDialogSongInfo::OnSetUserrating()
{
  int userrating = MUSIC_UTILS::ShowSelectRatingDialog(m_song->GetMusicInfoTag()->GetUserrating());
  if (userrating < 0 || userrating == m_song->GetMusicInfoTag()->GetUserrating())
    return; // Nothing selected, so rating unchanged

  LIBRARIES::ItemChanges changes;
  changes.userRating = std::min(userrating, 10);
  LIBRARIES::UpdateItemWaiting(*m_song, changes);
}

void CGUIDialogSongInfo::ShowFor(CFileItem* pItem)
{
  if (pItem->IsFolder())
    return;
  if (!MUSIC::IsMusicDb(*pItem))
    pItem->LoadMusicTag();
  if (!pItem->HasMusicInfoTag())
    return;

  CGUIDialogSongInfo *dialog = CServiceBroker::GetGUI()->GetWindowManager().
    GetWindow<CGUIDialogSongInfo>(WINDOW_DIALOG_SONG_INFO);
  if (dialog)
  {
    if (dialog->SetSong(pItem))  // Fetch full song info asynchronously
      dialog->Open();
  }
}

void CGUIDialogSongInfo::OnPlaySong(const std::shared_ptr<CFileItem>& item)
{
  Close(true);
  MUSIC_UTILS::PlayItem(item, "");
}

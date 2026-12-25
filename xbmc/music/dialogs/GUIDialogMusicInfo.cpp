/*
 *  Copyright (C) 2005-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "GUIDialogMusicInfo.h"

#include "FileItem.h"
#include "FileItemList.h"
#include "GUIUserMessages.h"
#include "ServiceBroker.h"
#include "TextureCache.h"
#include "URL.h"
#include "addons/Scraper.h"
#include "dialogs/ArtChooser.h"
#include "dialogs/GUIDialogBusy.h"
#include "dialogs/GUIDialogFileBrowser.h"
#include "dialogs/GUIDialogProgress.h"
#include "dialogs/ImageChoices.h"
#include "filesystem/Directory.h"
#include "filesystem/MusicDatabaseDirectory/DirectoryNode.h"
#include "filesystem/MusicDatabaseDirectory/QueryParams.h"
#include "guilib/GUIComponent.h"
#include "guilib/GUIWindowManager.h"
#include "imagefiles/ImageFileURL.h"
#include "input/actions/Action.h"
#include "input/actions/ActionIDs.h"
#include "jobs/JobManager.h"
#include "library/DatabaseBackend.h"
#include "library/ILibraryBackend.h"
#include "library/LibraryManager.h"
#include "library/LibraryNode.h"
#include "library/LibraryPresentation.h"
#include "library/MediaPath.h"
#include "media/ItemCapabilities.h"
#include "media/LibraryItemReference.h"
#include "messaging/helpers/DialogOKHelper.h"
#include "music/MusicDatabase.h"
#include "music/MusicDbPaths.h"
#include "music/MusicFileItemClassify.h"
#include "music/MusicLibraryQueue.h"
#include "music/MusicThumbLoader.h"
#include "music/MusicUtils.h"
#include "music/dialogs/GUIDialogSongInfo.h"
#include "music/infoscanner/MusicInfoScanner.h"
#include "music/tags/MusicInfoTag.h"
#include "resources/LocalizeStrings.h"
#include "resources/ResourcesComponent.h"
#include "settings/MediaSourceSettings.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "storage/MediaManager.h"
#include "utils/ArtTypes.h"
#include "utils/ArtUtils.h"
#include "utils/Artwork.h"
#include "utils/DefaultArt.h"
#include "utils/FileExtensionProvider.h"
#include "utils/FileUtils.h"
#include "utils/ItemProperties.h"
#include "utils/LibraryItemUpdateJob.h"
#include "utils/PlaceholderPaths.h"
#include "utils/ProgressJob.h"
#include "utils/StringUtils.h"
#include "utils/URIUtils.h"

using namespace XFILE;
using namespace MUSIC_INFO;
using namespace MUSICDATABASEDIRECTORY;
using namespace KODI;
using namespace KODI::MESSAGING;
using KODI::MEDIA::MediaSection;

#define CONTROL_BTN_REFRESH      6
#define CONTROL_USERRATING       7
#define CONTROL_BTN_PLAY 8
#define CONTROL_BTN_GET_THUMB   10
#define CONTROL_ARTISTINFO      12

#define CONTROL_LIST            50

#define TIME_TO_BUSY_DIALOG 500

namespace
{
//! An album without a thumb in the library shows the one in its folder, such as folder.jpg
void FillThumbFromAlbumFolder(CFileItem& item, const std::string& albumPath)
{
  if (albumPath.empty() || item.HasArt(ART::TYPE::THUMB))
    return;

  CFileItem folderItem(albumPath, true);
  CMusicThumbLoader loader;
  if (loader.FillThumb(folderItem))
    item.SetArt(ART::TYPE::THUMB, folderItem.GetArt(ART::TYPE::THUMB));
}

/*!
 * \brief What the dialog lists for an item, from its library: an artist's discography, else the
 * albums it is credited on, with their years; an album's songs of every disc, in their order.
 */
void ListChildren(const CFileItem& item, bool artist, CFileItemList& children)
{
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  if (!reference)
    return;
  if (artist)
  {
    const LIBRARIES::Relation discography{false, std::string{LIBRARIES::RELATED::DISCOGRAPHY}};
    if (!CDirectory::GetDirectory(LIBRARIES::CMediaPath::RelatedPath(*reference, discography),
                                  children, "", DIR_FLAG_DEFAULTS) ||
        children.IsEmpty())
    {
      children.Clear();
      CDirectory::GetDirectory(LIBRARIES::CMediaPath::WithinPath(*reference, MEDIA::TYPE::ALBUM),
                               children, "", DIR_FLAG_DEFAULTS);
    }
  }
  else
  {
    CDirectory::GetDirectory(LIBRARIES::CMediaPath::WithinPath(*reference, MEDIA::TYPE::SONG),
                             children, "", DIR_FLAG_DEFAULTS);
    children.Sort(SortBy::TRACK_NUMBER, SortOrder::ASCENDING);
  }

  CMusicThumbLoader loader;
  for (const auto& child : children)
  {
    const std::optional<MEDIA::ItemReference> listed{MEDIA::ReferenceOf(*child)};
    // An album in no library shows the default cover; the local databases give no art yet
    if (!listed)
      child->SetArt(ART::TYPE::THUMB, ART::DEFAULT::ALBUM_COVER);
    else if (listed->IsLocal())
      loader.LoadItem(child.get());
    if (artist)
    {
      const int year{child->GetMusicInfoTag()->GetYear()};
      child->SetLabel2(year > 0 ? std::to_string(year) : "");
    }
  }
}
} // namespace

class CGetInfoJob : public CJob
{
public:
  ~CGetInfoJob(void) override = default;

  // Fetch full album/artist information including art types list
  bool DoWork() override
  {
    CGUIDialogMusicInfo *dialog = CServiceBroker::GetGUI()->GetWindowManager().
	  GetWindow<CGUIDialogMusicInfo>(WINDOW_DIALOG_MUSIC_INFO);
    if (!dialog)
      return false;
    if (dialog->IsCancelled())
      return false;
    CFileItemPtr m_item = dialog->GetCurrentListItem();
    LoadLibraryItem(*dialog, *m_item);
    if (dialog->IsCancelled())
      return false;

    // The local databases give no art yet, and refreshing and choosing art read their own data
    const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(*m_item)};
    if (reference && reference->IsLocal())
    {
      if (!LoadLocalInfo(*dialog, *reference))
        return false;
      /*
        Load current art (to CGUIListItem.m_art)
        For albums this includes related artist(s) art and artist fanart set as
        fallback album fanart.
        Clear item art first to ensure fresh not cached/partial art
      */
      m_item->ClearArt();
      CMusicThumbLoader loader;
      loader.LoadItem(m_item.get());
      if (!dialog->IsArtistInfo())
        FillThumbFromAlbumFolder(*m_item, dialog->GetItemArtPath());
    }

    // Fill vector of possible art types with current art, when it exists,
    // for display on the art type selection dialog
    CFileItemList artlist;
    MUSIC_UTILS::FillArtTypesList(*m_item, artlist);
    dialog->SetArtTypeList(artlist);
    if (dialog->IsCancelled())
      return false;

    // Tell waiting MusicDialog that job is complete
    dialog->FetchComplete();

    return true;
  }

private:
  //! The item as its library has it now, else as listed, its children, and of an album its artist
  static void LoadLibraryItem(CGUIDialogMusicInfo& dialog, CFileItem& item)
  {
    // A person shown as an artist stays one, with the albums it is credited on as discography
    const bool person{LIBRARIES::IsShownAsArtist(item)};
    const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
    if (reference)
    {
      if (const std::shared_ptr<CFileItem> loaded{
              CServiceBroker::GetLibraryManager().GetItem(*reference)})
      {
        const std::string path{item.GetPath()};
        item = CFileItem{*loaded, path};
        item.SetFolder(true);
        if (person)
          LIBRARIES::ShowAsArtist(item);
      }
    }

    CFileItemList children;
    ListChildren(item, item.GetMusicInfoTag()->GetMediaType() == MEDIA::TYPE::ARTIST, children);
    CFileItemList albumArtists;
    if (reference && reference->type == MEDIA::TYPE::ALBUM)
      CServiceBroker::GetLibraryManager().ListPeopleOf(*reference, LIBRARIES::ROLE::ALBUM_ARTIST,
                                                       albumArtists);
    dialog.SetLibraryItem(children, albumArtists.IsEmpty() ? nullptr : albumArtists[0]);
  }

  //! What refreshing and choosing art read of a local artist or album, and where its art can be
  static bool LoadLocalInfo(CGUIDialogMusicInfo& dialog, const MEDIA::ItemReference& reference)
  {
    const std::optional<int> id{LIBRARIES::CDatabaseBackend::IdOf(reference)};
    CMusicDatabase database;
    if (!id || !database.Open())
      return false;
    if (reference.type == MEDIA::TYPE::ARTIST)
    {
      CArtist artist;
      if (!database.GetArtist(*id, artist))
        return false;

      // Get artist folder where local art could be found
      // Get the *name* of the folder for this artist within the Artist Info folder (may not exist).
      // If there is no Artist Info folder specified in settings this will be blank
      database.GetArtistPath(artist, artist.strPath);
      // Get the old location for those album artists with a unique folder (local to music files)
      // If there is no folder for the artist and *only* the artist this will be blank
      std::string oldartistpath;
      bool oldpathfound = database.GetOldArtistPath(artist.idArtist, oldartistpath);

      // Set up path for *item folder when browsing for art, by default this is
      // in the Artist Info Folder (when it exists), but could end up blank
      std::string artistItemPath = artist.strPath;
      if (!CDirectory::Exists(artistItemPath))
      {
        // Fall back local to music files (historic location for those album artists with a unique folder)
        // although there may not be such a unique folder for the arist
        if (oldpathfound)
          artistItemPath = oldartistpath;
        else
          // Fall back further to browse the Artist Info Folder itself
          artistItemPath = CServiceBroker::GetSettingsComponent()->GetSettings()->GetString(
              CSettings::SETTING_MUSICLIBRARY_ARTISTSFOLDER);
      }
      dialog.SetArtist(artist, oldartistpath, artistItemPath);
      return true;
    }

    CAlbum album;
    if (!database.GetAlbum(*id, album))
      return false;
    // Get album folder where local art could be found
    database.GetAlbumPath(*id, album.strPath);
    dialog.SetAlbum(album, album.strPath);
    return true;
  }
};

class CRefreshInfoJob : public CProgressJob
{
public:
  CRefreshInfoJob(CGUIDialogProgress* progressDialog)
    : CProgressJob(nullptr)
  {
    if (progressDialog)
      SetProgressIndicators(nullptr, progressDialog);
    SetAutoClose(true);
  }

  ~CRefreshInfoJob(void) override = default;

  // Refresh album/artist information including art types list
  bool DoWork() override
  {
    CGUIDialogMusicInfo *dialog = CServiceBroker::GetGUI()->GetWindowManager().
	  GetWindow<CGUIDialogMusicInfo>(WINDOW_DIALOG_MUSIC_INFO);
    if (!dialog)
      return false;
    if (dialog->IsCancelled())
      return false;
    CFileItemPtr m_item = dialog->GetCurrentListItem();
    CMusicInfoTag& tag = *m_item->GetMusicInfoTag();
    CArtist& m_artist = dialog->GetArtist();
    CAlbum& m_album = dialog->GetAlbum();

    CGUIDialogProgress* dlgProgress = GetProgressDialog();
    CMusicDatabase database;
    database.Open();
    if (tag.GetMediaType() == MEDIA::TYPE::ARTIST)
    {
      ADDON::ScraperPtr scraper;
      if (!database.GetScraper(m_artist.idArtist, ADDON::ContentType::ARTISTS, scraper))
        return false;

      if (dlgProgress->IsCanceled())
        return false;
      database.ClearArtistLastScrapedTime(m_artist.idArtist);

      if (dlgProgress->IsCanceled())
        return false;
      CMusicInfoScanner scanner;
      if (scanner.UpdateArtistInfo(m_artist, scraper, true, dlgProgress) !=
          CInfoScanner::InfoRet::ADDED)
        return false;
      else
        // Tell info dialog, so can show message
        dialog->SetScrapedInfo(true);

      if (dlgProgress->IsCanceled())
        return false;
      //That changed DB and m_artist, now update dialog item with new info and art
      tag.SetArtist(m_artist);
      CMusicDatabase::SetPropertiesFromArtist(*m_item, m_artist);
    }
    else
    {
      // an album
      ADDON::ScraperPtr scraper;
      if (!database.GetScraper(m_album.idAlbum, ADDON::ContentType::ALBUMS, scraper))
        return false;

      if (dlgProgress->IsCanceled())
        return false;
      database.ClearAlbumLastScrapedTime(m_album.idAlbum);

      if (dlgProgress->IsCanceled())
        return false;
      CMusicInfoScanner scanner;
      if (scanner.UpdateAlbumInfo(m_album, scraper, true, GetProgressDialog()) !=
          CInfoScanner::InfoRet::ADDED)
        return false;
      else
        // Tell info dialog, so can show message
        dialog->SetScrapedInfo(true);

      if (dlgProgress->IsCanceled())
        return false;
      //That changed DB and m_album, now update dialog item with new info and art
      // Album songs are unchanged by refresh (even with Musicbrainz sync?)
      tag.SetAlbum(m_album);
      CMusicDatabase::SetPropertiesFromAlbum(*m_item, m_album);
    }
    database.Close();

    // What the dialog lists, as the library has it now
    CFileItemList children;
    ListChildren(*m_item, dialog->IsArtistInfo(), children);
    dialog->SetChildren(children);

    if (dlgProgress->IsCanceled())
      return false;
    /*
    Load current art (to CGUIListItem.m_art)
    For albums this includes related artist(s) art and artist fanart set as
    fallback album fanart.
    Clear item art first to ensure fresh not cached/partial art
    */
    m_item->ClearArt();
    CMusicThumbLoader loader;
    loader.LoadItem(m_item.get());
    if (!dialog->IsArtistInfo())
      FillThumbFromAlbumFolder(*m_item, dialog->GetItemArtPath());

    if (dlgProgress->IsCanceled())
      return false;
    // Fill vector of possible art types with current art, when it exists,
    // for display on the art type selection dialog
    CFileItemList artlist;
    MUSIC_UTILS::FillArtTypesList(*m_item, artlist);
    dialog->SetArtTypeList(artlist);
    if (dialog->IsCancelled())
      return false;

    // Tell waiting MusicDialog that job is complete
    MarkFinished();
    return true;
  }
};

CGUIDialogMusicInfo::CGUIDialogMusicInfo(void)
  : CGUIDialog(WINDOW_DIALOG_MUSIC_INFO, "DialogMusicInfo.xml"),
    m_albumSongs(new CFileItemList),
    m_item(new CFileItem),
    m_artTypeList(new CFileItemList)
{
  SetLoadType(KEEP_IN_MEMORY);
}

CGUIDialogMusicInfo::~CGUIDialogMusicInfo(void)
{
}

bool CGUIDialogMusicInfo::OnMessage(CGUIMessage& message)
{
  switch ( message.GetMessage() )
  {
  case GUI_MSG_WINDOW_DEINIT:
    {
      m_artTypeList->Clear();
      // For albums update user rating if it has changed
      if (!m_bArtistInfo && m_startUserrating != m_item->GetMusicInfoTag()->GetUserrating())
      {
        KODI::LIBRARIES::ItemChanges changes;
        changes.userRating = m_item->GetMusicInfoTag()->GetUserrating();
        KODI::LIBRARIES::UpdateItemWaiting(*m_item, changes);
      }

      CGUIMessage msg(GUI_MSG_LABEL_RESET, GetID(), CONTROL_LIST);
      OnMessage(msg);
      m_albumSongs->Clear();
    }
    break;

  case GUI_MSG_WINDOW_INIT:
    {
      CGUIDialog::OnMessage(message);
      Update();
      m_cancelled = false;
      return true;
    }
    break;


  case GUI_MSG_CLICKED:
    {
      int iControl = message.GetSenderId();
      if (iControl == CONTROL_USERRATING)
      {
        OnSetUserrating();
      }
      else if (iControl == CONTROL_BTN_REFRESH)
      {
        RefreshInfo();
        return true;
      }
      else if (iControl == CONTROL_BTN_GET_THUMB)
      {
        OnGetArt();
        return true;
      }
      else if (iControl == CONTROL_ARTISTINFO)
      {
        if (m_bArtistInfo || !m_albumArtist)
          return true;
        CFileItem artist{*m_albumArtist};
        Close(true);
        ShowFor(&artist);
        return true;
      }
      else if (iControl == CONTROL_LIST)
      {
        int iAction = message.GetParam1();
        if (m_bArtistInfo && (ACTION_SELECT_ITEM == iAction || ACTION_MOUSE_LEFT_CLICK == iAction))
        {
          // An album of the discography in no library has nothing to show
          if (const std::shared_ptr<CFileItem> album{SelectedLibraryItem()})
          {
            Close(true);
            ShowFor(album.get());
            return true;
          }
        }
      }
      else if (iControl == CONTROL_BTN_PLAY)
      {
        // An artist plays the album selected in its discography, if there is one in a library
        std::shared_ptr<CFileItem> played{m_bArtistInfo ? SelectedLibraryItem() : nullptr};
        OnPlayItem(played ? played : std::make_shared<CFileItem>(*m_item));
        return true;
      }
    }
    break;
  }

  return CGUIDialog::OnMessage(message);
}

bool CGUIDialogMusicInfo::OnAction(const CAction &action)
{
  int userrating = m_item->GetMusicInfoTag()->GetUserrating();
  if (action.GetID() == ACTION_INCREASE_RATING || action.GetID() == ACTION_DECREASE_RATING)
  {
    if (MEDIA::Can(*m_item, MEDIA::Capability::USER_RATING))
      SetUserrating(action.GetID() == ACTION_INCREASE_RATING ? userrating + 1 : userrating - 1);
    return true;
  }
  else if (action.GetID() == ACTION_SHOW_INFO)
  {
    Close();
    return true;
  }
  return CGUIDialog::OnAction(action);
}

bool CGUIDialogMusicInfo::SetItem(CFileItem* item)
{
  *m_item = *item;
  m_event.Reset();
  m_cancelled = false;  // Happens before win_init

  // In a separate job fetch info and fill list of art types.
  int jobid =
      CServiceBroker::GetJobManager()->AddJob(new CGetInfoJob(), nullptr, CJob::PRIORITY_LOW);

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

void CGUIDialogMusicInfo::SetAlbum(const CAlbum& album, const std::string &path)
{
  m_album = album;
  m_itemArtPath = path;
}

void CGUIDialogMusicInfo::SetArtist(const CArtist& artist,
                                    const std::string& path,
                                    const std::string& itemArtPath)
{
  m_artist = artist;
  m_fallbackartpath = path;
  m_itemArtPath = itemArtPath;
}

void CGUIDialogMusicInfo::SetLibraryItem(const CFileItemList& children,
                                         const std::shared_ptr<CFileItem>& albumArtist)
{
  m_album = CAlbum{};
  m_artist = CArtist{};
  m_albumArtist = albumArtist;
  m_bArtistInfo = m_item->GetMusicInfoTag()->GetMediaType() == MEDIA::TYPE::ARTIST;
  m_startUserrating = m_item->GetMusicInfoTag()->GetUserrating();
  m_fallbackartpath.clear();
  m_itemArtPath.clear();
  m_hasRefreshed = false;
  SetChildren(children);
}

void CGUIDialogMusicInfo::SetChildren(const CFileItemList& children) const
{
  m_albumSongs->Clear();
  m_albumSongs->Append(children);
}

std::shared_ptr<CFileItem> CGUIDialogMusicInfo::SelectedLibraryItem()
{
  CGUIMessage msg(GUI_MSG_ITEM_SELECTED, GetID(), CONTROL_LIST);
  CServiceBroker::GetGUI()->GetWindowManager().SendMessage(msg);
  const int selected{msg.GetParam1()};
  if (selected < 0 || selected >= m_albumSongs->Size() ||
      !MEDIA::ReferenceOf(*m_albumSongs->Get(selected)))
    return nullptr;
  return m_albumSongs->Get(selected);
}

void CGUIDialogMusicInfo::Update()
{
  if (m_bArtistInfo)
  {
    SET_CONTROL_HIDDEN(CONTROL_ARTISTINFO);
    SET_CONTROL_HIDDEN(CONTROL_USERRATING);

    CGUIMessage message(GUI_MSG_LABEL_BIND, GetID(), CONTROL_LIST, 0, 0, m_albumSongs.get());
    OnMessage(message);

  }
  else
  {
    if (!m_albumArtist)
      SET_CONTROL_HIDDEN(CONTROL_ARTISTINFO);
    else
      SET_CONTROL_VISIBLE(CONTROL_ARTISTINFO);
    SET_CONTROL_VISIBLE(CONTROL_USERRATING);

    CGUIMessage message(GUI_MSG_LABEL_BIND, GetID(), CONTROL_LIST, 0, 0, m_albumSongs.get());
    OnMessage(message);

  }

  CONTROL_ENABLE_ON_CONDITION(CONTROL_BTN_REFRESH, MEDIA::Can(*m_item, MEDIA::Capability::REFRESH));
  CONTROL_ENABLE_ON_CONDITION(CONTROL_USERRATING,
                              MEDIA::Can(*m_item, MEDIA::Capability::USER_RATING));
  CONTROL_ENABLE_ON_CONDITION(CONTROL_BTN_GET_THUMB,
                              MEDIA::Can(*m_item, MEDIA::Capability::CHOOSE_ART));
}

void CGUIDialogMusicInfo::SetLabel(int iControl, const std::string& strLabel)
{
  if (strLabel.empty())
  {
    SET_CONTROL_LABEL(iControl, 416);
  }
  else
  {
    SET_CONTROL_LABEL(iControl, strLabel);
  }
}

void CGUIDialogMusicInfo::OnInitWindow()
{
  SET_CONTROL_LABEL(CONTROL_BTN_REFRESH, 184);
  SET_CONTROL_LABEL(CONTROL_USERRATING, 38023);
  SET_CONTROL_LABEL(CONTROL_BTN_GET_THUMB, 13511);
  SET_CONTROL_LABEL(CONTROL_ARTISTINFO, 21891);
  SET_CONTROL_LABEL(CONTROL_BTN_PLAY, 208);

  if (m_bArtistInfo)
  {
    SET_CONTROL_HIDDEN(CONTROL_ARTISTINFO);
    SET_CONTROL_HIDDEN(CONTROL_USERRATING);
    SET_CONTROL_HIDDEN(CONTROL_BTN_PLAY);
  }
  CGUIDialog::OnInitWindow();
}

void CGUIDialogMusicInfo::FetchComplete()
{
  //Trigger the event to indicate data has been fetched
  m_event.Set();
}


void CGUIDialogMusicInfo::RefreshInfo()
{
  if (!MEDIA::Can(*m_item, MEDIA::Capability::REFRESH))
    return;

  if (KODI::LIBRARIES::CLibraryManager::IsBackendItem(*m_item))
  {
    if (KODI::LIBRARIES::RefreshItemWaiting(*m_item))
      Close();
    return;
  }

  // Check if scanning
  if (CMusicLibraryQueue::GetInstance().IsScanningLibrary())
  {
    HELPERS::ShowOKDialogText(CVariant{ 189 }, CVariant{ 14057 });
    return;
  }

  CGUIDialogProgress* dlgProgress = CServiceBroker::GetGUI()->GetWindowManager().
    GetWindow<CGUIDialogProgress>(WINDOW_DIALOG_PROGRESS);
  if (!dlgProgress)
    return;

  if (m_bArtistInfo)
  { // Show dialog box indicating we're searching for the artist
    dlgProgress->SetHeading(CVariant{ 21889 });
    dlgProgress->SetLine(0, CVariant{ m_artist.strArtist });
    dlgProgress->SetLine(1, CVariant{ "" });
    dlgProgress->SetLine(2, CVariant{ "" });
  }
  else
  { // Show dialog box indicating we're searching for the album
    dlgProgress->SetHeading(CVariant{ 185 });
    dlgProgress->SetLine(0, CVariant{ m_album.strAlbum });
    dlgProgress->SetLine(1, CVariant{ m_album.strArtistDesc });
    dlgProgress->SetLine(2, CVariant{ "" });
  }
  dlgProgress->Open();

  SetScrapedInfo(false);
  // Start separate job to scrape info and fill list of art types.
  CServiceBroker::GetJobManager()->AddJob(new CRefreshInfoJob(dlgProgress), nullptr,
                                          CJob::PRIORITY_HIGH);

  // Wait for refresh to complete or be canceled, but render every 10ms so that the
  // pointer movements works on dialog even when job is reporting progress infrequently
  if (dlgProgress)
    dlgProgress->Wait(10);

  if (dlgProgress->IsCanceled())
  {
    return;
  }

  // Show message when scraper was unsuccessful
  if (!HasScrapedInfo())
  {
    if (m_bArtistInfo)
      HELPERS::ShowOKDialogText(CVariant{ 21889 }, CVariant{ 20199 });
    else
      HELPERS::ShowOKDialogText(CVariant{ 185 }, CVariant{ 500 });
    return;
  }

  //  Show new values on screen
  Update();
  m_hasRefreshed = true;

  if (dlgProgress)
    dlgProgress->Close();
}

void CGUIDialogMusicInfo::SetUserrating(int userrating) const
{
  userrating = std::max(userrating, 0);
  userrating = std::min(userrating, 10);
  if (userrating != m_item->GetMusicInfoTag()->GetUserrating())
  {
    m_item->GetMusicInfoTag()->SetUserrating(userrating);
  }
}

CFileItemPtr CGUIDialogMusicInfo::GetCurrentListItem(int offset)
{
  return m_item;
}

std::string CGUIDialogMusicInfo::GetContent()
{
  if (m_item->GetMusicInfoTag()->GetMediaType() == MEDIA::TYPE::ARTIST)
    return "artists";
  else
    return "albums";
}

void CGUIDialogMusicInfo::AddItemPathToFileBrowserSources(std::vector<CMediaSource>& sources,
                                                          const CFileItem& item)
{
  std::string itemDir;
  std::string artistFolder;

  itemDir = item.GetPath();
  if (item.HasMusicInfoTag())
  {
    const MEDIA::TYPE type = item.GetMusicInfoTag()->GetMediaType();
    if (type == MEDIA::TYPE::SONG)
      itemDir = URIUtils::GetParentPath(item.GetMusicInfoTag()->GetURL());

    // For artist add Artist Info Folder path to browser sources
    if (type == MEDIA::TYPE::ARTIST)
    {
      artistFolder = CServiceBroker::GetSettingsComponent()->GetSettings()->GetString(CSettings::SETTING_MUSICLIBRARY_ARTISTSFOLDER);
      if (!artistFolder.empty() && artistFolder.compare(itemDir) == 0)
        itemDir.clear();  // skip *item when artist not have a unique path
    }
  }
  // Add "*Item folder" path to file browser sources
  if (!itemDir.empty() && CDirectory::Exists(itemDir))
  {
    CMediaSource itemSource;
    itemSource.strName = CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(36041);
    itemSource.strPath = itemDir;
    sources.push_back(itemSource);
  }

  // For artist add Artist Info Folder path to browser sources
  if (!artistFolder.empty() && CDirectory::Exists(artistFolder))
  {
    CMediaSource itemSource;
    itemSource.strName =
        "* " + CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(20223);
    itemSource.strPath = artistFolder;
    sources.push_back(itemSource);
  }
}

void CGUIDialogMusicInfo::SetArtTypeList(CFileItemList& artlist)
{
  m_artTypeList->Clear();
  m_artTypeList->Copy(artlist);
}

/*
Allow user to choose artwork for the artist or album
For each type of art the options are:
1.  Current art
2.  Local art (thumb found by filename)
3.  Remote art (scraped list of urls from online sources e.g. fanart.tv)
5.  Embedded art (@todo)
6.  None
*/
void CGUIDialogMusicInfo::OnGetArt()
{
  const bool isBackendItem{KODI::LIBRARIES::CLibraryManager::IsBackendItem(*m_item)};
  std::string type = MUSIC_UTILS::ShowSelectArtTypeDialog(
      *m_artTypeList,
      !isBackendItem || CServiceBroker::GetLibraryManager().GetArtOptions(*m_item, "").addArtType);
  if (type.empty())
    return; // Cancelled

  if (isBackendItem)
  {
    if (const std::optional<std::string> art{ART::ChooseArt(*m_item, type)})
    {
      m_item->SetArt(type, *art);
      for (const auto& artitem : *m_artTypeList)
      {
        if (artitem->GetProperty("artType") == type)
        {
          artitem->SetArt(ART::TYPE::THUMB, *art);
          ART::LabelArtChoice(*artitem, ART::GetArtTypeLabel(type), *m_item, type);
          break;
        }
      }
    }
    OnGetArt();
    return;
  }

  CFileItemList items;
  const KODI::ART::Artwork& primeArt = m_item->GetArt(); // art without fallbacks
  bool bHasArt = m_item->HasArt(type);
  bool bFallback(false);
  if (bHasArt)
  {
    // Check if that type of art is actually a fallback, e.g. artist fanart
    const auto i = primeArt.find(type);
    bFallback = (i == primeArt.end());
  }

  // Build list of possible images of that art type
  if (bHasArt)
  {
    // Add item for current artwork
    // For album it could be a fallback from artist
    CFileItemPtr item(new CFileItem(ART::CHOICE::CURRENT, false));
    item->SetArt(ART::TYPE::THUMB, m_item->GetArt(type));
    item->SetArt(ART::TYPE::ICON, ART::DEFAULT::PICTURE);
    ART::LabelArtChoice(*item,
                        CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(13512),
                        *m_item, type);
    items.Add(item);
  }

 // Grab the thumbnails of this art type scraped from the web
  std::vector<std::string> remotethumbs;
  // Art type is encoded into the scraper XML as optional "aspect=" field
  // Type "thumb" returns URLs for all types of art including those without aspect.
  // Those URL without aspect are also returned for all other type values.
  if (m_bArtistInfo)
    m_artist.thumbURL.GetThumbUrls(remotethumbs, type);
  else
    m_album.thumbURL.GetThumbUrls(remotethumbs, type);

  for (unsigned int i = 0; i < remotethumbs.size(); ++i)
  {
    CFileItemPtr item(new CFileItem(ART::CHOICE::RemoteOf(i), false));
    item->SetArt(ART::TYPE::THUMB, remotethumbs[i]);
    item->SetArt(ART::TYPE::ICON, ART::DEFAULT::PICTURE);
    item->SetLabel(CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(13513));

    items.Add(item);
  }

  // Local art
  std::string localArt;
  std::vector<std::string> paths;
  if (m_bArtistInfo)
  {
    // Individual artist subfolder within the Artist Information Folder
    paths.emplace_back(m_artist.strPath);
    // Fallback local to music files (when there is a unique folder)
    paths.emplace_back(m_fallbackartpath);
  }
  else
    // Album folder, when a unique one exists, no fallback
    paths.emplace_back(m_album.strPath);
  for (const auto& path : paths)
  {
    if (!localArt.empty() && CFileUtils::Exists(localArt))
      break;
    if (!path.empty())
    {
      CFileItem item(path, true);
      if (type == ART::TYPE::THUMB)
        // Local music thumbnail images named by <musicthumbs>
        localArt = item.GetUserMusicThumb(true);
      else
      { // Check case and ext insenitively for local images with type as name
        // e.g. <arttype>.jpg
        CFileItemList items;
        CDirectory::GetDirectory(path, items,
            CServiceBroker::GetFileExtensionProvider().GetPictureExtensions(),
            DIR_FLAG_NO_FILE_DIRS | DIR_FLAG_READ_CACHE | DIR_FLAG_NO_FILE_INFO);

        for (int j = 0; j < items.Size(); j++)
        {
          std::string strCandidate = URIUtils::GetFileName(items[j]->GetPath());
          URIUtils::RemoveExtension(strCandidate);
          if (StringUtils::EqualsNoCase(strCandidate, type))
          {
            localArt = items[j]->GetPath();
            break;
          }
        }
      }
    }
  }
  if (!localArt.empty() && CFileUtils::Exists(localArt))
  {
    CFileItemPtr item(new CFileItem("Local Art: " + localArt, false));
    item->SetArt(ART::TYPE::THUMB, localArt);
    item->SetLabel(
        CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(13514)); // "Local art"
    items.Add(item);
  }

  // No art
  if (bHasArt && !bFallback)
  { // Actually has this type of art (not a fallback) so
    // allow the user to delete it by selecting "no art".
    CFileItemPtr item(new CFileItem(ART::CHOICE::NONE, false));
    if (m_bArtistInfo)
      item->SetArt(ART::TYPE::ICON, ART::DEFAULT::ARTIST);
    else
      item->SetArt(ART::TYPE::ICON, ART::DEFAULT::ALBUM_COVER);
    item->SetLabel(CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(13515));
    items.Add(item);
  }

  //! @todo: Add support for extracting embedded art from song files to use for album

  // Clear local images of this type from cache so user will see any recent
  // local file changes immediately
  for (auto& item : items)
  {
    // Skip images from remote sources, recache done by refresh (could be slow)
    if (ART::CHOICE::RemoteIndexOf(item->GetPath()))
      continue;
    std::string thumb(item->GetArt(ART::TYPE::THUMB));
    if (thumb.empty())
      continue;
    CURL url(IMAGE_FILES::CImageFileURL(thumb).GetTargetFile());
    // Skip images from remote sources (current thumb could be remote)
    if (url.IsProtocol("http") || url.IsProtocol("https"))
      continue;
    CServiceBroker::GetTextureCache()->ClearCachedImage(thumb);
  }

  // Show list of possible art for user selection
  // Note that during selection thumbs of *all* images shown are cached. When
  // browsing folders there could be many irrelevant thumbs cached that are
  // never used by Kodi again, but there is no obvious way to clear these
  // thumbs from the cache automatically.
  std::string result;
  std::vector<CMediaSource> sources(
      CMediaSourceSettings::GetInstance().GetSources(MediaSection::MUSIC));
  CFileItem pathItem(m_itemArtPath, false);
  pathItem.SetFolder(true);
  *pathItem.GetMusicInfoTag() = *m_item->GetMusicInfoTag();
  CGUIDialogMusicInfo::AddItemPathToFileBrowserSources(sources, pathItem);
  CServiceBroker::GetMediaManager().GetLocalDrives(sources);
  if (CGUIDialogFileBrowser::ShowAndGetImage(
          items, sources, CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(13511),
          result) &&
      result != ART::CHOICE::CURRENT)
  {
    // User didn't choose the one they have.
    // Overwrite with the new art or clear it
    std::string newArt;
    if (const auto index = ART::CHOICE::RemoteIndexOf(result))
      newArt = remotethumbs[*index];
    else if (result == ART::CHOICE::THUMB)
      newArt = m_item->GetArt(ART::TYPE::THUMB);
    else if (StringUtils::StartsWith(result, "Local Art: "))
      newArt = localArt;
    else if (CFileUtils::Exists(result))
      newArt = result;
    else // none
      newArt.clear();

    // Asynchronously update that type of art in the database and then
    // refresh artist, album and fallback art of currently playing song
    MUSIC_UTILS::UpdateArtJob(m_item, type, newArt);

    // Update local item and art list with current art
    m_item->SetArt(type, newArt);
    for (const auto& artitem : *m_artTypeList)
    {
      if (artitem->GetProperty("artType") == type)
      {
        artitem->SetArt(ART::TYPE::THUMB, newArt);
        ART::LabelArtChoice(*artitem, ART::GetArtTypeLabel(type), *m_item, type);
        break;
      }
    }
  }

  // Re-open the art type selection dialog as we come back from
  // the image selection dialog
  OnGetArt();
}

void CGUIDialogMusicInfo::OnSetUserrating() const
{
  int userrating = MUSIC_UTILS::ShowSelectRatingDialog(m_item->GetMusicInfoTag()->GetUserrating());
  if (userrating < 0) // Nothing selected, so rating unchanged
    return;

  SetUserrating(userrating);
}


void CGUIDialogMusicInfo::ShowForAlbum(int idAlbum)
{
  std::string path = StringUtils::Format("{}{}", MUSIC::DB_PATH::ALBUMS, idAlbum);
  CFileItem item(path, true); // An album, but IsAlbum() not set as didn't use SetAlbum()
  ShowFor(&item);
}

void CGUIDialogMusicInfo::ShowForArtist(int idArtist)
{
  std::string path = StringUtils::Format("{}{}", MUSIC::DB_PATH::ARTISTS, idArtist);
  CFileItem item(path, true);
  ShowFor(&item);
}

void CGUIDialogMusicInfo::ShowFor(CFileItem* pItem)
{
  if (pItem->IsParentFolder() || URIUtils::IsSpecial(pItem->GetPath()) ||
      StringUtils::StartsWithNoCase(pItem->GetPath(), ITEM::PLACEHOLDER::MUSIC_SEARCH))
    return; // nothing to do

  if (!pItem->IsFolder())
  { // Show Song information dialog
    CGUIDialogSongInfo::ShowFor(pItem);
    return;
  }

  int id{-1};
  MEDIA::TYPE type{MEDIA::TYPE::NONE};

  // We have a folder album/artist info dialog only shown for db items
  // or for music video with artist/album in music library
  const bool libraryItem{LIBRARIES::CLibraryManager::IsLibraryItem(*pItem)};
  if (libraryItem)
  {
    // A library item is shown as it is listed; the dialog loads it from its library
  }
  else if (MUSIC::IsMusicDb(*pItem))
  {
    if (!pItem->HasMusicInfoTag() || pItem->GetMusicInfoTag()->GetDatabaseId() < 1)
    {
      // Maybe only path is set, then set MusicInfoTag
      CQueryParams params;
      CDirectoryNode::GetDatabaseInfo(pItem->GetPath(), params);
      if (params.GetArtistId() > 0)
        pItem->GetMusicInfoTag()->SetDatabaseId(params.GetArtistId(), MEDIA::TYPE::ARTIST);
      else if (params.GetAlbumId() > 0)
        pItem->GetMusicInfoTag()->SetDatabaseId(params.GetAlbumId(), MEDIA::TYPE::ALBUM);
      else
        return; // nothing to do
    }
    id = pItem->GetMusicInfoTag()->GetDatabaseId();
    type = pItem->GetMusicInfoTag()->GetMediaType();
  }
  else if (pItem->HasProperty(ITEM::PROPERTY::ARTIST_MUSICID))
  {
    id = pItem->GetProperty(ITEM::PROPERTY::ARTIST_MUSICID).asInteger32();
    type = MEDIA::TYPE::ARTIST;
  }
  else if (pItem->HasProperty(ITEM::PROPERTY::ALBUM_MUSICID))
  {
    id = pItem->GetProperty(ITEM::PROPERTY::ALBUM_MUSICID).asInteger32();
    type = MEDIA::TYPE::ALBUM;
  }
  else
    return; // nothing to do

  CFileItem musicitem(libraryItem ? *pItem
                                  : CFileItem(StringUtils::Format("{}{}",
                                                                  type == MEDIA::TYPE::ARTIST
                                                                      ? MUSIC::DB_PATH::ARTISTS
                                                                      : MUSIC::DB_PATH::ALBUMS,
                                                                  id),
                                              true));
  if (MUSIC::IsMusicDb(*pItem))
    musicitem.SetFromMusicInfoTag(*pItem->GetMusicInfoTag());
  else if (!libraryItem)
    musicitem.GetMusicInfoTag()->SetDatabaseId(id, type);
  // Found in the music database by its id, it is that library item
  if (!libraryItem)
    LIBRARIES::CDatabaseBackend::NameItem(musicitem);

  CGUIDialogMusicInfo *pDlgMusicInfo = CServiceBroker::GetGUI()->GetWindowManager().
	  GetWindow<CGUIDialogMusicInfo>(WINDOW_DIALOG_MUSIC_INFO);
    if (pDlgMusicInfo)
    {
      if (pDlgMusicInfo->SetItem(&musicitem))
      {
        pDlgMusicInfo->Open();
      }
    }
}

void CGUIDialogMusicInfo::OnPlayItem(const std::shared_ptr<CFileItem>& item)
{
  Close(true);
  MUSIC_UTILS::PlayItem(item, "");
}

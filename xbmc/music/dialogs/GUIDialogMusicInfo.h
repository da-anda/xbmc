/*
 *  Copyright (C) 2005-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "MediaSource.h"
#include "guilib/GUIDialog.h"
#include "media/ItemCapabilities.h"
#include "music/Album.h"
#include "music/Artist.h"
#include "threads/Event.h"

#include <memory>
#include <set>
#include <vector>

class CFileItem;
class CFileItemList;

class CGUIDialogMusicInfo :
      public CGUIDialog
{
public:
  CGUIDialogMusicInfo(void);
  ~CGUIDialogMusicInfo(void) override;
  bool OnMessage(CGUIMessage& message) override;
  bool OnAction(const CAction &action) override;
  bool SetItem(CFileItem* item);
  //! \brief What refreshing and choosing art read of a local album, and its folder.
  void SetAlbum(const CAlbum& album, const std::string &path);
  //! \brief What refreshing and choosing art read of a local artist, and the folders of its art.
  void SetArtist(const CArtist& artist);
  /*!
   * \brief Shows the dialog's item as its library has it, with what it lists (an artist's
   * discography, an album's songs), and of an album its album artist; null if it has none.
   */
  void SetLibraryItem(const CFileItemList& children,
                      const std::shared_ptr<CFileItem>& albumArtist = nullptr);
  //! \brief What the dialog lists: an artist's discography, an album's songs.
  void SetChildren(const CFileItemList& children) const;
  bool HasRefreshed() const { return m_hasRefreshed; }

  bool HasListItems() const override { return true; }
  CFileItemPtr GetCurrentListItem(int offset = 0) override;
  std::string GetContent();
  void SetArtTypeList(CFileItemList& artlist);
  void SetScrapedInfo(bool bScraped) { m_scraperAddInfo = bScraped;  }
  CArtist& GetArtist() { return m_artist; }
  CAlbum& GetAlbum() { return m_album; }
  bool IsArtistInfo() const { return m_bArtistInfo; }
  const std::string& GetItemArtPath() const { return m_itemArtPath; }
  bool IsCancelled() const { return m_cancelled; }
  bool HasScrapedInfo() const { return m_scraperAddInfo; }
  void FetchComplete();
  void RefreshInfo();

  static void ShowForAlbum(int idAlbum);
  static void ShowForArtist(int idArtist);
  static void ShowFor(CFileItem* pItem);
protected:
  void OnInitWindow() override;
  void Update();
  void SetLabel(int iControl, const std::string& strLabel);
  void OnGetArt();
  //! The selected entry of the list if it is a library item, such as an album of the discography
  std::shared_ptr<CFileItem> SelectedLibraryItem();
  void OnSetUserrating() const;
  //! Stores the album's user rating if the user changed it
  void SaveUserrating();
  //! Shows what a report of its library changed of the item shown, or the item that replaces it
  void OnLibraryChange(const CFileItem& item, const std::set<KODI::MEDIA::Capability>& changed);
  void SetUserrating(int userrating) const;
  void OnPlayItem(const std::shared_ptr<CFileItem>& item);

  CAlbum m_album;
  CArtist m_artist;
  int m_startUserrating = -1;
  bool m_hasRefreshed = false;
  bool m_bArtistInfo = false;
  bool m_cancelled = false;
  bool m_scraperAddInfo = false;
  std::unique_ptr<CFileItemList> m_albumSongs;
  std::shared_ptr<CFileItem> m_item;
  std::shared_ptr<CFileItem> m_albumArtist;
  std::unique_ptr<CFileItemList> m_artTypeList;
  CEvent m_event;
  std::string m_itemArtPath;
};

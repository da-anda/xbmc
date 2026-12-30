/*
 *  Copyright (C) 2005-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "FileItem.h"
#include "FileItemList.h"
#include "guilib/GUIDialog.h"
#include "media/ItemCapabilities.h"
#include "threads/Event.h"

#include <memory>
#include <set>

class CGUIDialogSongInfo :
      public CGUIDialog
{
public:
  CGUIDialogSongInfo(void);
  ~CGUIDialogSongInfo(void) override;
  bool OnMessage(CGUIMessage& message) override;
  bool SetSong(CFileItem* item);
  void SetArtTypeList(CFileItemList& artlist);
  bool OnAction(const CAction& action) override;
  bool OnBack(int actionID) override;

  bool HasListItems() const override { return true; }
  CFileItemPtr GetCurrentListItem(int offset = 0) override;
  std::string GetContent();
  //const CFileItemList& CurrentDirectory() const { return m_artTypeList; }
  bool IsCancelled() const { return m_cancelled; }
  void FetchComplete();
  //! \brief The song's album as its library has it; null if it has none.
  void SetAlbum(const std::shared_ptr<CFileItem>& album);
  void SetPeople(const CFileItemList& people);

  static void ShowFor(CFileItem* pItem);
protected:
  void OnInitWindow() override;
  void Update();
  void OnGetArt();
  void OnSetUserrating();
  //! Shows what a report of its library changed of the song shown
  void OnLibraryChange(const CFileItem& item, const std::set<KODI::MEDIA::Capability>& changed);
  void OnPlaySong(const std::shared_ptr<CFileItem>& item);

  CFileItemPtr m_song;
  CFileItemList m_artTypeList;
  //! The people credited on the song besides its artists, each with its credit
  CFileItemList m_people;
  CEvent m_event;
  bool m_cancelled;
  std::shared_ptr<CFileItem> m_album;
};

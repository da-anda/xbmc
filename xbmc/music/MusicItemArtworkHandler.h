/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <memory>
#include <string>
#include <vector>

class CFileItem;
class CFileItemList;
class CMediaSource;

namespace MUSIC_INFO
{
class CMusicInfoTag;
}

namespace KODI::MUSIC
{
/*!
 * \brief Choosing art for artists, albums and songs of the music database: their art types, the
 * images to offer, the folders to browse, and storing the chosen image.
 */
class CMusicItemArtworkHandler
{
public:
  //! \param item an artist, album or song of the music database, with its art loaded
  CMusicItemArtworkHandler(const CFileItem& item, const std::string& artType);

  //! \brief The art types an item of the music database can have.
  static std::vector<std::string> GetArtTypes(const MUSIC_INFO::CMusicInfoTag& tag);

  /*!
   * \brief Lists the scraped and local images to choose from, each with the image as its path.
   * Local images are read again, rather than shown from the texture cache.
   */
  void GetChoices(CFileItemList& choices) const;

  //! \brief Adds the folders of the item to browse for images.
  void AddItemFoldersToFileBrowserSources(std::vector<CMediaSource>& sources) const;

  /*!
   * \brief Stores a chosen image; empty removes the art.
   * \return false if storing failed
   */
  bool PersistArt(const std::string& art) const;

private:
  struct ArtistPaths
  {
    //! The artist's folder in the artist information folder
    std::string path;
    //! The folder with only this artist's music, if there is one
    std::string oldPath;
  };
  ArtistPaths GetArtistPaths() const;
  //! The folder of an album, when it has one of its own
  static std::string GetAlbumPath(int idAlbum);

  void AddArtistOrAlbumChoices(CFileItemList& choices) const;
  void AddSongChoices(CFileItemList& choices) const;

  const std::shared_ptr<CFileItem> m_item;
  const std::string m_artType;
};
} // namespace KODI::MUSIC

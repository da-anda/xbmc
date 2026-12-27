/*
 *  Copyright (C) 2005-2023 Team Kodi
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

namespace KODI::VIDEO
{
class IVideoItemArtworkHandler
{
public:
  virtual ~IVideoItemArtworkHandler() = default;

  //! \brief A scraped image and, if there is one, a smaller preview of it.
  struct RemoteArt
  {
    std::string image;
    std::string preview;
  };

  virtual std::string GetCurrentArt() const = 0;

  virtual std::string GetEmbeddedArt() const { return {}; }
  virtual std::vector<RemoteArt> GetRemoteArt() const { return {}; }
  virtual std::string GetLocalArt() const { return {}; }

  /*!
   * \brief Lists the embedded, scraped and local images to choose from, each with the image as
   * its path.
   */
  void GetChoices(CFileItemList& choices) const;

  virtual std::string GetDefaultIcon() const = 0;
  virtual bool SupportsFlippedArt() const { return false; }

  virtual void AddItemPathToFileBrowserSources(std::vector<CMediaSource>& sources) {}

  //! \brief Stores a chosen image; empty removes the art.
  virtual void PersistArt(const std::string& art) = 0;
};

class IVideoItemArtworkHandlerFactory
{
public:
  static std::unique_ptr<IVideoItemArtworkHandler> Create(const std::shared_ptr<CFileItem>& item,
                                                          const std::string& mediaType,
                                                          const std::string& artType);
};

} // namespace KODI::VIDEO

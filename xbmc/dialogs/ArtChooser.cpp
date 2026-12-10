/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "ArtChooser.h"

#include "FileItem.h"
#include "FileItemList.h"
#include "ServiceBroker.h"
#include "dialogs/GUIDialogFileBrowser.h"
#include "dialogs/ImageChoices.h"
#include "imagefiles/ImageFileURL.h"
#include "library/ILibraryBackend.h"
#include "library/LibraryManager.h"
#include "library/MediaPath.h"
#include "media/LibraryItemReference.h"
#include "media/MediaSection.h"
#include "resources/LocalizeStrings.h"
#include "resources/ResourcesComponent.h"
#include "settings/MediaSourceSettings.h"
#include "storage/MediaManager.h"
#include "utils/ArtTypes.h"
#include "utils/ArtUtils.h"
#include "utils/DefaultArt.h"
#include "utils/LibraryItemUpdateJob.h"

#include <memory>
#include <vector>

namespace KODI::ART
{
std::optional<std::string> ChooseArt(const CFileItem& item, const std::string& artType)
{
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  if (!reference)
    return std::nullopt;
  const LIBRARIES::ArtOptions options{
      CServiceBroker::GetLibraryManager().GetArtOptions(item, artType)};
  const auto& strings{CServiceBroker::GetResourcesComponent().GetLocalizeStrings()};

  CFileItemList items;
  if (item.HasArt(artType))
  {
    const auto current{std::make_shared<CFileItem>(CHOICE::CURRENT, false)};
    current->SetArt(TYPE::THUMB, item.GetArt(artType));
    LabelArtChoice(*current, strings.Get(13512), item, artType);
    items.Add(current);
  }
  // Only offer "None" for the item's own art; inherited art can't be removed from it
  if (item.HasArt(artType) && GetInheritedArt(item, artType).empty())
  {
    const auto none{std::make_shared<CFileItem>(CHOICE::NONE, false)};
    std::string icon{item.GetArt(TYPE::ICON)};
    if (icon.empty())
      icon = item.IsFolder() ? DEFAULT::FOLDER : DEFAULT::PICTURE;
    none->SetArt(TYPE::ICON, icon);
    none->SetLabel(strings.Get(13515));
    items.Add(none);
  }

  std::vector<CMediaSource> sources;
  if (options.upload)
  {
    sources = CMediaSourceSettings::GetInstance().GetSources(
        item.HasMusicInfoTag() ? MEDIA::MediaSection::MUSIC : MEDIA::MediaSection::VIDEO);
    CServiceBroker::GetMediaManager().GetLocalDrives(sources);
  }

  std::string result;
  bool browsed{false};
  bool flip{false};
  if (!CGUIDialogFileBrowser::ShowAndGetImage(
          LIBRARIES::CMediaPath::ArtChoicesPath(*reference, artType), items, sources,
          strings.Get(13511), result, browsed, options.mirror ? &flip : nullptr) ||
      result == CHOICE::CURRENT)
    return std::nullopt;

  LIBRARIES::ItemChanges::Art art;
  if (result != CHOICE::NONE)
  {
    art = {result, browsed};
    if (flip)
    {
      auto image{IMAGE_FILES::CImageFileURL::FromFile(result)};
      image.flipped = true;
      art.image = image.ToString();
    }
  }
  LIBRARIES::ItemChanges changes;
  changes.art.emplace(artType, art);
  if (!LIBRARIES::UpdateItemWaiting(item, changes))
    return std::nullopt;
  return art.image;
}
} // namespace KODI::ART

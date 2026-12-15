/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "LibraryPresentation.h"

#include "FileItem.h"
#include "library/LibraryNode.h"
#include "library/LibraryTotals.h"
#include "library/LibraryVariants.h"
#include "library/MediaPath.h"
#include "media/LibraryItemReference.h"
#include "media/MediaType.h"
#include "music/tags/MusicInfoTag.h"
#include "utils/ArtTypes.h"
#include "utils/DefaultArt.h"
#include "utils/ItemProperties.h"
#include "utils/Variant.h"
#include "video/VideoInfoTag.h"

namespace KODI::LIBRARIES
{

void ShowAsLocalLibrary(CFileItem& item, const ListRequest& request)
{
  ShowVariantData(item);
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  if (!reference)
    return;
  const std::optional<MediaGroup> group{CMediaPath::GroupOf(CMediaPath::SectionOf(request.of))};
  if (reference->type == MEDIA::TYPE::PERSON)
  {
    if (group == MediaGroup::AUDIO)
      ShowAsArtist(item);
    else if (group == MediaGroup::VIDEO && request.kind.facet == Facet::PERSON)
      ShowAsVideoPerson(item, request.kind.subtype);
  }
  else if (reference->type == MEDIA::TYPE::ALBUM && !item.HasArt(ART::TYPE::ICON))
  {
    item.SetProperty(ITEM::PROPERTY::ICON_NEVER_OVERLAY, true);
    item.SetArt(ART::TYPE::ICON, ART::DEFAULT::ALBUM_COVER);
  }
}

void ShowAsArtist(CFileItem& person)
{
  CFileItem artist{person.GetPath(), person.IsFolder()};
  artist.SetLabel(person.GetLabel());
  artist.SetArt(person.GetArt());
  artist.AppendProperties(person);
  if (!artist.HasArt(ART::TYPE::ICON))
  {
    artist.SetProperty(ITEM::PROPERTY::ICON_NEVER_OVERLAY, true);
    artist.SetArt(ART::TYPE::ICON, ART::DEFAULT::ARTIST);
  }
  MUSIC_INFO::CMusicInfoTag& tag{*artist.GetMusicInfoTag()};
  tag.SetType(MEDIA::TYPE::ARTIST);
  tag.SetArtist(person.GetLabel());
  tag.SetTitle(person.GetLabel());
  tag.SetLoaded(true);
  person = artist;
}

void ShowAsVideoPerson(CFileItem& person, std::string_view role)
{
  using enum MEDIA::TYPE;
  const MEDIA::TYPE type{role == ROLE::DIRECTOR ? DIRECTOR : role == ROLE::WRITER ? WRITER : ACTOR};
  CVideoInfoTag& tag{*person.GetVideoInfoTag()};
  tag.SetMediaType(type);
  // The video library lists the artists of music videos as their actors, shown as artists
  const bool artist{role == ROLE::ARTIST};
  if (artist)
  {
    tag.m_artist = {person.GetLabel()};
    person.SetProperty(ITEM::PROPERTY::MUSICVIDEO_MEDIA_TYPE, MEDIA::NameOf(ARTIST));
  }
  // The video library's actors, artists and directors have an icon of their own, its writers none
  if (type != WRITER && !person.HasArt(ART::TYPE::ICON) && !person.HasArt(ART::TYPE::THUMB))
    person.SetArt(ART::TYPE::ICON, artist             ? ART::DEFAULT::ARTIST
                                   : type == DIRECTOR ? ART::DEFAULT::DIRECTOR
                                                      : ART::DEFAULT::ACTOR);
  if (const std::optional<int> total{TotalOf(person)})
    tag.m_relevance = *total;
}

bool ShowsTotals(const ListRequest& request)
{
  // The people credited on an item lead to no listing
  const bool ofItem{request.parent && request.parent->kind.facet == Facet::NONE};
  return request.kind.facet == Facet::PERSON && !ofItem &&
         CMediaPath::GroupOf(CMediaPath::SectionOf(request.of)) == MediaGroup::VIDEO;
}

bool IsShownAsArtist(const CFileItem& item)
{
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  return reference && reference->type == MEDIA::TYPE::PERSON && item.HasMusicInfoTag() &&
         item.GetMusicInfoTag()->GetMediaType() == MEDIA::TYPE::ARTIST;
}

} // namespace KODI::LIBRARIES

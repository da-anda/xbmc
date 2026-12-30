/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

%module(directors="1") kodilibrary

%{
#if defined(TARGET_WINDOWS)
#  include <windows.h>
#endif

#include "interfaces/legacy/LibraryBackend.h"
#include "interfaces/legacy/ModuleKodilibrary.h"
#include "utils/log.h"

using namespace XBMCAddon;
using namespace kodilibrary;

#if defined(__GNUG__)
#pragma GCC diagnostic ignored "-Wstrict-aliasing"
#endif

%}

%include "kodi_common.i"

// construction in tp_new; see kodi_construct.i
KODI_CONSTRUCT(XBMCAddon::kodilibrary, Backend)
KODI_CONSTRUCT(XBMCAddon::kodilibrary, Category)
KODI_CONSTRUCT(XBMCAddon::kodilibrary, Item)
KODI_CONSTRUCT(XBMCAddon::kodilibrary, PersonLink)
KODI_CONSTRUCT(XBMCAddon::kodilibrary, PlaybackOption)
KODI_CONSTRUCT(XBMCAddon::kodilibrary, Reference)
KODI_CONSTRUCT(XBMCAddon::kodilibrary, Sort)
KODI_CONSTRUCT(XBMCAddon::kodilibrary, Source)

// The stream details are the xbmc module's; see AddonModuleXbmcgui.i for why these are spelled out
namespace XBMCAddon { namespace xbmc {
  class VideoStreamDetail; class AudioStreamDetail; class SubtitleStreamDetail;
} }

/* callee allocates: caller owns */
%newobject XBMCAddon::kodilibrary::Item::getMovie;
%newobject XBMCAddon::kodilibrary::Item::getTvShow;
%newobject XBMCAddon::kodilibrary::Item::getEpisode;
%newobject XBMCAddon::kodilibrary::Item::getMusicVideo;
%newobject XBMCAddon::kodilibrary::Item::getAlbum;
%newobject XBMCAddon::kodilibrary::Item::getSong;
%newobject XBMCAddon::kodilibrary::Item::getPerson;
%newobject XBMCAddon::kodilibrary::ListRequest::getParent;
%newobject XBMCAddon::kodilibrary::ListRequest::getSort;
%newobject XBMCAddon::kodilibrary::ItemRequest::getReference;
%newobject XBMCAddon::kodilibrary::SourceRequest::getReference;

%newobject XBMCAddon::kodilibrary::ArtTypesRequest::getReference;
%newobject XBMCAddon::kodilibrary::ArtRequest::getReference;

/* one line per shape crossing the boundary in this module */
%template() std::vector<std::string>;
%template() std::vector<XBMCAddon::kodilibrary::Reference*>;
%template() XBMCAddon::Tuple<XBMCAddon::kodilibrary::Reference*, XBMCAddon::kodilibrary::Reference*>;
%template() std::vector<XBMCAddon::Tuple<XBMCAddon::kodilibrary::Reference*, XBMCAddon::kodilibrary::Reference*> >;
%template() XBMCAddon::Dictionary<std::string>;

%include "interfaces/legacy/swighelper.h"
%include "interfaces/legacy/AddonString.h"
%include "interfaces/legacy/Dictionary.h"

%feature("director") Backend;
// Kodi creates requests; python only gets them
%nodefaultctor XBMCAddon::kodilibrary::ListRequest;
%nodefaultctor XBMCAddon::kodilibrary::ItemRequest;
%nodefaultctor XBMCAddon::kodilibrary::SourceRequest;
%nodefaultctor XBMCAddon::kodilibrary::AccessRequest;

%nodefaultctor XBMCAddon::kodilibrary::ItemChanges;
%nodefaultctor XBMCAddon::kodilibrary::ArtTypesRequest;
%nodefaultctor XBMCAddon::kodilibrary::ArtRequest;
// the type metadata of an item; Item.getMovie(), ...
%nodefaultctor XBMCAddon::kodilibrary::Movie;
%nodefaultctor XBMCAddon::kodilibrary::TvShow;
%nodefaultctor XBMCAddon::kodilibrary::Episode;
%nodefaultctor XBMCAddon::kodilibrary::MusicVideo;
%nodefaultctor XBMCAddon::kodilibrary::Album;
%nodefaultctor XBMCAddon::kodilibrary::Song;
%nodefaultctor XBMCAddon::kodilibrary::Person;

%include "interfaces/legacy/LibraryBackend.h"

%rename ("register") XBMCAddon::kodilibrary::register_;
%include "interfaces/legacy/ModuleKodilibrary.h"

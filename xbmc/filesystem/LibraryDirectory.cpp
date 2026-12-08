/*
 *  Copyright (C) 2011-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "LibraryDirectory.h"

#include "Directory.h"
#include "FileItem.h"
#include "FileItemList.h"
#include "GUIInfoManager.h"
#include "MediaDirectory.h"
#include "ServiceBroker.h"
#include "SmartPlaylistDirectory.h"
#include "URL.h"
#include "guilib/GUIControlFactory.h" // for label parsing
#include "guilib/TextureManager.h"
#include "interfaces/info/CoreConditions.h"
#include "library/ILibraryBackend.h"
#include "library/LibraryManager.h"
#include "library/MediaPath.h"
#include "media/LibraryItemReference.h"
#include "media/LibraryQuery.h"
#include "media/LibraryQueryType.h"
#include "profiles/ProfileManager.h"
#include "utils/ArtTypes.h"
#include "utils/FileUtils.h"
#include "utils/ItemProperties.h"
#include "utils/StringUtils.h"
#include "utils/URIUtils.h"
#include "utils/XMLUtils.h"
#include "utils/log.h"

#include <algorithm>
#include <cstring>
#include <optional>
#include <string_view>
#include <vector>

using namespace KODI;
using namespace XFILE;

namespace
{
//! Whether a rule's condition holds; one the core conditions don't answer doesn't
bool Holds(const std::string& condition)
{
  const std::optional<bool> holds{INFO::CORE_CONDITIONS::Holds(condition)};
  if (!holds)
    CLog::Log(LOGERROR, "Library node rule condition \"{}\" can't be evaluated", condition);
  return holds.value_or(false);
}

//! The media group a "backends" node's group attribute names: "video" or "audio"
std::optional<LIBRARIES::MediaGroup> GroupOf(std::string_view name)
{
  if (name == "video")
    return LIBRARIES::MediaGroup::VIDEO;
  if (name == "audio")
    return LIBRARIES::MediaGroup::AUDIO;
  return std::nullopt;
}

//! The content types of a backend in a media group, without the ones it has nothing of
std::vector<std::string> ContentTypesOf(LIBRARIES::ILibraryBackend& backend,
                                        LIBRARIES::MediaGroup group)
{
  std::vector<std::string> types{backend.GetContentTypes()};
  std::erase_if(types, [&backend, group](const std::string& type)
                { return LIBRARIES::CMediaPath::GroupOf(type) != group || !backend.Offers(type); });
  return types;
}

void AddFolder(CFileItemList& items, const std::string& path, const std::string& label)
{
  auto item{std::make_shared<CFileItem>(path, true)};
  item->SetLabel(label);
  items.Add(item);
}
} // namespace

CLibraryDirectory::CLibraryDirectory(void) = default;

CLibraryDirectory::~CLibraryDirectory(void) = default;

bool CLibraryDirectory::GetDirectory(const CURL& url, CFileItemList &items)
{
  std::string generated;
  std::string libNode = GetNode(url, &generated);
  if (libNode.empty())
    return false;

  if (URIUtils::HasExtension(libNode, ".xml"))
  { // a filter or folder node
    tinyxml2::XMLElement* node = LoadXML(libNode);
    if (node)
    {
      std::string type = XMLUtils::GetAttribute(node, "type");
      if (type == "backends")
      {
        std::string label;
        if (XMLUtils::GetString(node, "label", label))
          items.SetLabel(CGUIControlFactory::FilterLabel(label));
        std::string nodePath{url.Get()};
        URIUtils::RemoveSlashAtEnd(nodePath);
        nodePath.resize(nodePath.size() - generated.size());
        URIUtils::AddSlashAtEnd(nodePath);
        return ListBackends(*node, nodePath, generated, items);
      }
      if (!generated.empty())
        return false;
      if (type == "filter")
      {
        MEDIA::CLibraryQuery playlist;
        std::string type, label;
        XMLUtils::GetString(node, "content", type);
        if (type.empty())
        {
          CLog::Log(LOGERROR, "<content> tag must not be empty for type=\"filter\" node '{}'",
                    libNode);
          return false;
        }
        if (XMLUtils::GetString(node, "label", label))
          label = CGUIControlFactory::FilterLabel(label);
        const std::optional<MEDIA::LIBRARY_QUERY::TYPE> content{
            MEDIA::LIBRARY_QUERY::TypeFromName(type)};
        if (!content)
        {
          CLog::Log(LOGERROR,
                    "<content> \"{}\" of the type=\"filter\" node '{}' is not a library type", type,
                    libNode);
          return false;
        }
        playlist.SetType(*content);
        playlist.SetName(label);
        DropRulesNotApplying(*node, &Holds);
        if (playlist.LoadFromXML(node) &&
            CSmartPlaylistDirectory::GetDirectory(playlist, items))
        {
          items.SetProperty(ITEM::PROPERTY::LIBRARY_FILTER, "true");
          // Until another backend serves its media, the node is the local library's listing.
          // Then it keeps its own path, which lists from every backend again.
          const auto sources{MEDIA::LIBRARY_QUERY::SourcesOf(*content)};
          if (std::ranges::all_of(sources,
                                  [](const MEDIA::LIBRARY_QUERY::Source& source)
                                  {
                                    return CServiceBroker::GetLibraryManager().IsLocalOnly(
                                        LIBRARIES::CMediaPath::SectionOf(source.itemType));
                                  }))
            items.SetPath(items.GetProperty(ITEM::PROPERTY::PATH_DB).asString());
          return true;
        }
      }
      else if (type == "folder")
      {
        std::string label;
        if (XMLUtils::GetString(node, "label", label))
          label = CGUIControlFactory::FilterLabel(label);
        items.SetLabel(label);
        std::string path;
        XMLUtils::GetPath(node, "path", path);
        if (!path.empty())
        {
          URIUtils::AddSlashAtEnd(path);
          return CDirectory::GetDirectory(path, items, m_strFileMask, m_flags);
        }
      }
    }
    return false;
  }

  // just a plain node - read the folder for XML nodes and other folders
  CFileItemList nodes;
  if (!CDirectory::GetDirectory(libNode, nodes, ".xml", DIR_FLAG_NO_FILE_DIRS))
    return false;

  // iterate over our nodes
  std::string basePath = url.Get();
  for (int i = 0; i < nodes.Size(); i++)
  {
    const tinyxml2::XMLElement* node = NULL;
    std::string xml = nodes[i]->GetPath();
    if (nodes[i]->IsFolder())
      node = LoadXML(URIUtils::AddFileToFolder(xml, "index.xml"));
    else
    {
      node = LoadXML(xml);
      if (node && URIUtils::GetFileName(xml) == "index.xml")
      { // set the label on our items
        std::string label;
        if (XMLUtils::GetString(node, "label", label))
          label = CGUIControlFactory::FilterLabel(label);
        items.SetLabel(label);
        continue;
      }
    }
    if (node)
    {
      std::string label, icon;
      if (XMLUtils::GetString(node, "label", label))
        label = CGUIControlFactory::FilterLabel(label);
      XMLUtils::GetString(node, "icon", icon);
      int order = 0;
      node->QueryIntAttribute("order", &order);

      // create item
      URIUtils::RemoveSlashAtEnd(xml);
      std::string folder = URIUtils::GetFileName(xml);
      const std::string path{URIUtils::AddFileToFolder(basePath, folder)};

      CFileItemList backends;
      const bool listsBackends{XMLUtils::GetAttribute(node, "type") == "backends"};
      // Without a backend to list, the node is left out
      if (listsBackends && !ListBackends(*node, path + "/", "", backends))
        continue;

      // A node folder or a backends node can show its nodes in its place instead of itself
      if (listsBackends && node->BoolAttribute("inline"))
      {
        for (const auto& child : backends)
        {
          child->SetProgramCount(order);
          items.Add(child);
        }
        continue;
      }
      if (nodes[i]->IsFolder() && node->BoolAttribute("inline"))
      {
        CFileItemList children;
        if (CDirectory::GetDirectory(path + "/", children, "", DIR_FLAG_DEFAULTS))
        {
          for (const auto& child : children)
          {
            child->SetProgramCount(order);
            items.Add(child);
          }
        }
        continue;
      }

      CFileItemPtr item(new CFileItem(path, true));

      item->SetLabel(label);
      if (!icon.empty() && CServiceBroker::GetGUI()->GetTextureManager().HasTexture(icon))
        item->SetArt(ART::TYPE::ICON, icon);
      item->SetProgramCount(order);
      items.Add(item);
    }
  }
  items.Sort(SortBy::PLAYLIST_ORDER, SortOrder::ASCENDING);
  return true;
}

bool CLibraryDirectory::ListBackends(const tinyxml2::XMLElement& node,
                                     const std::string& nodePath,
                                     const std::string& backendId,
                                     CFileItemList& items)
{
  const std::string groupName{XMLUtils::GetAttribute(&node, "group")};
  const std::optional<LIBRARIES::MediaGroup> group{GroupOf(groupName)};
  if (!group)
  {
    CLog::Log(LOGERROR, "type=\"backends\" node {} has no group \"video\" or \"audio\"", nodePath);
    return false;
  }
  const std::string pinned{XMLUtils::GetAttribute(&node, "backend")};
  const auto& manager{CServiceBroker::GetLibraryManager()};

  // One backend: its content types of the group
  if (!pinned.empty() || !backendId.empty())
  {
    if (!pinned.empty() && !backendId.empty())
      return false;
    const auto backend{manager.GetBackend(pinned.empty() ? backendId : pinned)};
    if (!backend || MEDIA::IsLocalLibrary(backend->GetId()))
      return false;
    for (const std::string& type : ContentTypesOf(*backend, *group))
      AddFolder(items, LIBRARIES::CMediaPath::OfBackend(backend->GetId(), type).ToString(),
                CMediaDirectory::LabelOf(type));
    return !items.IsEmpty();
  }

  // Every backend with content types of the group; one with a single one opens it directly
  for (const auto& backend : manager.GetBackends())
  {
    if (MEDIA::IsLocalLibrary(backend->GetId()))
      continue;
    const std::vector<std::string> types{ContentTypesOf(*backend, *group)};
    if (types.empty())
      continue;
    AddFolder(items,
              types.size() == 1
                  ? LIBRARIES::CMediaPath::OfBackend(backend->GetId(), types.front()).ToString()
                  : URIUtils::AddFileToFolder(nodePath, backend->GetId() + "/"),
              backend->GetName());
    if (const std::string icon{backend->GetIcon()}; !icon.empty())
      items[items.Size() - 1]->SetArt(ART::TYPE::ICON, icon);
    CMediaDirectory::SetBackend(*items[items.Size() - 1], *backend);
  }
  return !items.IsEmpty();
}

tinyxml2::XMLElement* CLibraryDirectory::LoadXML(const std::string& xmlFile)
{
  if (!CFileUtils::Exists(xmlFile))
    return nullptr;

  if (!m_doc.LoadFile(xmlFile))
    return nullptr;

  tinyxml2::XMLElement* xml = m_doc.RootElement();
  if (!xml || strcmp(xml->Value(), "node") != 0)
    return nullptr;

  // check the condition
  std::string condition = XMLUtils::GetAttribute(xml, "visible");
  CGUIComponent* gui = CServiceBroker::GetGUI();
  if (condition.empty() ||
      (gui && gui->GetInfoManager().EvaluateBool(condition, INFO::DEFAULT_CONTEXT)))
    return xml;

  return nullptr;
}

void CLibraryDirectory::DropRulesNotApplying(tinyxml2::XMLElement& node,
                                             const std::function<bool(const std::string&)>& holds)
{
  tinyxml2::XMLElement* rule{node.FirstChildElement("rule")};
  while (rule)
  {
    tinyxml2::XMLElement* const next{rule->NextSiblingElement("rule")};
    const std::string condition{XMLUtils::GetAttribute(rule, "condition")};
    if (!condition.empty() && !holds(condition))
      node.DeleteChild(rule);
    rule = next;
  }
}

bool CLibraryDirectory::Exists(const CURL& url)
{
  std::string generated;
  return !GetNode(url, &generated).empty();
}

std::string CLibraryDirectory::GetNode(const CURL& url, std::string* generated)
{
  std::string root =
      URIUtils::AddFileToFolder(m_profileManager->GetLibraryFolder(), url.GetHostName() + "/");
  if (!CDirectory::Exists(root))
    root = URIUtils::AddFileToFolder("special://xbmc/system/library/", url.GetHostName() + "/");

  std::string libDir = URIUtils::AddFileToFolder(root, url.GetFileName());

  // is this a virtual node (aka actual folder on disk?)
  if (CDirectory::Exists(libDir))
    return libDir;

  // maybe it's an XML node?
  std::string xmlNode = libDir;
  URIUtils::RemoveSlashAtEnd(xmlNode);

  if (CFileUtils::Exists(xmlNode))
    return xmlNode;

  // or a path below a node that generates its listing, such as a backends node?
  if (generated)
  {
    std::vector<std::string> segments{StringUtils::Split(url.GetFileName(), '/')};
    std::erase(segments, std::string{});
    std::string node{root};
    for (size_t i = 0; i + 1 < segments.size(); ++i)
    {
      node = URIUtils::AddFileToFolder(node, segments[i]);
      if (URIUtils::HasExtension(node, ".xml") && CFileUtils::Exists(node))
      {
        *generated = StringUtils::Join(
            std::vector<std::string>(segments.begin() + i + 1, segments.end()), "/");
        return node;
      }
    }
  }
  return "";
}

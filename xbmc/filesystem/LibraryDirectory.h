/*
 *  Copyright (C) 2011-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "IDirectory.h"
#include "utils/XBMCTinyXML2.h"

#include <functional>
#include <string>

namespace XFILE
{
  class CLibraryDirectory : public IDirectory
  {
  public:
    CLibraryDirectory();
    ~CLibraryDirectory() override;
    bool GetDirectory(const CURL& url, CFileItemList &items) override;
    bool Exists(const CURL& url) override;
    bool AllowAll() const override { return true; }
    CacheType GetCacheType(const CURL& url) const override { return CacheType::NEVER; }

    /*! \brief Drop the rules of a filter node whose condition doesn't hold, such as rules for one
     value of a setting.
     \param node the <node> element
     \param holds whether a condition holds, such as System.GetBool(...)
     */
    static void DropRulesNotApplying(tinyxml2::XMLElement& node,
                                     const std::function<bool(const std::string&)>& holds);

  private:
    /*! \brief parse the given path and return the node corresponding to this path
     \param path the library:// path to parse
     \param generated if set, also accepts a path below a node that generates its listing (a
     backends node), and receives the rest of the path
     \return path to the XML file or directory corresponding to this path
     */
    std::string GetNode(const CURL& path, std::string* generated = nullptr);

    /*! \brief Lists a type="backends" node: the library backends that serve a content type of
     the node's group ("video", "audio"), or one backend's content types of it (\p backendId, or
     the node's "backend" attribute).
     \param nodePath the node's library:// path
     \return false if there is nothing to list
     */
    static bool ListBackends(const tinyxml2::XMLElement& node,
                             const std::string& nodePath,
                             const std::string& backendId,
                             CFileItemList& items);

    /*! \brief load the XML file and return a pointer to the <node> root element.
     Checks visible attribute and only returns non-NULL for valid nodes that should be visible.
     \param xmlFile the XML file to load and parse
     \return the element pointer to the node, if it should be visible.
     */
    tinyxml2::XMLElement* LoadXML(const std::string& xmlFile);

    CXBMCTinyXML2 m_doc;
  };
}

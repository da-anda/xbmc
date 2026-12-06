/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "FileItem.h"
#include "FileItemList.h"
#include "library/ILibraryBackend.h"

#include <optional>
#include <string>
#include <vector>

namespace KODI::LIBRARIES::TEST
{

//! A backend that records what it is asked and answers with fixed values.
class CFakeLibraryBackend : public ILibraryBackend
{
public:
  explicit CFakeLibraryBackend(std::string id) : m_id(std::move(id)) {}

  const std::string& GetId() const override { return m_id; }
  std::string GetName() const override { return "Fake " + m_id; }
  bool List(const ListRequest& request, CFileItemList& items) override
  {
    requests.push_back(request);
    for (const auto& label : labels)
      items.Add(std::make_shared<CFileItem>(label));
    return !labels.empty();
  }
  std::optional<bool> HasContent(Content content) override { return hasContent; }
  std::optional<int> CountArtistsInRole(const std::string& role) override { return artists; }

  std::vector<std::string> labels;
  std::vector<ListRequest> requests;
  std::optional<bool> hasContent;
  std::optional<int> artists;

private:
  std::string m_id;
};

} // namespace KODI::LIBRARIES::TEST

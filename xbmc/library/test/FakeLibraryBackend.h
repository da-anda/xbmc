/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "library/ILibraryBackend.h"

#include <optional>
#include <string>

namespace KODI::LIBRARIES::TEST
{

//! A backend that answers with fixed values.
class CFakeLibraryBackend : public ILibraryBackend
{
public:
  explicit CFakeLibraryBackend(std::string id) : m_id(std::move(id)) {}

  const std::string& GetId() const override { return m_id; }
  std::string GetName() const override { return "Fake " + m_id; }
  std::optional<bool> HasContent(Content content) override { return hasContent; }
  std::optional<int> CountArtistsInRole(const std::string& role) override { return artists; }

  std::optional<bool> hasContent;
  std::optional<int> artists;

private:
  std::string m_id;
};

} // namespace KODI::LIBRARIES::TEST

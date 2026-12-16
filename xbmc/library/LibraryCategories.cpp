/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "LibraryCategories.h"

#include "FileItem.h"
#include "ServiceBroker.h"
#include "library/LibraryNode.h"
#include "library/MediaPath.h"
#include "music/tags/MusicInfoTag.h"
#include "settings/AdvancedSettings.h"
#include "settings/SettingsComponent.h"
#include "utils/StringUtils.h"
#include "utils/Variant.h"
#include "utils/log.h"
#include "video/VideoInfoTag.h"

#include <map>

namespace KODI::LIBRARIES
{
namespace
{
constexpr char PROPERTY_CATEGORIES[] = "library.categories";

CVariant ToVariant(const std::map<std::string, std::string, std::less<>>& values)
{
  CVariant object{CVariant::VariantTypeObject};
  for (const auto& [name, value] : values)
    object[name] = value;
  return object;
}

std::map<std::string, std::string, std::less<>> FromVariant(const CVariant& object)
{
  std::map<std::string, std::string, std::less<>> values;
  for (auto it = object.begin_map(); it != object.end_map(); ++it)
    values.emplace(it->first, it->second.asString());
  return values;
}

//! Joined as the music tags keep several values in one field
std::string JoinedForMusic(const std::vector<std::string>& values)
{
  return StringUtils::Join(
      values, CServiceBroker::GetSettingsComponent()->GetAdvancedSettings()->m_musicItemSeparator);
}

//! Fills the field of the item's tag that holds values of a category type, if it has one
void FillTagField(CFileItem& item, std::string_view type, const std::vector<std::string>& values)
{
  if (item.HasVideoInfoTag())
  {
    CVideoInfoTag& tag{*item.GetVideoInfoTag()};
    if (type == CATEGORY::GENRE)
      tag.SetGenre(values);
    else if (type == CATEGORY::STUDIO)
      tag.SetStudio(values);
    else if (type == CATEGORY::COUNTRY)
      tag.SetCountry(values);
  }
  else if (item.HasMusicInfoTag())
  {
    MUSIC_INFO::CMusicInfoTag& tag{*item.GetMusicInfoTag()};
    if (type == CATEGORY::GENRE)
      tag.SetGenre(values);
    else if (type == CATEGORY::RECORD_LABEL)
      tag.SetRecordLabel(JoinedForMusic(values));
    else if (type == CATEGORY::MOOD)
      tag.SetMood(JoinedForMusic(values));
  }
}
} // namespace

Categories CategoriesOf(const CFileItem& item)
{
  Categories categories;
  const CVariant& property{item.GetProperty(PROPERTY_CATEGORIES)};
  for (auto it = property.begin_array(); it != property.end_array(); ++it)
  {
    categories.push_back({(*it)["type"].asString(), (*it)["value"].asString(),
                          (*it)["id"].asString(), FromVariant((*it)["externalids"]),
                          FromVariant((*it)["art"])});
  }
  return categories;
}

void SetCategories(CFileItem& item, const Categories& categories)
{
  const std::optional<MEDIA::ItemReference> reference{MEDIA::ReferenceOf(item)};
  const std::string_view section{reference ? CMediaPath::SectionOf(reference->type) : ""};

  CVariant property{CVariant::VariantTypeArray};
  std::map<std::string, std::vector<std::string>, std::less<>> valuesOfType;
  for (const Category& category : categories)
  {
    if (category.type.empty() || category.value.empty())
      continue;
    if (!section.empty() && !CMediaPath::Carries(section, category.type))
    {
      CLog::LogF(LOGDEBUG, "{} don't carry the category type {}, left out", section, category.type);
      continue;
    }
    CVariant entry{CVariant::VariantTypeObject};
    entry["type"] = category.type;
    entry["value"] = category.value;
    if (!category.id.empty())
      entry["id"] = category.id;
    if (!category.externalIds.empty())
      entry["externalids"] = ToVariant(category.externalIds);
    if (!category.art.empty())
      entry["art"] = ToVariant(category.art);
    property.push_back(entry);
    valuesOfType[category.type].push_back(category.value);
  }

  if (property.empty())
    item.ClearProperty(PROPERTY_CATEGORIES);
  else
    item.SetProperty(PROPERTY_CATEGORIES, property);
  for (const auto& [type, values] : valuesOfType)
    FillTagField(item, type, values);
}

} // namespace KODI::LIBRARIES

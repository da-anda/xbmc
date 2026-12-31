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
#include "library/LibraryTotals.h"
#include "library/LibraryVariants.h"
#include "media/LibraryItemReference.h"
#include "media/LibraryQuery.h"

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace KODI::LIBRARIES::TEST
{

//! A backend that records what it is asked and answers with fixed values.
class CFakeLibraryBackend : public ILibraryBackend
{
public:
  explicit CFakeLibraryBackend(std::string id,
                               std::vector<std::string> contentTypes = {"movies", "tvshows",
                                                                        "musicvideos"})
    : m_id(std::move(id)),
      m_contentTypes(std::move(contentTypes))
  {
  }

  const std::string& GetId() const override { return m_id; }
  std::string GetName() const override { return "Fake " + m_id; }
  std::vector<std::string> GetContentTypes() const override { return m_contentTypes; }
  bool Can(const CFileItem& item, MEDIA::Capability capability) const override
  {
    return capabilities.contains(capability);
  }
  bool Stores(MEDIA::Capability capability) const override { return stored.contains(capability); }
  bool HandlesAsWhole(MEDIA::Capability capability, const MEDIA::MediaType& holder) const override
  {
    return capability == MEDIA::Capability::PROGRESS &&
           std::ranges::find(holders, holder.Get()) != holders.end();
  }
  bool UpdateItem(const MEDIA::ItemReference& reference, const ItemChanges& changes) override
  {
    updates.emplace_back(reference, changes);
    return storesChanges;
  }
  std::vector<std::string> GetArtTypes(const MEDIA::ItemReference& reference) override
  {
    return artTypes;
  }
  ArtOptions GetArtOptions(const MEDIA::ItemReference& reference,
                           const std::string& artType) const override
  {
    return artOptions;
  }
  bool GetArtChoices(const MEDIA::ItemReference& reference,
                     const std::string& artType,
                     const std::string& folder,
                     CFileItemList& choices) override
  {
    artChoicesAsked.emplace_back(artType, folder);
    for (const std::string& image : artChoices)
      choices.Add(std::make_shared<CFileItem>(image, false));
    for (const std::string& id : artFolders)
    {
      const auto choice{std::make_shared<CFileItem>(id, "")};
      choice->SetFolder(true);
      choices.Add(choice);
    }
    return true;
  }
  bool RefreshItem(const MEDIA::ItemReference& reference) override
  {
    refreshed.push_back(reference.id);
    return storesChanges;
  }
  bool RemoveItem(const MEDIA::ItemReference& reference) override
  {
    removed.push_back(reference.id);
    return storesChanges;
  }
  bool List(const ListRequest& request, CFileItemList& items) override
  {
    requests.push_back(request);
    queries.push_back(request.query ? std::optional{*request.query} : std::nullopt);
    // Asked by id, only items of the type with one of the ids
    if (request.ids.empty())
    {
      for (const auto& label : labels)
        items.Add(std::make_shared<CFileItem>(label));
    }
    for (const auto& item : listed)
    {
      const auto reference{MEDIA::ReferenceOf(*item)};
      // Variants of the items it gives, only where they are asked for, as a backend gives them
      const std::optional<std::string> variantOf{VariantOf(*item)};
      if (variantOf && !request.details.contains(Detail::VARIANTS))
        continue;
      const std::string& id{variantOf ? *variantOf : reference ? reference->id : ""};
      if (request.ids.empty() || (reference && reference->type == request.of &&
                                  std::ranges::find(request.ids, id) != request.ids.end()))
        items.Add(std::make_shared<CFileItem>(*item));
    }
    if (total)
      SetTotal(items, *total);
    return !labels.empty() || !listed.empty();
  }
  std::shared_ptr<CFileItem> GetItem(const MEDIA::ItemReference& reference,
                                     const std::set<Detail>& details) override
  {
    itemsAsked.emplace_back(reference, details);
    for (const auto& item : listed)
    {
      if (MEDIA::ReferenceOf(*item) == reference)
        return std::make_shared<CFileItem>(*item);
    }
    return nullptr;
  }
  std::vector<PlaybackOption> ResolveSource(const MEDIA::ItemReference& reference,
                                            const std::string& sourceId) override
  {
    sourcesResolved.emplace_back(reference, sourceId);
    return resolved;
  }
  std::optional<Access> GetAccess() override
  {
    ++accessAsked;
    return access;
  }
  void LearnContent() override { ++learned; }
  bool IsAvailable() const override { return available; }
  std::optional<bool> HasContent(Content content) override
  {
    const auto it{hasContentOf.find(content)};
    return it != hasContentOf.end() ? std::optional{it->second} : hasContent;
  }
  std::string GetIcon() const override { return icon; }

  //! Items List() lists by their label only
  std::vector<std::string> labels;
  //! Items List() lists as they are
  std::vector<std::shared_ptr<CFileItem>> listed;
  //! The total List() gives its listings
  std::optional<int> total;
  //! Requests and their queries, which the requests only point to
  std::vector<ListRequest> requests;
  //! The items GetItem() was asked for, and the details
  std::vector<std::pair<MEDIA::ItemReference, std::set<Detail>>> itemsAsked;
  std::vector<std::optional<MEDIA::CLibraryQuery>> queries;
  //! How often LearnContent() was called
  int learned{0};
  bool available{true};
  std::set<MEDIA::Capability> capabilities;
  std::set<MEDIA::Capability> stored;
  std::vector<std::string> artTypes;
  ArtOptions artOptions;
  std::vector<std::string> artChoices;
  //! The ids of the folders of more choices GetArtChoices() lists after the images
  std::vector<std::string> artFolders;
  //! The art type and folder GetArtChoices() was asked for
  std::vector<std::pair<std::string, std::string>> artChoicesAsked;
  //! The items RefreshItem() and RemoveItem() were asked for
  std::vector<std::string> refreshed;
  std::vector<std::string> removed;
  //! What ResolveSource() answers, and the items and sources it was asked for
  std::vector<PlaybackOption> resolved;
  std::vector<std::pair<MEDIA::ItemReference, std::string>> sourcesResolved;
  //! What GetAccess() answers, and how often it was asked
  std::optional<Access> access;
  int accessAsked{0};
  //! What HandlesAsWhole() answers for marking holders
  std::vector<MEDIA::TYPE> holders;
  //! What UpdateItem() answers, and what it was asked to store
  bool storesChanges{true};
  std::vector<std::pair<MEDIA::ItemReference, ItemChanges>> updates;
  std::optional<bool> hasContent;
  //! What HasContent() answers for a kind instead of hasContent
  std::map<Content, bool> hasContentOf;
  std::string icon;

private:
  std::string m_id;
  std::vector<std::string> m_contentTypes;
};

} // namespace KODI::LIBRARIES::TEST

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "library/ILibraryBackend.h"
#include "threads/CriticalSection.h"

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace KODI::LIBRARIES
{

/*!
 * \brief How Kodi reaches the add-on that serves a library backend, once it has registered.
 */
class IAddonBackendConnection
{
public:
  virtual ~IAddonBackendConnection() = default;

  /*!
   * \brief Kodi quits: requests that read stop waiting for the add-on's answer. Writes still wait,
   * as the add-on stores them before it is stopped.
   */
  virtual void OnQuit() {}

  /*!
   * \brief Asks the add-on for a listing. Its items carry the reference of the library item they
   * are.
   * \return false if the add-on refused the request, failed, or can't be reached
   */
  virtual bool List(const std::string& backendId,
                    const ListRequest& request,
                    CFileItemList& items) = 0;

  /*!
   * \brief Asks the add-on for one of its items.
   * \return null if the add-on doesn't have it, refused, failed, or can't be reached
   */
  virtual std::shared_ptr<CFileItem> GetItem(const std::string& backendId,
                                             const MEDIA::ItemReference& reference,
                                             const std::set<Detail>& details) = 0;

  /*!
   * \brief Asks the add-on how a source of one of its items can be played.
   * \return none if it gave no option, failed, or can't be reached
   */
  virtual std::vector<PlaybackOption> ResolveSource(const std::string& backendId,
                                                    const MEDIA::ItemReference& reference,
                                                    const std::string& sourceId)
  {
    return {};
  }

  /*!
   * \brief Asks the add-on how its server is reached, for the images it gives relative to it.
   * \return nullopt if it gave no base URL, failed, or can't be reached
   */
  virtual std::optional<Access> DescribeAccess(const std::string& backendId)
  {
    return std::nullopt;
  }

  /*!
   * \brief Asks the add-on to store a change to one of its items.
   * \return false if it failed or can't be reached
   */
  virtual bool Update(const std::string& backendId,
                      const MEDIA::ItemReference& reference,
                      const ItemChanges& changes)
  {
    return false;
  }

  //! \brief Asks the add-on to look up the information of one of its items again.
  virtual bool Refresh(const std::string& backendId, const MEDIA::ItemReference& reference)
  {
    return false;
  }

  //! \brief Asks the add-on to remove one of its items from its library.
  virtual bool Remove(const std::string& backendId, const MEDIA::ItemReference& reference)
  {
    return false;
  }

  //! \brief Asks the add-on for the art types it keeps for one of its items.
  virtual std::vector<std::string> ListArtTypes(const std::string& backendId,
                                                const MEDIA::ItemReference& reference)
  {
    return {};
  }

  /*!
   * \brief Asks the add-on what it offers to choose from for an art type of one of its items, as
   * ILibraryBackend::GetArtChoices().
   */
  virtual bool ListArt(const std::string& backendId,
                       const MEDIA::ItemReference& reference,
                       const std::string& artType,
                       const std::string& folder,
                       CFileItemList& choices)
  {
    return false;
  }
};

/*!
 * \brief The library backend of a library backend add-on (kodi.library.backend). Its id is
 * "<add-on id>/<instance>".
 */
class CAddonBackend : public ILibraryBackend
{
public:
  CAddonBackend(const std::string& addonId,
                const std::string& instance,
                std::string name,
                std::string icon,
                std::vector<std::string> contentTypes,
                std::set<MEDIA::Capability> stored = {},
                ArtOptions artOptions = {},
                std::vector<MEDIA::MediaType> holders = {});

  const std::string& GetId() const override { return m_id; }
  std::string GetName() const override { return m_name; }
  std::string GetIcon() const override { return m_icon; }
  std::vector<std::string> GetContentTypes() const override { return m_contentTypes; }
  bool Can(const CFileItem& item, MEDIA::Capability capability) const override;
  bool Stores(MEDIA::Capability capability) const override;
  //! \brief What the add-on declares it stores itself, as given to the constructor.
  const std::set<MEDIA::Capability>& GetStored() const { return m_stored; }

  /*!
   * \brief Names which of the capabilities its add-on declares apply to an item it lists, such as
   * "progress"; without, all do.
   */
  static void SetCapabilities(CFileItem& item, const std::vector<std::string>& capabilities);

  bool List(const ListRequest& request, CFileItemList& items) override;
  std::shared_ptr<CFileItem> GetItem(const MEDIA::ItemReference& reference,
                                     const std::set<Detail>& details) override;

  //! \brief What the add-on told LearnContent(); nullopt for a kind it wasn't asked or couldn't tell.
  std::optional<bool> HasContent(Content content) override;
  std::vector<PlaybackOption> ResolveSource(const MEDIA::ItemReference& reference,
                                            const std::string& sourceId) override;
  std::optional<Access> GetAccess() override;
  bool UpdateItem(const MEDIA::ItemReference& reference, const ItemChanges& changes) override;
  bool RefreshItem(const MEDIA::ItemReference& reference) override;
  bool RemoveItem(const MEDIA::ItemReference& reference) override;
  std::vector<std::string> GetArtTypes(const MEDIA::ItemReference& reference) override;
  //! \brief What the add-on declares on its "chooseart" capability; none without it.
  ArtOptions GetArtOptions(const MEDIA::ItemReference& reference,
                           const std::string& artType) const override;
  //! \brief What the add-on declares on its "chooseart" capability, whether or not it stores art.
  const ArtOptions& GetDeclaredArtOptions() const { return m_artOptions; }
  //! \brief The holder types the add-on declares on its "progress" capability.
  bool HandlesAsWhole(MEDIA::Capability capability, const MEDIA::MediaType& holder) const override;
  const std::vector<MEDIA::MediaType>& GetDeclaredHolders() const { return m_holders; }
  bool GetArtChoices(const MEDIA::ItemReference& reference,
                     const std::string& artType,
                     const std::string& folder,
                     CFileItemList& choices) override;

  //! \brief The add-on registered; null when it went away. Forgets what it has.
  void Connect(std::shared_ptr<IAddonBackendConnection> connection);

  /*!
   * \brief Available while its add-on is connected and doesn't report being offline, once what it
   * has is known (see MarkContentKnown()).
   */
  bool IsAvailable() const override;

  /*!
   * \brief Makes the connected backend available: once it has learned what it has (LearnContent()),
   * or once the time for that is up.
   * \param connection the connection it learned that for, so that a connection that went away
   * doesn't make a new one available
   * \return whether it became available now; false if it was already, or isn't connected with
   * \p connection
   */
  bool MarkContentKnown(const IAddonBackendConnection* connection);

  /*!
   * \brief The add-on reports whether its backend is available, such as whether its server can be
   * reached; until then it is.
   * \return whether that changed
   */
  bool SetOnline(bool online);

  /*!
   * \brief Asks the connected add-on whether it has each kind of content of the content types it
   * serves, and keeps the answers while it stays connected. Waits for the add-on's answers.
   */
  void LearnContent() override;

  /*!
   * \brief What LearnContent() learned, by item type ("movie", "set", "tvshow", "musicvideo",
   * "song"), to remember it for the next time the add-on connects.
   */
  std::map<std::string, bool, std::less<>> GetContent() const;

  /*!
   * \brief Takes what it had when its add-on last connected, until LearnContent() learns it again.
   * Item types it doesn't serve or Kodi doesn't know are left out.
   */
  void SetContent(const std::map<std::string, bool, std::less<>>& content);

private:
  std::string m_id;
  std::string m_name;
  std::string m_icon;
  std::vector<std::string> m_contentTypes;
  std::set<MEDIA::Capability> m_stored;
  ArtOptions m_artOptions;
  std::vector<MEDIA::MediaType> m_holders;
  mutable CCriticalSection m_lock;
  std::shared_ptr<IAddonBackendConnection> m_connection;
  bool m_online{true};
  //! Whether what it has is known, or the time to learn it is up, since it connected
  bool m_contentKnown{false};
  std::map<Content, bool> m_content;
};

} // namespace KODI::LIBRARIES

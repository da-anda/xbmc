/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "media/LibraryItemReference.h"
#include "threads/CriticalSection.h"
#include "threads/Timer.h"

#include <chrono>
#include <functional>
#include <memory>
#include <optional>

class CFileItem;

namespace KODI::LIBRARIES
{
struct ItemChanges;
}

namespace KODI::UTILS
{
/*!
 * \brief Changes the user rating of library items in steps, such as one per key press. Steps that
 * follow each other quickly are added up and stored once, when they pause, within 0 to 10. An item
 * shows its new rating once its library reports it stored.
 */
class CUserRatingSteps
{
public:
  static CUserRatingSteps& GetInstance();

  /*!
   * \brief Changes the user rating of \p item by \p steps; nothing for an item whose rating can't
   * be changed.
   */
  void ChangeBy(const CFileItem& item, int steps);

  //! Stores a change of an item; false if it wasn't sent to its library
  using Store = std::function<bool(const CFileItem& item, const LIBRARIES::ItemChanges& changes)>;

  /*!
   * \param pause how long steps pause before the rating they give is stored
   * \param store stores the rating; empty for LIBRARIES::UpdateItemInBackground()
   */
  explicit CUserRatingSteps(std::chrono::milliseconds pause = std::chrono::milliseconds{500},
                            Store store = {});
  ~CUserRatingSteps();

private:
  void OnPause();
  //! Stores the rating the steps so far give; with m_lock held
  void StoreSteps();

  const std::chrono::milliseconds m_pause;
  const Store m_store;
  CCriticalSection m_lock;
  CTimer m_timer;
  //! The item being stepped, its rating before the steps, and the rating they give
  std::unique_ptr<CFileItem> m_item;
  int m_from{0};
  int m_rating{0};
  //! The item whose rating was stored last, and that rating, until its library reports it
  std::optional<MEDIA::ItemReference> m_stored;
  int m_storedRating{0};
};
} // namespace KODI::UTILS

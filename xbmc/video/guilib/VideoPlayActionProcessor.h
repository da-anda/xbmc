/*
 *  Copyright (C) 2023-2025 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "video/guilib/VideoActionProcessorBase.h"

#include <memory>
#include <optional>

class CFileItem;

namespace KODI::VIDEO::GUILIB
{
class CVideoPlayActionProcessor : public CVideoActionProcessorBase
{
public:
  using CVideoActionProcessorBase::CVideoActionProcessorBase;

  void SetChoosePlayer() { m_choosePlayer = true; }
  void SetChooseStackPart() { m_chooseStackPart = true; }

  static Action ChoosePlayOrResume(const CFileItem& item);

protected:
  Action GetDefaultAction() override;
  bool Process(Action action) override;

  virtual bool OnResumeSelected();
  virtual bool OnPlaySelected();

private:
  CVideoPlayActionProcessor() = delete;
  unsigned int ChooseStackPart() const;
  /*!
   * \brief Of an item with variants, chooses the variant to play and makes it the item: for
   * resuming one of those in progress, else the default variant or one the user chooses.
   * \return the action for the chosen variant; nullopt if the user cancelled, the action as it is
   * if the variants can't be listed
   */
  std::optional<Action> ChooseVariant(Action action);
  Action ChoosePlayOrResume() const;
  static Action ChoosePlayOrResume(const std::string& resumeString);
  void SetResumeData();
  void SetStartData();
  void Play(const std::string& player);

  bool m_chooseStackPart{false};
  bool m_variantChosen{false};
  bool m_choosePlayer{false};
  unsigned int m_chosenStackPart{0};
};
} // namespace KODI::VIDEO::GUILIB

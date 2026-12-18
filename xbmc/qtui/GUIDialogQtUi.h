/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "guilib/GUIDialog.h"

#include <chrono>
#include <memory>

namespace KODI::QTUI
{
class CQtUiHost;
}

/*!
 * \brief A dialog whose content is a Qt Quick scene.
 *
 * The scene is drawn by Qt into a texture; the dialog draws that texture as
 * one quad in the GUI pass, so the window manager, dirty regions and the
 * video and HDR compositing treat it like any other dialog.
 */
class CGUIDialogQtUi : public CGUIDialog
{
public:
  CGUIDialogQtUi();
  ~CGUIDialogQtUi() override;

  void Process(unsigned int currentTime, CDirtyRegionList& dirtyregions) override;
  void Render() override;
  bool OnAction(const CAction& action) override;

protected:
  void OnInitWindow() override;

private:
  void LogStatistics();

  std::unique_ptr<KODI::QTUI::CQtUiHost> m_host;
  bool m_failed{false};
  int m_width{0};
  int m_height{0};

  unsigned int m_frames{0};
  unsigned int m_draws{0};
  std::chrono::steady_clock::duration m_drawTime{};
  std::chrono::steady_clock::duration m_drawTimeMax{};
  std::chrono::steady_clock::duration m_idleTime{};
};

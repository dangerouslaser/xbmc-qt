/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "qtui/host/QtUiBackend.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class CFileItem;

namespace KODI::QTUI
{

//! Counts the times the window's view control was given items, so far.
uint32_t ViewBindCount(int windowId);

/*!
 * \brief A media window's directory as its view control shows it, for a native window that
 * draws it with a view of its own.
 *
 * The window stays the controller: it fetches, sorts and filters, and acts on its items when
 * its view tells it to. What the view control is given is copied at its hooks (ViewHooks.h),
 * never in between, so the items stay alive and consistent while the window rebuilds its
 * list. Commands reach the window as its view container's messages would.
 *
 * The rows are the view's items without the parent folder item, which a native view does not
 * show: Back goes up. Rows and selection are mapped around it, and a selection of it moves to
 * the first item.
 */
class CMediaWindowSource
{
public:
  explicit CMediaWindowSource(int windowId);
  ~CMediaWindowSource();

  int WindowId() const { return m_windowId; }

  /*!
   * \brief The window's state, if anything changed since the last call; state.list is not set.
   * \param bound set if the items were given to the view since; \p items then holds them
   * \return false if nothing changed
   */
  bool Take(MediaWindowState& state, std::vector<std::shared_ptr<CFileItem>>& items, bool& bound);

  //! Move the selection of the window's view to \p item, found near row \p hint.
  bool Select(const CFileItem* item, int hint);
  //! Do what the view does with \p item for \p action: select it, then click the view.
  bool Act(const CFileItem* item, int hint, int action);
  //! Stop the window's directory fetch, if it runs (WaitForDirectory()).
  void CancelLoad();
  //! The view handles \p action on its list (a letter jump; \p text for KEY_UNICODE).
  bool SendAction(int action, const std::string& text);
  //! Do what the window's side menu does for \p command (MediaCommand).
  bool Command(MediaCommand command, int value, const std::string& text);

private:
  int m_windowId;
  uint32_t m_changes{0};
  uint32_t m_binds{0};
};

} // namespace KODI::QTUI

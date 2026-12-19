/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

// Lets CGUIViewControl tell the Qt UI what a media window shows, for native windows that draw
// it with views of their own, and lets a native media window be drawn while it fetches.

#ifdef HAVE_QTUI

#include <functional>
#include <string>

class CFileItemList;
class CGUIViewControl;
class IRunnable;

namespace KODI::QTUI
{

enum ViewChange : unsigned int
{
  VIEW_BOUND = 1u << 0, //!< the items were given to the view, and the selection set
  VIEW_SELECTED = 1u << 1, //!< the window set the selection
  VIEW_SHOWN = 1u << 2, //!< the view was chosen; the views available may have changed
  VIEW_SWITCHED = VIEW_SHOWN | VIEW_SELECTED, //!< another view shows the items now
  VIEW_CLEARED = 1u << 3, //!< the view's items were taken away
  VIEW_GONE = 1u << 4, //!< the view control is destroyed
};

//! On the GUI thread, after the view control did \p change; \p items are those it shows.
void OnViewControl(const CGUIViewControl& view,
                   int windowId,
                   const CFileItemList* items,
                   unsigned int change);

/*!
 * \brief Run a media window's directory fetch, as CGUIDialogBusy::Wait(job, 100, true) does.
 *
 * A native window keeps being drawn from the start, shows its own loading state instead of the
 * busy dialog, and can cancel the fetch.
 * \param path the directory fetched
 * \param render runs one iteration of the application's render loop
 * \return false if the fetch was cancelled
 */
bool WaitForDirectory(int windowId,
                      const std::string& path,
                      IRunnable& job,
                      const std::function<void()>& render);

} // namespace KODI::QTUI

#define QTUI_VIEW_CHANGED(change) \
  KODI::QTUI::OnViewControl(*this, m_parentWindow, m_fileItems, KODI::QTUI::VIEW_##change)
#define QTUI_WAIT_FOR_DIRECTORY(job, path) \
  KODI::QTUI::WaitForDirectory(GetID(), path, job, [this] { ProcessRenderLoop(false); })

#else

#define QTUI_VIEW_CHANGED(change) ((void)0)
#define QTUI_WAIT_FOR_DIRECTORY(job, path) CGUIDialogBusy::Wait(&(job), 100, true)

#endif

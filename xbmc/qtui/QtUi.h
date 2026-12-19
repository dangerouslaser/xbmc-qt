/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <chrono>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class CGUIWindow;
class CGUIWindowManager;

namespace INFO
{
class InfoBool;
}

namespace KODI::QTUI
{

class CGuilibBackend;
class CQtUiHost;

/*!
 * \brief Draws the windows that have a QML file with one Qt Quick scene.
 *
 * Follows the windows guilib renders: a window whose XML file has a QML file
 * of the same name in the converted skin is opened in the scene, closed when
 * guilib starts its close animation and destroyed when guilib stops rendering
 * it. guilib still processes such a window, but of its controls renders only
 * those Kodi draws below the scene: video, visualisation, game and add-on
 * rendering.
 *
 * Without a converted skin directory nothing happens.
 */
class CQtUi
{
public:
  explicit CQtUi(CGUIWindowManager& windowManager);
  ~CQtUi();

  void LoadSkin();
  void UnloadSkin();
  //! Destroy the scene, with the GUI's GL context current.
  void Destroy();

  /*!
   * \brief Follow the windows guilib renders this frame and advance the scene.
   * \param dialogs the active dialogs in render order
   * \return true if the whole screen has to be rendered again
   */
  bool Process(CGUIWindow* activeWindow,
               const std::vector<std::shared_ptr<CGUIWindow>>& dialogs,
               unsigned int currentTime);

  //! True while the scene shows a window.
  bool IsPresenting() const { return !m_order.empty(); }

  //! Whether the scene draws the window in place of guilib, once guilib renders it.
  bool DrawsWindow(const CGUIWindow& window);

  //! Render pass of CGUIWindowManager while the scene shows a window.
  void RenderPass(CGUIWindow* activeWindow,
                  const std::vector<std::shared_ptr<CGUIWindow>>& dialogs) const;

private:
  struct Window
  {
    CGUIWindow* window;
    int id;
    std::string name; //!< empty: guilib draws the window
    bool open{false};
    bool closing{false};
  };

  bool CreateHost();
  bool IsOff();
  std::string FindQmlName(const CGUIWindow& window) const;
  bool IsPresented(const CGUIWindow* window) const;
  void RenderWindow(CGUIWindow& window) const;
  void DrawScene() const;
  void LogStatistics();

  std::unique_ptr<CGuilibBackend> m_backend;
  std::unique_ptr<CQtUiHost> m_host;
  bool m_hostFailed{false};

  std::string m_skinDir;
  std::unordered_map<std::string, std::string> m_qmlNames; //!< lower case -> as on disk
  std::unordered_set<std::string> m_failedNames;
  std::shared_ptr<INFO::InfoBool> m_offCondition;

  std::vector<Window> m_windows;
  std::vector<CGUIWindow*> m_rendered;
  std::vector<int> m_order; //!< open in the scene, bottom first
  std::vector<int> m_nextOrder;

  unsigned int m_frames{0};
  unsigned int m_draws{0};
  std::chrono::steady_clock::duration m_drawTime{};
  std::chrono::steady_clock::duration m_drawTimeMax{};
  std::chrono::steady_clock::duration m_idleTime{};
};

} // namespace KODI::QTUI

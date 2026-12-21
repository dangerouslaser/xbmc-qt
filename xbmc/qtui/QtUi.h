/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "qtui/host/QtUiBuffer.h"
#include "utils/Geometry.h"

#include <chrono>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class CAction;
class CGUIWindow;
class CGUIWindowManager;

namespace INFO
{
class InfoBool;
}

namespace OVERLAY
{
struct SSubtitleContent;
}

namespace KODI::WINDOWING
{
class IGuiPageSink;
}

namespace KODI::QTUI
{

class CGuilibBackend;
struct SubtitleLook;
class CQtUiGlImport;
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
 * A native window (native/<name>.qml) is the window's QML alone: guilib keeps
 * the window's lifecycle but neither processes, renders nor navigates its
 * controls. Actions go to its QML first, and its close waits for the QML's
 * close transition. A native window whose file starts with a line
 * "// qtui-when: <condition>" is native only while the condition is true,
 * evaluated in the window when it opens and whenever its view is given items;
 * otherwise its converted QML shows it.
 *
 * Without a converted skin directory nothing happens.
 *
 * Qt runs on a thread of its own and draws into buffers with Vulkan, else with OpenGL ES, else
 * (while Qt has not started on its thread) it draws on the main loop's thread; each step down
 * is logged with its reason. KODI_QTUI_THREAD=gl starts at OpenGL ES, =0 on the main loop's
 * thread. Threaded, the main loop draws the newest buffer with what guilib draws. While Qt shows every
 * window guilib renders, nothing is drawn below it and the window system takes pages drawn
 * outside the main loop (IGuiPageSink), Qt's thread hands its pages to the window system itself
 * and the main loop draws nothing.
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
  //! Whether the window is a native window, which guilib neither processes nor navigates.
  bool IsNative(const CGUIWindow& window);
  //! Whether a native window that guilib closes still plays its close transition.
  bool IsClosing(const CGUIWindow& window);
  /*!
   * \brief At skin load, for each window: a window the skin has a native window for gets its
   * skin file loaded now rather than on its first open, and its native root made ahead in
   * frames where nothing changes.
   */
  void PrepareWindow(CGUIWindow& window);

  /*!
   * \brief Offer an action guilib hands to a window to its QML first.
   * \return true if a native window's QML accepted it
   */
  bool OnAction(const CGUIWindow& window, const CAction& action);

  //! Render pass of CGUIWindowManager while the scene shows a window.
  void RenderPass(CGUIWindow* activeWindow,
                  const std::vector<std::shared_ptr<CGUIWindow>>& dialogs) const;
  //! After the render pass: the video on its own layer, where a native window shows it.
  void RenderEx() const { RenderVideo(false); }

  //! The scene's pages go to the screen without the main loop, which then renders nothing.
  bool PublishesPages() const { return m_publishing; }
  //! While pages are published: draw the one on screen, which the main loop does not present.
  bool DrawShownPage();

private:
  enum class Kind
  {
    None, //!< guilib draws the window
    Converted,
    Native,
  };

  struct Window
  {
    CGUIWindow* window;
    int id;
    std::string name; //!< empty: guilib draws the window
    bool native{false};
    bool takesKeys{true}; //!< CQtUiHost::TakesKeys()
    std::shared_ptr<INFO::InfoBool> when; //!< the condition for native, if it has one
    uint32_t bound{0}; //!< ViewBindCount() when it was evaluated
    bool open{false};
    //! seen first this frame: opened in the next, apart from the work that opened it
    bool pending{true};
    bool closing{false};
    bool closed{false}; //!< a native window's close transition is over
    std::chrono::steady_clock::time_point closeStart{};
  };
  //! Windows to make ahead (PrepareWindow()), with their native QML names; the last first.
  std::vector<std::pair<int, std::string>> m_toPrepare;
  //! Frames in a row in which the scene was not drawn.
  int m_idleFrames{0};

  enum class Threading
  {
    Off,
    Vulkan,
    Gl,
  };
  class CPagePublisher;

  bool CreateHost();
  bool InitializeThreaded(int width, int height);
  //! True while the shown page is held for windows Qt opens in the next frame.
  bool UpdatePublishing();
  void StopPublishing();
  bool IsOff();
  bool IsNativeOff();
  Kind KindOf(const CGUIWindow& window);
  std::string FindQmlName(const CGUIWindow& window,
                          bool& native,
                          std::shared_ptr<INFO::InfoBool>* when = nullptr) const;
  Window* FindEntry(const CGUIWindow& window);
  void Reset();
  void SetInputWindow(int windowId);
  void UpdateEarlyKeys();
  void StopEarlyKeys();
  bool IsPresented(const CGUIWindow* window) const;
  void RenderWindow(CGUIWindow& window) const;
  void DrawScene() const;
  /*!
   * \brief While a native window is the active one: the video area of the topmost native window
   * that has one (IBackend::SetVideoArea()), none while no video renders.
   * \return true if the screen is to be rendered again: the area changed, or the GUI pass draws
   * the video
   */
  bool UpdateVideoArea(const CGUIWindow* activeWindow);
  //! The video in the area, as CGUIVideoControl::Render() (gui) and RenderEx() draw it.
  void RenderVideo(bool gui) const;
  void LogStatistics();
  //! Before the scene's frame: the subtitles over full-screen video, for the scene to draw.
  void TakeSubtitles();

  CGUIWindowManager& m_windowManager;
  std::unique_ptr<CGuilibBackend> m_backend;
  std::unique_ptr<CQtUiHost> m_host;
  bool m_hostFailed{false};

  Threading m_threading; //!< asked for; after CreateHost(), what it reached
  std::unique_ptr<CQtUiGlImport> m_import;
  CQtUiBuffer m_drawn; //!< threaded: the buffer the main loop draws, held until the next frame
  unsigned int m_drawnTexture{0};
  KODI::WINDOWING::IGuiPageSink* m_sink{nullptr};
  std::unique_ptr<CPagePublisher> m_publisher;
  bool m_scanout{false};
  bool m_publishing{false};
  bool m_subtitlesTaken{false};
  bool m_subtitlesInScene{false}; //!< as last logged
  CRect m_videoArea; //!< in screen pixels; empty for none
  //! The active window is a native one. Full-screen video never is (no native VideoFullScreen):
  //! if one is added, RenderVideo needs a full-screen test, or its picture goes out empty.
  bool m_nativeActive{false};
  //! The looks made for the subtitles of the last frame, by what Kodi made them from
  std::unordered_map<const OVERLAY::SSubtitleContent*, std::shared_ptr<const SubtitleLook>>
      m_subtitleLooks;

  std::string m_skinDir;
  std::string m_nativeDir; //!< the skin's native/, else Kodi's for the skin
  std::unordered_map<std::string, std::string> m_qmlNames; //!< lower case -> as on disk
  std::unordered_map<std::string, std::string> m_nativeNames; //!< as m_qmlNames, of native/
  std::unordered_map<std::string, std::string> m_nativeWhen; //!< lower case -> condition
  std::unordered_set<std::string> m_failedNames;
  std::shared_ptr<INFO::InfoBool> m_offCondition;
  std::shared_ptr<INFO::InfoBool> m_nativeOffCondition;
  bool m_nativeOff{false};
  std::chrono::steady_clock::time_point m_freeDriverBufferAt{};
  int m_inputWindow{-1};
  int m_earlyKeysWindow{-1}; //!< the input window m_earlyKeys was read for
  bool m_earlyKeys{false}; //!< whether its early keys are observed
  bool m_earlyAnswers{false}; //!< whether it answers them
  bool m_earlyAnswering{false}; //!< whether early keys are answered now
  const char* m_earlyKeysOff{"not publishing"}; //!< why early keys are off, the last logged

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

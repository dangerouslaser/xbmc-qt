/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace KODI::QTUI
{

class IBackend;

//! Actions a native window receives as Qt key events (Qt.Key_Left, ..., see README.md).
enum class NavKey
{
  None,
  Left,
  Right,
  Up,
  Down,
  Select,
  Back,
  ContextMenu,
  Info,
  PageUp,
  PageDown,
  Home,
  End,
  Play,
  Pause,
  PlayPause,
  Stop,
  Next,
  Previous,
  FastForward,
  Rewind,
};

/*!
 * \brief A Qt Quick scene rendered into a texture of the host's OpenGL ES context.
 *
 * Qt gets its own context, sharing objects with the host's, so neither side
 * sees the other's GL state. All methods must be called on the thread that
 * owns the host context, with that context current; it is current again when
 * they return.
 */
class CQtUiHost
{
public:
  CQtUiHost();
  ~CQtUiHost();

  /*!
   * \param backend answers the scene's questions about the application; may be
   * null for a scene that uses none of the Kodi QML types. Must outlive the host.
   */
  bool Initialize(
      void* eglDisplay, void* eglContext, int width, int height, IBackend* backend = nullptr);

  /*!
   * \brief Name the directory of a converted skin: one QML file per window,
   * named after the window's XML file, and the QML modules they import.
   */
  void SetSkinDir(const std::string& dir);

  /*!
   * \brief Render at a new output size. Windows opened before keep their old placement; destroy
   * and open them again.
   * \return true if the size changed
   */
  bool Resize(int width, int height);

  //! \param name the window's XML file name without its extension, e.g. "Home"
  bool HasWindow(const std::string& name) const;

  /*!
   * \brief Create the window's scene; it starts its open animation.
   * \return false, with GetError(), if the QML could not be loaded
   */
  bool OpenWindow(int windowId, const std::string& name);

  //! Start the window's close animation. The scene stays until DestroyWindow().
  void CloseWindow(int windowId);
  void DestroyWindow(int windowId);
  void DestroyAllWindows();

  //! Stacking order of the open windows, bottom first.
  void SetWindowOrder(const std::vector<int>& windowIds);

  //! Load the scene's root item from QML source. \p url names it in error messages.
  bool LoadData(const std::string& qml, const std::string& url);
  bool LoadFile(const std::string& path);

  bool SetRootProperty(const std::string& name, bool value);

  /*!
   * \brief Advance the scene to \p nowMs and render it if it changed.
   * \return true if the texture was drawn into
   */
  bool Frame(int64_t nowMs);

  //! True while the scene has running animations or objects being created over several
  //! frames, so the next frame will draw again.
  bool IsAnimating() const;

  //! True while textures or images are being loaded; each one draws a frame when it arrives.
  bool IsLoading() const;

  //! Premultiplied RGBA, rows bottom first.
  unsigned int GetTexture() const;

  bool SendKey(int qtKey, const std::string& text);

  /*!
   * \brief A window drawn entirely by its QML: <skin dir>/native/<name>.qml, which wins
   * over <skin dir>/<name>.qml. HasWindow() is true for both kinds.
   */
  bool IsNativeWindow(const std::string& name) const;

  /*!
   * \brief Whether native windows win over converted ones of the same name (the default). Takes
   * effect for windows opened afterwards; destroy the open ones first.
   */
  void SetNativeWindowsEnabled(bool enabled);

  //! True while the window's root runs its own open or close transition (its property busy).
  bool IsWindowBusy(int windowId) const;

  /*!
   * \brief The window that gets SendAction(); its root gets active focus if it is a
   * native window. Opening a native window makes it the input window; 0 for none.
   */
  void SetInputWindow(int windowId);

  /*!
   * \brief Hand an action to the input window.
   * \param key a navigation key, sent as a Qt key event to the focused item; NavKey::None
   * offers the action to the singleton Kodi's actionTriggered signal instead
   * \param id, name the application's action
   * \param repeat the key is held
   * \return true if the scene accepted the action; else the application handles it
   */
  bool SendAction(NavKey key, int id, const std::string& name, bool repeat = false);

  /*!
   * \brief Lay the scene out in units of output pixels / ratio: windows see a
   * (width / ratio) x (height / ratio) scene, rendered at the output's resolution.
   * The default is 1.
   */
  void SetDevicePixelRatio(double ratio);

  const std::string& GetError() const;

private:
  struct Impl;
  std::unique_ptr<Impl> m_impl;
};

} // namespace KODI::QTUI

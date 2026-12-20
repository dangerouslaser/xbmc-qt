/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <memory>
#include <string>

#include <QtCore/QSize>

class QQuickRenderControl;
class QQuickWindow;

namespace KODI::QTUI
{

class CBufferPool;
struct VulkanInfo;
struct VulkanOptions;

/*!
 * \brief What the host's scene renders with and into: the graphics API, its device and the
 * render targets. The host drives the scene the same way on every renderer.
 */
class IRenderer
{
public:
  //! Restores what a renderer changed of the caller's state when it goes.
  struct SGuard
  {
    virtual ~SGuard() = default;
  };

  virtual ~IRenderer() = default;

  //! Before QGuiApplication exists: the graphics API and what Qt's platform plugin needs.
  virtual bool PrepareApplication(std::string& error) = 0;

  //! Keep the caller's graphics state from here to the guard's end; make the device current.
  virtual std::unique_ptr<SGuard> Bind() = 0;

  //! The device \p window renders with; QQuickRenderControl::initialize() follows.
  virtual bool CreateDevice(QQuickWindow& window, std::string& error) = 0;

  //! Render targets of \p size pixels, replacing earlier ones; after initialize().
  virtual bool CreateTargets(QQuickRenderControl& control, QSize size, std::string& error) = 0;

  //! The window's render target, for a scene laid out at \p ratio.
  virtual void SetRatio(QQuickWindow& window, qreal ratio) = 0;

  //! Before QQuickRenderControl::beginFrame(). \return false: nothing can be drawn now
  virtual bool BeginFrame(QQuickWindow& window) = 0;
  //! After QQuickRenderControl::endFrame(): hand the frame on. \return false if it failed
  virtual bool EndFrame() = 0;
  //! Around a frame that is synchronised and not rendered: no target, nothing handed on.
  virtual bool BeginSync(QQuickWindow&) { return true; }
  virtual void EndSync() {}

  //! The device was lost (or a loss was simulated) in the last frame.
  virtual bool DeviceLost() const { return false; }
  /*!
   * \brief Replace a lost device, the scene graph having been invalidated. CreateTargets()
   * follows QQuickRenderControl::initialize() as at the start.
   */
  virtual bool ResetDevice(QQuickWindow&, std::string& error)
  {
    error = "the device cannot be reset";
    return false;
  }

  //! For tests: handle the next frame as if the device had been lost.
  virtual void SimulateDeviceLoss() {}

  //! Release targets and device; the window and its scene graph are gone.
  virtual void Release() = 0;

  //! OpenGL: the texture the scene is rendered into.
  virtual unsigned int Texture() const { return 0; }
};

#ifdef HAVE_DEBUG_TOOLS
//! Debug: whether KODI_DEBUG_FAIL (comma-separated) names \p step, which then fails.
bool DebugFail(const char* step);
#else
constexpr bool DebugFail(const char*)
{
  return false;
}
#endif

std::unique_ptr<IRenderer> CreateGlRenderer(void* eglDisplay, void* eglContext);

/*!
 * \brief OpenGL ES into dma-bufs of \p pool, in a context that shares nothing with the host's,
 * for Qt on a thread of its own. Made with \p eglContext current: it reads its version. Of
 * \p options it takes the buffer count, the consumers' modifiers and scanout.
 */
std::unique_ptr<IRenderer> CreateGlBufferRenderer(void* eglDisplay,
                                                  void* eglContext,
                                                  const VulkanOptions& options,
                                                  std::shared_ptr<CBufferPool> pool,
                                                  VulkanInfo& info);

#ifdef QTUI_VULKAN
//! \param size the first buffers' size; they are allocated before Qt starts
std::unique_ptr<IRenderer> CreateVulkanRenderer(const VulkanOptions& options,
                                                QSize size,
                                                std::shared_ptr<CBufferPool> pool,
                                                VulkanInfo& info);
#endif

} // namespace KODI::QTUI

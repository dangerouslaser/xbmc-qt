/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiEglCurrent.h"
#include "QtUiPlatform.h"
#include "QtUiRenderer.h"

#include <GLES3/gl3.h>
#include <QtGui/QOffscreenSurface>
#include <QtGui/QOpenGLContext>
#include <QtQuick/QQuickGraphicsDevice>
#include <QtQuick/QQuickRenderControl>
#include <QtQuick/QQuickRenderTarget>
#include <QtQuick/QQuickWindow>

using namespace KODI::QTUI;

namespace
{

/*!
 * \brief OpenGL ES in a context of Qt's that shares objects with the host's, rendering into a
 * texture the host draws. Rows are bottom first.
 */
class CGlRenderer : public IRenderer
{
public:
  CGlRenderer(void* eglDisplay, void* eglContext) : m_display(eglDisplay), m_context(eglContext)
  {
  }

  bool PrepareApplication(std::string& error) override
  {
    if (DebugFail("unthreaded"))
    {
      error = "KODI_DEBUG_FAIL=unthreaded";
      return false;
    }
    GLint major = 0;
    GLint minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (major < 3)
    {
      error = "the host context is not OpenGL ES 3";
      return false;
    }
    SetPlatformHost(m_display, m_context, major, minor);
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
    return true;
  }

  std::unique_ptr<SGuard> Bind() override
  {
    auto guard = std::make_unique<SCurrent>();
    if (m_qtContext)
      m_qtContext->makeCurrent(m_surface.get());
    return guard;
  }

  bool CreateDevice(QQuickWindow& window, std::string& error) override
  {
    m_qtContext = std::make_unique<QOpenGLContext>();
    if (!m_qtContext->create())
    {
      error = "could not create a context sharing the host's";
      return false;
    }
    m_surface = std::make_unique<QOffscreenSurface>();
    m_surface->setFormat(m_qtContext->format());
    m_surface->create();
    if (!m_qtContext->makeCurrent(m_surface.get()))
    {
      error = "could not make Qt's context current";
      return false;
    }
    window.setGraphicsDevice(QQuickGraphicsDevice::fromOpenGLContext(m_qtContext.get()));
    return true;
  }

  bool CreateTargets(QQuickRenderControl& control, QSize size, std::string&) override
  {
    const GLuint old = m_texture;
    glGenTextures(1, &m_texture);
    glBindTexture(GL_TEXTURE_2D, m_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, size.width(), size.height());
    glBindTexture(GL_TEXTURE_2D, 0);
    m_size = size;
    control.window()->setRenderTarget(QQuickRenderTarget::fromOpenGLTexture(m_texture, size));
    if (old != 0)
      glDeleteTextures(1, &old);
    return true;
  }

  void SetRatio(QQuickWindow& window, qreal ratio) override
  {
    QQuickRenderTarget target = QQuickRenderTarget::fromOpenGLTexture(m_texture, m_size);
    target.setDevicePixelRatio(ratio);
    window.setRenderTarget(target);
  }

  bool BeginFrame(QQuickWindow&) override
  {
    auto guard = std::make_unique<SCurrent>();
    if (!m_qtContext->makeCurrent(m_surface.get()))
      return false;
    m_frame = std::move(guard);
    return true;
  }

  bool EndFrame() override
  {
    // The host samples the texture from its own context.
    glFlush();
    m_frame.reset();
    return true;
  }

  bool BeginSync(QQuickWindow& window) override { return BeginFrame(window); }
  void EndSync() override { m_frame.reset(); }

  void Release() override
  {
    if (m_texture != 0)
      glDeleteTextures(1, &m_texture);
    m_texture = 0;
    if (m_qtContext)
      m_qtContext->doneCurrent();
  }

  unsigned int Texture() const override { return m_texture; }

private:
  struct SCurrent : SGuard
  {
    CEglCurrent host;
  };

  void* m_display;
  void* m_context;
  std::unique_ptr<QOpenGLContext> m_qtContext;
  std::unique_ptr<QOffscreenSurface> m_surface;
  std::unique_ptr<SGuard> m_frame;
  GLuint m_texture{0};
  QSize m_size;
};

} // namespace

std::unique_ptr<IRenderer> KODI::QTUI::CreateGlRenderer(void* eglDisplay, void* eglContext)
{
  return std::make_unique<CGlRenderer>(eglDisplay, eglContext);
}

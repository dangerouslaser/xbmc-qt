/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiHost.h"

#include "QtUiPlatform.h"

#include <clocale>

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <QtCore/QAnimationDriver>
#include <QtCore/QCoreApplication>
#include <QtCore/QUrl>
#include <QtCore/QtPlugin>
#include <QtGui/QFocusEvent>
#include <QtGui/QGuiApplication>
#include <QtGui/QKeyEvent>
#include <QtGui/QOffscreenSurface>
#include <QtGui/QOpenGLContext>
#include <QtGui/QOpenGLFunctions>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQuick/QQuickGraphicsDevice>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickRenderControl>
#include <QtQuick/QQuickRenderTarget>
#include <QtQuick/QQuickWindow>

Q_IMPORT_PLUGIN(KodiQtUiPlatformPlugin)

using namespace KODI::QTUI;

namespace
{

// Steps Qt's animations with the host's frame clock instead of a timer.
class CAnimationDriver : public QAnimationDriver
{
public:
  void SetTime(qint64 nowMs) { m_now = nowMs; }
  qint64 elapsed() const override { return m_now - m_start; }
  void start() override
  {
    m_start = m_now;
    QAnimationDriver::start();
  }

private:
  qint64 m_now{0};
  qint64 m_start{0};
};

class CHostCurrent
{
public:
  CHostCurrent()
    : m_display(eglGetCurrentDisplay()),
      m_context(eglGetCurrentContext()),
      m_draw(eglGetCurrentSurface(EGL_DRAW)),
      m_read(eglGetCurrentSurface(EGL_READ))
  {
  }
  ~CHostCurrent() { eglMakeCurrent(m_display, m_draw, m_read, m_context); }

private:
  EGLDisplay m_display;
  EGLContext m_context;
  EGLSurface m_draw;
  EGLSurface m_read;
};

} // namespace

struct CQtUiHost::Impl
{
  int argc{1};
  char arg0[5]{"kodi"};
  char* argv[2]{arg0, nullptr};

  std::unique_ptr<QGuiApplication> app;
  std::unique_ptr<CAnimationDriver> driver;
  std::unique_ptr<QOpenGLContext> context;
  std::unique_ptr<QOffscreenSurface> surface;
  std::unique_ptr<QQuickRenderControl> renderControl;
  std::unique_ptr<QQuickWindow> window;
  std::unique_ptr<QQmlEngine> engine;
  std::unique_ptr<QQuickItem> root;

  GLuint texture{0};
  int width{0};
  int height{0};
  bool sceneChanged{false};
  bool renderRequested{false};
  std::string error;

  bool Load(QQmlComponent& component);
};

CQtUiHost::CQtUiHost() : m_impl(std::make_unique<Impl>())
{
}

CQtUiHost::~CQtUiHost()
{
  if (!m_impl->context)
    return;

  CHostCurrent host;
  m_impl->context->makeCurrent(m_impl->surface.get());
  m_impl->root.reset();
  m_impl->engine.reset();
  m_impl->window.reset();
  m_impl->renderControl.reset();
  if (m_impl->texture != 0)
    glDeleteTextures(1, &m_impl->texture);
  m_impl->context->doneCurrent();
}

bool CQtUiHost::Initialize(void* eglDisplay, void* eglContext, int width, int height)
{
  Impl& d = *m_impl;
  d.width = width;
  d.height = height;

  GLint major = 0;
  GLint minor = 0;
  glGetIntegerv(GL_MAJOR_VERSION, &major);
  glGetIntegerv(GL_MINOR_VERSION, &minor);
  if (major < 3)
  {
    d.error = "the host context is not OpenGL ES 3";
    return false;
  }
  SetPlatformHost(eglDisplay, eglContext, major, minor);

  CHostCurrent host;

  // QCoreApplication adopts the environment's locale; the host keeps its own.
  const std::string locale = std::setlocale(LC_ALL, nullptr);
  qputenv("QT_QPA_PLATFORM", PLATFORM_NAME);
  QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
  d.app = std::make_unique<QGuiApplication>(d.argc, d.argv);
  std::setlocale(LC_ALL, locale.c_str());

  d.driver = std::make_unique<CAnimationDriver>();
  d.driver->install();

  d.context = std::make_unique<QOpenGLContext>();
  if (!d.context->create())
  {
    d.error = "could not create a context sharing the host's";
    return false;
  }
  d.surface = std::make_unique<QOffscreenSurface>();
  d.surface->setFormat(d.context->format());
  d.surface->create();
  if (!d.context->makeCurrent(d.surface.get()))
  {
    d.error = "could not make Qt's context current";
    return false;
  }

  d.renderControl = std::make_unique<QQuickRenderControl>();
  d.window = std::make_unique<QQuickWindow>(d.renderControl.get());
  d.window->setColor(Qt::transparent);
  d.window->setGeometry(0, 0, width, height);
  d.window->setGraphicsDevice(QQuickGraphicsDevice::fromOpenGLContext(d.context.get()));
  if (!d.renderControl->initialize())
  {
    d.error = "QQuickRenderControl::initialize failed";
    return false;
  }

  glGenTextures(1, &d.texture);
  glBindTexture(GL_TEXTURE_2D, d.texture);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, width, height);
  glBindTexture(GL_TEXTURE_2D, 0);
  d.window->setRenderTarget(
      QQuickRenderTarget::fromOpenGLTexture(d.texture, QSize(width, height)));

  QObject::connect(d.renderControl.get(), &QQuickRenderControl::sceneChanged, d.window.get(),
                   [&d] { d.sceneChanged = true; });
  QObject::connect(d.renderControl.get(), &QQuickRenderControl::renderRequested, d.window.get(),
                   [&d] { d.renderRequested = true; });

  d.engine = std::make_unique<QQmlEngine>();
  d.sceneChanged = true;
  return true;
}

bool CQtUiHost::Impl::Load(QQmlComponent& component)
{
  if (component.isError())
  {
    error = component.errorString().toStdString();
    return false;
  }
  QObject* object = component.create();
  QQuickItem* item = qobject_cast<QQuickItem*>(object);
  if (!item)
  {
    delete object;
    error = component.isError() ? component.errorString().toStdString()
                                : "the scene's root is not an Item";
    return false;
  }
  root.reset(item);
  root->setParentItem(window->contentItem());
  root->setSize(QSizeF(width, height));

  QFocusEvent focus(QEvent::FocusIn);
  QCoreApplication::sendEvent(window.get(), &focus);
  sceneChanged = true;
  return true;
}

bool CQtUiHost::LoadData(const std::string& qml, const std::string& url)
{
  CHostCurrent host;
  QQmlComponent component(m_impl->engine.get());
  component.setData(QByteArray::fromStdString(qml), QUrl(QString::fromStdString(url)));
  return m_impl->Load(component);
}

bool CQtUiHost::LoadFile(const std::string& path)
{
  CHostCurrent host;
  QQmlComponent component(m_impl->engine.get(),
                          QUrl::fromLocalFile(QString::fromStdString(path)));
  return m_impl->Load(component);
}

bool CQtUiHost::SetRootProperty(const std::string& name, bool value)
{
  return m_impl->root && m_impl->root->setProperty(name.c_str(), value);
}

bool CQtUiHost::Frame(int64_t nowMs)
{
  Impl& d = *m_impl;

  d.driver->SetTime(nowMs);
  if (d.driver->isRunning())
    d.driver->advance();
  QCoreApplication::sendPostedEvents();
  QCoreApplication::processEvents();

  if (!d.sceneChanged && !d.renderRequested)
    return false;

  CHostCurrent host;
  if (!d.context->makeCurrent(d.surface.get()))
    return false;

  d.sceneChanged = false;
  d.renderRequested = false;
  d.renderControl->polishItems();
  d.renderControl->beginFrame();
  d.renderControl->sync();
  d.renderControl->render();
  d.renderControl->endFrame();
  // The host samples the texture from its own context.
  glFlush();
  return true;
}

bool CQtUiHost::IsAnimating() const
{
  return m_impl->driver && m_impl->driver->isRunning();
}

unsigned int CQtUiHost::GetTexture() const
{
  return m_impl->texture;
}

bool CQtUiHost::SendKey(int qtKey, const std::string& text)
{
  if (!m_impl->window)
    return false;

  const QString qtext = QString::fromStdString(text);
  QKeyEvent press(QEvent::KeyPress, qtKey, Qt::NoModifier, qtext);
  QCoreApplication::sendEvent(m_impl->window.get(), &press);
  QKeyEvent release(QEvent::KeyRelease, qtKey, Qt::NoModifier, qtext);
  QCoreApplication::sendEvent(m_impl->window.get(), &release);
  return press.isAccepted();
}

const std::string& CQtUiHost::GetError() const
{
  return m_impl->error;
}

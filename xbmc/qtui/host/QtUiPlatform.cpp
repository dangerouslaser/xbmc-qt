/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiPlatform.h"

#include <memory>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <QtCore/QScopedPointer>
#include <QtGui/QImage>
#include <QtGui/QOffscreenSurface>
#include <QtGui/QOpenGLContext>
#include <QtGui/QSurfaceFormat>
#include <QtGui/private/qgenericunixeventdispatcher_p.h>
#include <QtGui/private/qgenericunixfontdatabase_p.h>
#include <QtGui/qpa/qplatformbackingstore.h>
#include <QtGui/qpa/qplatformintegration.h>
#include <QtGui/qpa/qplatformintegrationplugin.h>
#include <QtGui/qpa/qplatformnativeinterface.h>
#include <QtGui/qpa/qplatformoffscreensurface.h>
#include <QtGui/qpa/qplatformopenglcontext.h>
#include <QtGui/qpa/qplatformscreen.h>
#include <QtGui/qpa/qplatformservices.h>
#include <QtGui/qpa/qplatformwindow.h>
#include <QtGui/qpa/qwindowsysteminterface.h>
#ifdef QTUI_VULKAN
#include <QtGui/private/qbasicvulkanplatforminstance_p.h>
#endif

namespace
{

struct HostContext
{
  EGLDisplay display{EGL_NO_DISPLAY};
  EGLContext context{EGL_NO_CONTEXT};
  int major{3};
  int minor{0};
  bool share{true};
};

HostContext g_host;

// The host owns the output; Qt only needs a screen to size and scale against.
class CScreen : public QPlatformScreen
{
public:
  QRect geometry() const override { return QRect(0, 0, 3840, 2160); }
  int depth() const override { return 32; }
  QImage::Format format() const override { return QImage::Format_ARGB32_Premultiplied; }
  QDpi logicalDpi() const override { return QDpi(96.0, 96.0); }
};

class CWindow : public QPlatformWindow
{
public:
  using QPlatformWindow::QPlatformWindow;
  void requestActivateWindow() override
  {
    QWindowSystemInterface::handleFocusWindowChanged(window());
  }
};

class CBackingStore : public QPlatformBackingStore
{
public:
  using QPlatformBackingStore::QPlatformBackingStore;
  QPaintDevice* paintDevice() override { return &m_image; }
  void flush(QWindow*, const QRegion&, const QPoint&) override {}
  void resize(const QSize& size, const QRegion&) override
  {
    if (m_image.size() != size)
      m_image = QImage(size, QImage::Format_ARGB32_Premultiplied);
  }

private:
  QImage m_image;
};

class COffscreenSurface : public QPlatformOffscreenSurface
{
public:
  using QPlatformOffscreenSurface::QPlatformOffscreenSurface;
  bool isValid() const override { return true; }
};

class CGLContext : public QPlatformOpenGLContext
{
public:
  CGLContext()
  {
    EGLConfig config = EGL_NO_CONFIG_KHR;
    EGLint configId = 0;
    if (eglQueryContext(g_host.display, g_host.context, EGL_CONFIG_ID, &configId) && configId != 0)
    {
      const EGLint attribs[] = {EGL_CONFIG_ID, configId, EGL_NONE};
      EGLint count = 0;
      if (!eglChooseConfig(g_host.display, attribs, &config, 1, &count) || count != 1)
        config = EGL_NO_CONFIG_KHR;
    }

    const EGLint attribs[] = {EGL_CONTEXT_MAJOR_VERSION, g_host.major, EGL_CONTEXT_MINOR_VERSION,
                              g_host.minor, EGL_NONE};
    m_context = eglCreateContext(g_host.display, config,
                                 g_host.share ? g_host.context : EGL_NO_CONTEXT, attribs);

    m_format.setRenderableType(QSurfaceFormat::OpenGLES);
    m_format.setVersion(g_host.major, g_host.minor);
    m_format.setRedBufferSize(8);
    m_format.setGreenBufferSize(8);
    m_format.setBlueBufferSize(8);
    m_format.setAlphaBufferSize(8);
  }

  ~CGLContext() override
  {
    if (m_context != EGL_NO_CONTEXT)
      eglDestroyContext(g_host.display, m_context);
  }

  QSurfaceFormat format() const override { return m_format; }
  void swapBuffers(QPlatformSurface*) override {}

  // Qt renders into framebuffer objects only, so the context is bound without a surface.
  bool makeCurrent(QPlatformSurface*) override
  {
    return eglMakeCurrent(g_host.display, EGL_NO_SURFACE, EGL_NO_SURFACE, m_context) == EGL_TRUE;
  }

  void doneCurrent() override
  {
    eglMakeCurrent(g_host.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  }

  QFunctionPointer getProcAddress(const char* procName) override
  {
    return eglGetProcAddress(procName);
  }

  bool isValid() const override { return m_context != EGL_NO_CONTEXT; }
  bool isSharing() const override { return g_host.share; }

private:
  EGLContext m_context{EGL_NO_CONTEXT};
  QSurfaceFormat m_format;
};

#ifdef QTUI_VULKAN
// Adopts the VkInstance the host hands to QVulkanInstance::setVkInstance(). Nothing is presented.
class CVulkanInstance : public QBasicPlatformVulkanInstance
{
public:
  explicit CVulkanInstance(QVulkanInstance* instance) : m_instance(instance)
  {
    loadVulkanLibrary(QStringLiteral("vulkan"), 1);
  }
  void createOrAdoptInstance() override { initInstance(m_instance, {}); }
  bool supportsPresent(VkPhysicalDevice, uint32_t, QWindow*) override { return false; }

private:
  QVulkanInstance* m_instance;
};
#endif

class CIntegration : public QPlatformIntegration
{
public:
  void initialize() override { QWindowSystemInterface::handleScreenAdded(new CScreen, true); }

  bool hasCapability(Capability cap) const override
  {
    switch (cap)
    {
      case OpenGL:
      case ThreadedPixmaps:
      case WindowActivation:
        return true;
      case ThreadedOpenGL:
        return false;
      default:
        return QPlatformIntegration::hasCapability(cap);
    }
  }

  QPlatformWindow* createPlatformWindow(QWindow* window) const override
  {
    return new CWindow(window);
  }

  QPlatformBackingStore* createPlatformBackingStore(QWindow* window) const override
  {
    return new CBackingStore(window);
  }

  QPlatformOpenGLContext* createPlatformOpenGLContext(QOpenGLContext*) const override
  {
    return new CGLContext;
  }

#ifdef QTUI_VULKAN
  QPlatformVulkanInstance* createPlatformVulkanInstance(QVulkanInstance* instance) const override
  {
    return new CVulkanInstance(instance);
  }
#endif

  QPlatformOffscreenSurface* createPlatformOffscreenSurface(
      QOffscreenSurface* surface) const override
  {
    return new COffscreenSurface(surface);
  }

  QAbstractEventDispatcher* createEventDispatcher() const override
  {
    return createUnixEventDispatcher();
  }

  QPlatformFontDatabase* fontDatabase() const override
  {
    if (!m_fontDatabase)
      m_fontDatabase.reset(new QGenericUnixFontDatabase);
    return m_fontDatabase.get();
  }

  // The fontconfig database asks both for desktop settings without checking for null.
  QPlatformServices* services() const override { return &m_services; }
  QPlatformNativeInterface* nativeInterface() const override { return &m_nativeInterface; }

private:
  mutable std::unique_ptr<QPlatformFontDatabase> m_fontDatabase;
  mutable QPlatformServices m_services;
  mutable QPlatformNativeInterface m_nativeInterface;
};

} // namespace

void KODI::QTUI::SetPlatformHost(
    void* eglDisplay, void* eglContext, int glesMajor, int glesMinor, bool share)
{
  g_host.display = static_cast<EGLDisplay>(eglDisplay);
  g_host.context = static_cast<EGLContext>(eglContext);
  g_host.major = glesMajor;
  g_host.minor = glesMinor;
  g_host.share = share;
}

class KodiQtUiPlatformPlugin : public QPlatformIntegrationPlugin
{
  Q_OBJECT
  Q_PLUGIN_METADATA(IID QPlatformIntegrationFactoryInterface_iid FILE "kodi.json")

public:
  QPlatformIntegration* create(const QString& key, const QStringList&) override
  {
    if (key.compare(QLatin1String(KODI::QTUI::PLATFORM_NAME), Qt::CaseInsensitive) == 0)
      return new CIntegration;
    return nullptr;
  }
};

#include "QtUiPlatform.moc"

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiHost.h"

#include "QtUiContext.h"
#include "QtUiPlatform.h"
#include "QtUiTexture.h"
#include "QtUiTypes.h"

#include <chrono>
#include <clocale>
#include <cstdio>
#include <map>

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <QtCore/QAnimationDriver>
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QUrl>
#include <QtCore/QtPlugin>
#include <QtGui/QFocusEvent>
#include <QtGui/QGuiApplication>
#include <QtGui/QKeyEvent>
#include <QtGui/QOffscreenSurface>
#include <QtGui/QMatrix4x4>
#include <QtGui/QOpenGLContext>
#include <QtGui/QOpenGLFunctions>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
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

double Ms(std::chrono::steady_clock::duration time)
{
  return std::chrono::duration<double, std::milli>(time).count();
}

// A texture of the output size that the window renders into.
GLuint CreateTarget(QQuickWindow& window, int width, int height)
{
  GLuint texture = 0;
  glGenTextures(1, &texture);
  glBindTexture(GL_TEXTURE_2D, texture);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, width, height);
  glBindTexture(GL_TEXTURE_2D, 0);
  window.setRenderTarget(QQuickRenderTarget::fromOpenGLTexture(texture, QSize(width, height)));
  return texture;
}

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

// Scales a window root from the skin's coordinates to the output, x and y independently.
class CScaleTransform : public QQuickTransform
{
public:
  CScaleTransform(QObject* parent, qreal sx, qreal sy) : QQuickTransform(parent), m_sx(sx), m_sy(sy)
  {
  }
  void applyTo(QMatrix4x4* matrix) const override { matrix->scale(m_sx, m_sy); }

private:
  qreal m_sx;
  qreal m_sy;
};

constexpr size_t TEXTURE_BUDGET = 256 * 1024 * 1024;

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

struct SWindow
{
  // Destroyed in this order: the root before the context its objects live in.
  std::unique_ptr<QQmlContext> context;
  std::unique_ptr<QQuickItem> root;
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

  SHostContext shared;
  std::unique_ptr<CTextureCache> textures;
  QStringList defaultImportPaths;
  QHash<QString, QQmlComponent*> components;
  QHash<QString, bool> hasWindow;
  std::map<int, SWindow> windows;
  std::vector<int> order;

  GLuint texture{0};
  int width{0};
  int height{0};
  bool sceneChanged{false};
  bool renderRequested{false};
  std::string error;

  bool Load(QQmlComponent& component);
  QQmlComponent* Component(const QString& name);
  void PlaceWindow(QQuickItem* root);
  void ApplyOrder();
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
  m_impl->windows.clear();
  m_impl->root.reset();
  // Textures go while the scene graph that made them still exists.
  m_impl->shared.textures = nullptr;
  m_impl->textures.reset();
  m_impl->renderControl->invalidate();
  qDeleteAll(m_impl->components);
  m_impl->components.clear();
  m_impl->engine.reset();
  SetHostContext(nullptr);
  m_impl->window.reset();
  m_impl->renderControl.reset();
  if (m_impl->texture != 0)
    glDeleteTextures(1, &m_impl->texture);
  m_impl->context->doneCurrent();
}

bool CQtUiHost::Initialize(
    void* eglDisplay, void* eglContext, int width, int height, IBackend* backend)
{
  Impl& d = *m_impl;
  if (HostContext())
  {
    d.error = "only one host can exist";
    return false;
  }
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

  d.texture = CreateTarget(*d.window, width, height);

  QObject::connect(d.renderControl.get(), &QQuickRenderControl::sceneChanged, d.window.get(),
                   [&d] { d.sceneChanged = true; });
  QObject::connect(d.renderControl.get(), &QQuickRenderControl::renderRequested, d.window.get(),
                   [&d] { d.renderRequested = true; });

  d.shared.backend = backend;
  d.textures = std::make_unique<CTextureCache>(backend, TEXTURE_BUDGET);
  d.shared.textures = d.textures.get();
  SetHostContext(&d.shared);
  RegisterQmlTypes();

  d.engine = std::make_unique<QQmlEngine>();
  d.defaultImportPaths = d.engine->importPathList();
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

void CQtUiHost::SetSkinDir(const std::string& dir)
{
  Impl& d = *m_impl;
  d.shared.skinDir = QString::fromStdString(dir);
  d.hasWindow.clear();
  qDeleteAll(d.components);
  d.components.clear();
  ResetQmlSingleton();
  if (!d.engine)
    return;

  d.engine->clearComponentCache();
  d.engine->setImportPathList(QStringList{d.shared.skinDir} + d.defaultImportPaths);

  const QDir fonts(QDir(d.shared.skinDir).filePath(QStringLiteral("fonts")));
  const QStringList files = fonts.entryList(
      {QStringLiteral("*.ttf"), QStringLiteral("*.otf"), QStringLiteral("*.ttc")}, QDir::Files);
  for (const QString& file : files)
    LoadSkinFont(d.shared, file);
}

bool CQtUiHost::HasWindow(const std::string& name) const
{
  Impl& d = *m_impl;
  if (d.shared.skinDir.isEmpty())
    return false;
  const QString qname = QString::fromStdString(name);
  auto it = d.hasWindow.constFind(qname);
  if (it == d.hasWindow.constEnd())
    it = d.hasWindow.insert(qname,
                            QFileInfo::exists(QDir(d.shared.skinDir).filePath(qname + ".qml")));
  return *it;
}

QQmlComponent* CQtUiHost::Impl::Component(const QString& name)
{
  if (QQmlComponent* component = components.value(name))
    return component;

  const QUrl url = QUrl::fromLocalFile(QDir(shared.skinDir).filePath(name + ".qml"));
  auto* component = new QQmlComponent(engine.get(), url, QQmlComponent::PreferSynchronous);
  if (component->isError())
  {
    error = component->errorString().trimmed().toStdString();
    delete component;
    return nullptr;
  }
  components.insert(name, component);
  return component;
}

void CQtUiHost::Impl::PlaceWindow(QQuickItem* item)
{
  const int skinWidth = item->property("skinWidth").toInt();
  const int skinHeight = item->property("skinHeight").toInt();
  const qreal w = skinWidth > 0 ? skinWidth : width;
  const qreal h = skinHeight > 0 ? skinHeight : height;
  if (item->width() <= 0)
    item->setWidth(w);
  if (item->height() <= 0)
    item->setHeight(h);
  item->setPosition(QPointF(0, 0));
  if (w != width || h != height)
    (new CScaleTransform(item, width / w, height / h))->appendToItem(item);
  item->setParentItem(window->contentItem());
}

void CQtUiHost::Impl::ApplyOrder()
{
  for (auto& [id, w] : windows)
  {
    auto it = std::find(order.begin(), order.end(), id);
    // Windows not in the order go on top, in the order they were opened.
    w.root->setZ(it != order.end() ? static_cast<qreal>(it - order.begin())
                                   : static_cast<qreal>(order.size()));
  }
}

bool CQtUiHost::Resize(int width, int height)
{
  Impl& d = *m_impl;
  if (!d.context || (width == d.width && height == d.height))
    return false;

  CHostCurrent host;
  if (!d.context->makeCurrent(d.surface.get()))
    return false;
  const GLuint old = d.texture;
  d.width = width;
  d.height = height;
  d.window->setGeometry(0, 0, width, height);
  d.texture = CreateTarget(*d.window, width, height);
  glDeleteTextures(1, &old);
  d.sceneChanged = true;
  return true;
}

bool CQtUiHost::OpenWindow(int windowId, const std::string& name)
{
  Impl& d = *m_impl;
  d.error.clear();
  if (!d.engine)
  {
    d.error = "the host is not initialized";
    return false;
  }

  auto existing = d.windows.find(windowId);
  if (existing != d.windows.end())
  {
    existing->second.root->setProperty("open", true);
    return true;
  }

  const bool stats = PollStatsEnabled();
  const auto start = std::chrono::steady_clock::now();
  QQmlComponent* component = d.Component(QString::fromStdString(name));
  if (!component)
    return false;
  const auto compiled = std::chrono::steady_clock::now();

  SWindow w;
  w.context = std::make_unique<QQmlContext>(d.engine->rootContext());
  w.context->setContextProperty(QStringLiteral("kodiWindowId"), windowId);
  QObject* object = component->create(w.context.get());
  if (stats)
    fprintf(stderr, "QtUi open %s: component %.1f ms, create %.1f ms\n", name.c_str(),
            Ms(compiled - start), Ms(std::chrono::steady_clock::now() - compiled));
  auto* item = qobject_cast<QQuickItem*>(object);
  if (!item)
  {
    delete object;
    d.error = component->isError() ? component->errorString().trimmed().toStdString()
                                   : name + ".qml: the root is not an Item";
    return false;
  }
  w.root.reset(item);
  d.PlaceWindow(item);
  item->setProperty("open", true);
  d.windows.emplace(windowId, std::move(w));
  d.ApplyOrder();
  d.sceneChanged = true;
  return true;
}

void CQtUiHost::CloseWindow(int windowId)
{
  auto it = m_impl->windows.find(windowId);
  if (it != m_impl->windows.end())
    it->second.root->setProperty("open", false);
}

void CQtUiHost::DestroyWindow(int windowId)
{
  if (m_impl->windows.erase(windowId) > 0)
    m_impl->sceneChanged = true;
}

void CQtUiHost::DestroyAllWindows()
{
  m_impl->windows.clear();
  m_impl->sceneChanged = true;
}

void CQtUiHost::SetWindowOrder(const std::vector<int>& windowIds)
{
  m_impl->order = windowIds;
  m_impl->ApplyOrder();
}

bool CQtUiHost::SetRootProperty(const std::string& name, bool value)
{
  return m_impl->root && m_impl->root->setProperty(name.c_str(), value);
}

bool CQtUiHost::Frame(int64_t nowMs)
{
  Impl& d = *m_impl;

  const bool stats = PollStatsEnabled();
  const auto start = stats ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
  d.driver->SetTime(nowMs);
  if (d.driver->isRunning())
    d.driver->advance();
  QCoreApplication::sendPostedEvents();
  QCoreApplication::processEvents();
  if (stats)
    RecordEventTime(std::chrono::steady_clock::now() - start);
  if (d.shared.backend)
    d.shared.registry.PollAll(*d.shared.backend, nowMs);

  if (!d.sceneChanged && !d.renderRequested)
    return false;

  CHostCurrent host;
  if (!d.context->makeCurrent(d.surface.get()))
    return false;

  d.sceneChanged = false;
  d.renderRequested = false;
  const auto polled = stats ? std::chrono::steady_clock::now() : start;
  d.renderControl->polishItems();
  const auto polished = stats ? std::chrono::steady_clock::now() : start;
  d.renderControl->beginFrame();
  d.renderControl->sync();
  const auto synced = stats ? std::chrono::steady_clock::now() : start;
  d.renderControl->render();
  d.renderControl->endFrame();
  d.textures->Collect();
  // The host samples the texture from its own context.
  glFlush();
  if (stats)
  {
    const auto end = std::chrono::steady_clock::now();
    const auto [uploads, bytes] = d.textures->TakeUploads();
    if (end - start > std::chrono::milliseconds(8) || uploads > 0)
      fprintf(stderr,
              "QtUi frame %.1f ms: events+poll %.1f, polish %.1f, sync %.1f (%d uploads, %zu KiB), "
              "render %.1f\n",
              Ms(end - start), Ms(polled - start), Ms(polished - polled), Ms(synced - polished),
              uploads, bytes / 1024, Ms(end - synced));
  }
  return true;
}

bool CQtUiHost::IsAnimating() const
{
  return m_impl->driver && m_impl->driver->isRunning();
}

bool CQtUiHost::IsLoading() const
{
  return m_impl->textures && m_impl->textures->IsLoading();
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

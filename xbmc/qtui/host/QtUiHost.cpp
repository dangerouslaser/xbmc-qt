/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiHost.h"

#include "QtUiContext.h"
#include "QtUiNative.h"
#include "QtUiPlatform.h"
#include "QtUiState.h"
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
#include <QtQml/QQmlIncubationController>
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

// Asynchronous Loaders and the delegates views create ahead get this much of each frame.
constexpr int INCUBATION_MS = 3;

class CIncubationController : public QQmlIncubationController
{
public:
  bool Incubate()
  {
    if (incubatingObjectCount() == 0)
      return false;
    incubateFor(INCUBATION_MS);
    return true;
  }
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

struct SWindow
{
  // Destroyed in this order: the root before the context its objects live in.
  std::unique_ptr<QQmlContext> context;
  std::unique_ptr<QQuickItem> root;
  bool native{false};
  QQuickTransform* scale{nullptr};
};

enum class WindowKind
{
  None,
  Converted,
  Native,
};

// Native windows are written for a scene this tall.
constexpr qreal NATIVE_HEIGHT = 1080;

int QtKey(NavKey key)
{
  switch (key)
  {
    case NavKey::Left:
      return Qt::Key_Left;
    case NavKey::Right:
      return Qt::Key_Right;
    case NavKey::Up:
      return Qt::Key_Up;
    case NavKey::Down:
      return Qt::Key_Down;
    case NavKey::Select:
      return Qt::Key_Return;
    case NavKey::Back:
      return Qt::Key_Back;
    case NavKey::ContextMenu:
      return Qt::Key_Menu;
    case NavKey::Info:
      return Qt::Key_Info;
    case NavKey::PageUp:
      return Qt::Key_PageUp;
    case NavKey::PageDown:
      return Qt::Key_PageDown;
    case NavKey::Home:
      return Qt::Key_Home;
    case NavKey::End:
      return Qt::Key_End;
    case NavKey::Play:
      return Qt::Key_MediaPlay;
    case NavKey::Pause:
      return Qt::Key_MediaPause;
    case NavKey::PlayPause:
      return Qt::Key_MediaTogglePlayPause;
    case NavKey::Stop:
      return Qt::Key_MediaStop;
    case NavKey::Next:
      return Qt::Key_MediaNext;
    case NavKey::Previous:
      return Qt::Key_MediaPrevious;
    case NavKey::FastForward:
      return Qt::Key_AudioForward;
    case NavKey::Rewind:
      return Qt::Key_AudioRewind;
    case NavKey::None:
      break;
  }
  return 0;
}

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
  CIncubationController incubation;
  std::unique_ptr<QQuickItem> root;

  SHostContext shared;
  std::unique_ptr<CStateHub> state;
  std::unique_ptr<CTextureCache> textures;
  QStringList defaultImportPaths;
  QHash<QString, QQmlComponent*> components;
  QHash<QString, WindowKind> windowKinds;
  std::map<int, SWindow> windows;
  std::vector<int> order;
  int inputWindow{0};
  bool focusIn{false};
  bool nativeEnabled{true};

  GLuint texture{0};
  int width{0};
  int height{0};
  double dpr{1.0};
  bool sceneChanged{false};
  bool renderRequested{false};
  std::string error;

  bool Load(QQmlComponent& component);
  WindowKind Kind(const QString& name);
  QString WindowFile(const QString& name, WindowKind kind) const;
  QQmlComponent* Component(const QString& name);
  QSize Logical() const;
  void ApplySize();
  void PlaceWindow(SWindow& w);
  void ApplyOrder();
  void ApplyFocus();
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
  m_impl->shared.state = nullptr;
  m_impl->state.reset();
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
  d.state = std::make_unique<CStateHub>(backend);
  d.shared.state = d.state.get();
  SetHostContext(&d.shared);
  RegisterQmlTypes();

  d.engine = std::make_unique<QQmlEngine>();
  d.engine->addImageProvider(QStringLiteral("kodi"), new CKodiImageProvider(backend));
  d.engine->setIncubationController(&d.incubation);
  d.defaultImportPaths = d.engine->importPathList();
  if (d.dpr != 1.0)
    d.ApplySize();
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
  root->setSize(Logical());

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
  d.windowKinds.clear();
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

WindowKind CQtUiHost::Impl::Kind(const QString& name)
{
  if (shared.skinDir.isEmpty())
    return WindowKind::None;
  auto it = windowKinds.constFind(name);
  if (it == windowKinds.constEnd())
  {
    WindowKind kind = WindowKind::None;
    if (nativeEnabled && QFileInfo::exists(WindowFile(name, WindowKind::Native)))
      kind = WindowKind::Native;
    else if (QFileInfo::exists(WindowFile(name, WindowKind::Converted)))
      kind = WindowKind::Converted;
    it = windowKinds.insert(name, kind);
  }
  return *it;
}

QString CQtUiHost::Impl::WindowFile(const QString& name, WindowKind kind) const
{
  const QString file = name + QStringLiteral(".qml");
  const QDir dir(shared.skinDir);
  return dir.filePath(kind == WindowKind::Native ? QStringLiteral("native/") + file : file);
}

bool CQtUiHost::HasWindow(const std::string& name) const
{
  return m_impl->Kind(QString::fromStdString(name)) != WindowKind::None;
}

bool CQtUiHost::IsNativeWindow(const std::string& name) const
{
  return m_impl->Kind(QString::fromStdString(name)) == WindowKind::Native;
}

void CQtUiHost::SetNativeWindowsEnabled(bool enabled)
{
  Impl& d = *m_impl;
  if (d.nativeEnabled == enabled)
    return;
  d.nativeEnabled = enabled;
  d.windowKinds.clear();
  // a name's component is of the kind it was compiled as
  qDeleteAll(d.components);
  d.components.clear();
}

QQmlComponent* CQtUiHost::Impl::Component(const QString& name)
{
  if (QQmlComponent* component = components.value(name))
    return component;

  const QUrl url = QUrl::fromLocalFile(WindowFile(name, Kind(name)));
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

QSize CQtUiHost::Impl::Logical() const
{
  return QSize(qRound(width / dpr), qRound(height / dpr));
}

void CQtUiHost::Impl::ApplySize()
{
  const QSize logical = Logical();
  window->setGeometry(0, 0, logical.width(), logical.height());
  QQuickRenderTarget target = QQuickRenderTarget::fromOpenGLTexture(texture, QSize(width, height));
  target.setDevicePixelRatio(dpr);
  window->setRenderTarget(target);
  if (root)
    root->setSize(logical);
  for (auto& [id, w] : windows)
    PlaceWindow(w);
  sceneChanged = true;
}

void CQtUiHost::Impl::PlaceWindow(SWindow& w)
{
  QQuickItem* item = w.root.get();
  const QSize logical = Logical();
  qreal w0 = logical.width();
  qreal h0 = logical.height();
  if (w.native)
  {
    h0 = NATIVE_HEIGHT;
    w0 = logical.width() * NATIVE_HEIGHT / logical.height();
    item->setSize(QSizeF(w0, h0));
  }
  else
  {
    const int skinWidth = item->property("skinWidth").toInt();
    const int skinHeight = item->property("skinHeight").toInt();
    if (skinWidth > 0)
      w0 = skinWidth;
    if (skinHeight > 0)
      h0 = skinHeight;
    if (item->width() <= 0)
      item->setWidth(w0);
    if (item->height() <= 0)
      item->setHeight(h0);
  }
  item->setPosition(QPointF(0, 0));
  delete w.scale;
  w.scale = nullptr;
  if (w0 != logical.width() || h0 != logical.height())
  {
    w.scale = new CScaleTransform(item, logical.width() / w0, logical.height() / h0);
    w.scale->appendToItem(item);
  }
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
  d.texture = CreateTarget(*d.window, width, height);
  glDeleteTextures(1, &old);
  d.ApplySize();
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
    if (existing->second.native)
      SetInputWindow(windowId);
    return true;
  }

  const bool stats = PollStatsEnabled();
  const auto start = std::chrono::steady_clock::now();
  QQmlComponent* component = d.Component(QString::fromStdString(name));
  if (!component)
    return false;
  const auto compiled = std::chrono::steady_clock::now();

  // the window's objects start from the current state
  d.state->Update();

  SWindow w;
  w.native = d.Kind(QString::fromStdString(name)) == WindowKind::Native;
  w.context = std::make_unique<QQmlContext>(d.engine->rootContext());
  w.context->setContextProperty(QStringLiteral("kodiWindowId"), windowId);
  w.context->setContextProperty(QStringLiteral("kodiNative"), w.native);
  QObject* object = component->beginCreate(w.context.get());
  auto* item = qobject_cast<QQuickItem*>(object);
  // In the scene before completion, so that images loading then see its device pixel ratio.
  if (item)
    item->setParentItem(d.window->contentItem());
  if (object)
    component->completeCreate();
  if (stats)
    fprintf(stderr, "QtUi open %s: component %.1f ms, create %.1f ms\n", name.c_str(),
            Ms(compiled - start), Ms(std::chrono::steady_clock::now() - compiled));
  if (!item)
  {
    delete object;
    d.error = component->isError() ? component->errorString().trimmed().toStdString()
                                   : name + ".qml: the root is not an Item";
    return false;
  }
  w.root.reset(item);
  d.PlaceWindow(w);
  item->setProperty("open", true);
  const bool native = w.native;
  d.windows.emplace(windowId, std::move(w));
  d.ApplyOrder();
  if (native)
    SetInputWindow(windowId);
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
  if (d.state)
    d.state->Update(nowMs);
  QCoreApplication::sendPostedEvents();
  QCoreApplication::processEvents();
  // Outside an event loop, objects whose deletion is deferred (delegates a
  // view lets go of, among others) are only deleted when asked for.
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  if (stats)
    RecordEventTime(std::chrono::steady_clock::now() - start);
  if (d.shared.backend)
    d.shared.registry.PollAll(*d.shared.backend, nowMs, d.state ? d.state->Revision() : 0);
  d.incubation.Incubate();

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
  return (m_impl->driver && m_impl->driver->isRunning()) ||
         m_impl->incubation.incubatingObjectCount() > 0;
}

bool CQtUiHost::IsLoading() const
{
  return (m_impl->textures && m_impl->textures->IsLoading()) || PendingImages() > 0;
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

bool CQtUiHost::IsWindowBusy(int windowId) const
{
  auto it = m_impl->windows.find(windowId);
  return it != m_impl->windows.end() && it->second.root->property("busy").toBool();
}

void CQtUiHost::Impl::ApplyFocus()
{
  SetInputWindowId(inputWindow);
  if (!window)
    return;
  if (!focusIn)
  {
    QFocusEvent focus(QEvent::FocusIn);
    QCoreApplication::sendEvent(window.get(), &focus);
    focusIn = true;
  }
  auto it = windows.find(inputWindow);
  QQuickItem* target = it != windows.end() && it->second.native ? it->second.root.get() : nullptr;
  for (auto& [id, w] : windows)
  {
    if (w.native && w.root.get() != target && w.root->hasFocus())
      w.root->setFocus(false);
  }
  if (target && !target->hasActiveFocus())
    target->forceActiveFocus();
}

void CQtUiHost::SetInputWindow(int windowId)
{
  m_impl->inputWindow = windowId;
  m_impl->ApplyFocus();
}

bool CQtUiHost::SendAction(NavKey key, int id, const std::string& name, bool repeat)
{
  Impl& d = *m_impl;
  if (!d.window)
    return false;
  if (key == NavKey::None)
  {
    CKodiNative* kodi = CKodiNative::Instance();
    return kodi && kodi->TriggerAction(id, QString::fromStdString(name));
  }
  // Without a focused item Qt reports a key event accepted that nobody saw.
  if (!d.window->activeFocusItem())
    return false;
  const int qtKey = QtKey(key);
  QKeyEvent press(QEvent::KeyPress, qtKey, Qt::NoModifier, QString(), repeat);
  QCoreApplication::sendEvent(d.window.get(), &press);
  QKeyEvent release(QEvent::KeyRelease, qtKey, Qt::NoModifier, QString(), repeat);
  QCoreApplication::sendEvent(d.window.get(), &release);
  return press.isAccepted();
}

void CQtUiHost::SetDevicePixelRatio(double ratio)
{
  Impl& d = *m_impl;
  if (ratio <= 0 || ratio == d.dpr)
    return;
  d.dpr = ratio;
  if (d.window)
    d.ApplySize();
}

const std::string& CQtUiHost::GetError() const
{
  return m_impl->error;
}

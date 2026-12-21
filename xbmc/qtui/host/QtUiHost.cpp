/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiHost.h"

#include "QtUiBufferPool.h"
#include "QtUiContext.h"
#include "QtUiDmabuf.h"
#include "QtUiEglCurrent.h"
#include "QtUiLog.h"
#include "QtUiNative.h"
#include "QtUiPlatform.h"
#include "QtUiRenderer.h"
#include "QtUiServedBackend.h"
#include "QtUiState.h"
#include "QtUiSubtitles.h"
#include "QtUiTexture.h"
#include "QtUiThread.h"
#include "QtUiTypes.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

#include <unistd.h>

#include <QtCore/QAbstractEventDispatcher>
#include <QtCore/QAnimationDriver>
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QSocketNotifier>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtCore/QtPlugin>
#include <QtCore/private/qhooks_p.h>
#include <QtGui/QFocusEvent>
#include <QtGui/QGuiApplication>
#include <QtGui/QKeyEvent>
#include <QtGui/QMatrix4x4>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlIncubationController>
#include <QtQml/QQmlIncubator>
#include <QtQml/private/qv4engine_p.h>
#include <QtQml/private/qv4mm_p.h>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickRenderControl>
#include <QtQuick/QQuickWindow>
#include <QtQuick/private/qquickitem_p.h>
#include <QtQuick/private/qquickpixmap_p.h>
#include <QtQuick/private/qquickwindow_p.h>

Q_IMPORT_PLUGIN(KodiQtUiPlatformPlugin)

using namespace KODI::QTUI;

namespace
{

double Ms(std::chrono::steady_clock::duration time)
{
  return std::chrono::duration<double, std::milli>(time).count();
}

int64_t SteadyNs();

// Steps Qt's animations with the host's frame clock instead of a timer. The clock never goes back:
// a step back (from a page's time to Kodi's frame time) is left out. While pages are presented it
// also follows the wall clock past the last page, since Qt reads it between pages: when it starts
// the driver and when a running Timer is left alone.
class CAnimationDriver : public QAnimationDriver
{
public:
  void SetTime(qint64 nowMs)
  {
    m_now += std::max<qint64>(nowMs - m_set, 0);
    m_set = nowMs;
  }
  //! \p offsetMs: from the steady clock to the times given to SetTime(); none to not follow it.
  void FollowWall(std::optional<qint64> offsetMs) { m_wallOffsetMs = offsetMs; }
  qint64 elapsed() const override { return Now() - m_start; }
  void start() override
  {
    m_start = Now();
    QAnimationDriver::start();
  }

private:
  qint64 Now() const
  {
    if (!m_wallOffsetMs)
      return m_now;
    return m_now + std::max<qint64>(SteadyNs() / 1000000 + *m_wallOffsetMs - m_set, 0);
  }

  qint64 m_now{0};
  qint64 m_set{0};
  qint64 m_start{0};
  std::optional<qint64> m_wallOffsetMs;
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

// Kodi's full-screen video window, whose root the subtitles go in.
constexpr int WINDOW_FULLSCREEN_VIDEO = 12005;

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

// A window's root made over frames, hidden.
class CPreparedRoot : public QQmlIncubator
{
public:
  explicit CPreparedRoot(QQuickItem* parent) : QQmlIncubator(Asynchronous), m_parent(parent) {}

protected:
  void setInitialState(QObject* object) override
  {
    // in the scene before completion, as OpenWindow() puts it
    if (auto* item = qobject_cast<QQuickItem*>(object))
    {
      item->setVisible(false);
      item->setParentItem(m_parent);
    }
  }

private:
  QQuickItem* m_parent;
};

struct SWindow
{
  // Destroyed in this order: the root before the context its objects live in.
  std::unique_ptr<QQmlContext> context;
  std::unique_ptr<QQuickItem> root;
  bool native{false};
  QString name;
  QQuickTransform* scale{nullptr};
};

enum class WindowKind
{
  None,
  Converted,
  Native,
};

int64_t SteadyNs()
{
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

QObject* g_created{nullptr};

/*!
 * \brief Make Qt's pixmap cache, before any image is loaded, and return it. It is a
 * function-local static, made by its first use and destroyed by the exit handlers of the
 * process's first thread: a threaded host stops its expiry timer before Qt's thread ends.
 */
QObject* MakePixmapCache()
{
  const quintptr hook = qtHookData[QHooks::AddQObject];
  qtHookData[QHooks::AddQObject] = reinterpret_cast<quintptr>(+[](QObject* object) {
    if (!g_created)
      g_created = object;
  });
  QQuickPixmap::purgeCache();
  qtHookData[QHooks::AddQObject] = hook;
  return std::exchange(g_created, nullptr);
}

#ifdef HAVE_DEBUG_TOOLS
//! QTUI_FRAME_SPLIT: the phases of every drawn frame, to stderr.
bool SplitEnabled()
{
  static const bool split = std::getenv("QTUI_FRAME_SPLIT") != nullptr;
  return split;
}
#endif

struct SFrameTimes
{
#ifdef HAVE_DEBUG_TOOLS
  bool stats{false};
  bool split{false};
#else
  static constexpr bool stats{false};
  static constexpr bool split{false};
#endif
  std::chrono::steady_clock::time_point start;
  std::chrono::steady_clock::time_point events;
  std::chrono::steady_clock::time_point polled;
};

// Native windows are written for a scene this tall.
constexpr qreal NATIVE_HEIGHT = 1080;

// After a failed device reset, the next attempt is this much later on the host's clock.
constexpr int64_t DEVICE_RETRY_MS = 1000;

// A first page after a still scene: one drawn for a presentation more than STILL_NS after the
// last page shown. By then the GPU has clocked down and draws the page slower than pages in an
// animation do, so such pages are aimed by the GPU times of the last FIRST_COSTS of them (the
// second longest, plus COMMIT_NS), at most FIRST_LEAD_MAX refreshes ahead; until MIN_MEASURED are
// measured, at the next presentation PAGE_LEAD_NS or more away (measured at 4K on the AMD box).
// The pages after one are aimed no earlier than their expected end on the GPU, from the times of
// the last PAGE_COSTS of them since it.
constexpr int64_t STILL_NS = 100'000'000;
constexpr int64_t PAGE_LEAD_NS = 9'000'000;
constexpr size_t FIRST_COSTS = 8;
constexpr size_t MIN_MEASURED = 3;
constexpr size_t PAGE_COSTS = 3;
constexpr int64_t COMMIT_NS = 1'000'000;
constexpr int FIRST_LEAD_MAX = 3;
constexpr size_t MAX_DRAWING = 8;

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

// The JS heap is collected while the host is still: STILL_GC_NS after anything was drawn,
// animated or made ahead, once it has grown by GC_GROWTH_PERCENT since the last sweep. A cycle's
// steps wait while anything waits for the Qt thread, at most GC_HOLD_NS.
constexpr int64_t STILL_GC_NS = 500'000'000;
constexpr size_t GC_GROWTH_PERCENT = 25;
constexpr int64_t GC_HOLD_NS = 1'000'000'000;

//! Holds the calls queued to the object it filters, for its owner to make when it chooses.
struct SHeldCalls : QObject
{
  explicit SHeldCalls(std::function<void()> held) : held(std::move(held)) {}
  bool eventFilter(QObject*, QEvent* event) override
  {
    return event->type() == QEvent::MetaCall && (held(), true);
  }
  std::function<void()> held;
};

} // namespace

struct CQtUiHost::Impl
{
  int argc{1};
  char arg0[5]{"kodi"};
  char* argv[2]{arg0, nullptr};

  std::unique_ptr<QGuiApplication> app;
  std::unique_ptr<CAnimationDriver> driver;
  std::unique_ptr<IRenderer> renderer;
  std::shared_ptr<CBufferPool> buffers;
  VulkanInfo vulkanInfo;
  bool deviceMissing{false};
  int64_t deviceRetryMs{0};
  // When images were last admitted: once a frame, however often it is drawn.
  int64_t admittedMs{-1};
  std::unique_ptr<QQuickRenderControl> renderControl;
  std::unique_ptr<QQuickWindow> window;
  std::unique_ptr<QQmlEngine> engine;
  std::unique_ptr<SHeldCalls> gcHeld; //!< the engine's collection steps: CollectGarbage()
  bool gcStepOwed{false};
  int64_t gcOwedNs{0}; //!< since when a step is held
  int64_t busyNs{0}; //!< when the scene last changed, animated or a window was made ahead
  int64_t gcWakeNs{0};
#ifdef HAVE_DEBUG_TOOLS
  std::atomic<int> gcStarted{0};
#endif
  CIncubationController incubation;
  std::unique_ptr<QQuickItem> root;

  SHostContext shared;
  std::unique_ptr<CStateHub> state;
  std::unique_ptr<CTextureCache> textures;
  QStringList defaultImportPaths;
  QHash<QString, QQmlComponent*> components;
  QHash<QString, WindowKind> windowKinds;
  std::map<int, SWindow> windows;
  std::map<int, SWindow> kept; //!< closed native windows kept alive, hidden
  struct SVideoArea
  {
    CVideoArea* item;
    QRectF rect; //!< in screen pixels
  };
  std::map<int, SVideoArea> videoAreas; //!< by window, as last given to Kodi
  std::unique_ptr<CSubtitleItem> subtitles; //!< made for the first subtitles
  struct SPreparing
  {
    int windowId;
    QString name;
    QQmlComponent* component;
    std::unique_ptr<QQmlContext> context;
    std::unique_ptr<CPreparedRoot> incubator;
  };
  std::optional<SPreparing> preparing;
  std::vector<int> order;
  int inputWindow{0};
  bool focusIn{false};
  bool nativeEnabled{true};
  QString nativeDir;

  int width{0};
  int height{0};
  // the main thread's copies, taken while it waits for the Qt thread
  int knownWidth{-1};
  int knownHeight{-1};
  std::vector<int> busyAtFrame; //!< the windows busy when the last Frame() ended
  double dpr{1.0};
  bool sceneChanged{false};
  bool renderRequested{false};
  //! A page asked for by the host (a resize, a window opened or gone), whatever changed.
  bool pageWanted{false};
  std::string error;

  bool threaded{false};
  //! Threaded OpenGL ES: one buffer shown, one being committed, one queued, one drawn.
  VulkanOptions bufferOptions{.bufferCount = 4};
  CQtUiThread* thread{nullptr};
  QObject* pixmapCache{nullptr};
  int64_t lastMs{0}; //!< the last Frame()'s time
  IPagePresenter* presenter{nullptr};
  std::unique_ptr<QTimer> presentation;
  std::function<void()> earlyWork;
  int64_t presentOffsetMs{0}; //!< from presentation times to animation times
  int64_t pageMs{0}; //!< the last page's animation time
  int64_t pageTargetNs{0}; //!< the presentation the last page was drawn for
  std::atomic<int> untaken{0}; //!< published pages the presenter has not taken
  std::mutex undecidedLock;
  std::deque<int64_t> undecided; //!< the presentations of the pages not shown or dropped yet
  int64_t lastShownNs{0}; //!< when the last page shown went on screen
  int64_t firstTargetNs{0}; //!< the presentation of the undecided first page after a still scene
  size_t firstLead{0}; //!< its PresentInfo::firstAfterStill row
  std::optional<size_t> lateFirstLead; //!< the row of a first page shown late, until the next
  decltype(PresentInfo::firstAfterStill) firstAfterStill{};
  //! Render-done fences of the last two pages published, the older first.
  int pageFences[2]{-1, -1};
  struct SDrawing
  {
    int fence; //!< render-done
    int64_t startNs;
    int64_t publishedNs;
    bool first; //!< after a still scene
  };
  std::deque<SDrawing> drawing; //!< pages published whose GPU time is not measured yet, in order
  int64_t lastDrawnNs{0}; //!< when the GPU finished the last page measured
  int64_t expectedEndNs{0}; //!< when the GPU is expected to finish the last page published
  std::deque<int64_t> firstCosts; //!< GPU times of first pages after a still scene, the last first
  std::deque<int64_t> pageCosts; //!< GPU times of the pages after the last first page
  std::atomic<int64_t> firstLeadEstimateNs{0}; //!< PresentInfo::firstLeadNs
  std::atomic<int> firstMeasured{0};
  std::unique_ptr<QSocketNotifier> gpuWait;
  std::atomic<bool> pagesSinceFrame{false};
  std::atomic<uint64_t> published{0};
  std::atomic<uint64_t> shown{0};
  std::atomic<uint64_t> late{0};
  std::atomic<uint64_t> dropped{0};
  std::atomic<uint64_t> refused{0};
  std::atomic<uint64_t> settling{0};
  std::atomic<uint64_t> syncedWithoutPage{0};
  bool ChangesShown() const;
  void FollowSubtitles();
  const QQuickItem* WindowRoot(const QQuickItem* item) const;

  //! The presentation the last page published will be shown at, at the earliest.
  int64_t LastPageShownNs(int64_t periodNs);

  bool Start(std::unique_ptr<IRenderer> r, int w, int h, IBackend* backend);
  void Stop();
  //! After a failed Start(): what it made goes, but for Qt's application object.
  void Unwind();
  //! Threaded and not on Qt's thread: methods have to run there.
  bool Away() const { return thread && !thread->OnThread(); }
  template<typename F>
  auto OnQt(F&& work)
  {
    using Result = std::invoke_result_t<F>;
    if constexpr (std::is_void_v<Result>)
      thread->Call(work);
    else
    {
      Result result{};
      thread->Call([&] { result = work(); });
      return result;
    }
  }
  void Advance(int64_t nowMs);
  void Update(int64_t nowMs, SFrameTimes& t);
  bool Draw(int64_t nowMs, SFrameTimes& t);
  void Present();
  bool GpuCaughtUp();
  //! The GPU times of the pages it has finished, in the order drawn.
  void MeasureGpu();
  //! A first page's lead: from firstCosts, or PAGE_LEAD_NS while too few are measured.
  int64_t FirstLeadNs(int64_t periodNs) const;
  //! The expected GPU time of a page after a first one; 0 if nothing is known.
  int64_t PageCostNs() const;
  bool SceneEmpty() const;
  void EndPresenting();
  void RecoverDevice(int64_t nowMs);
  //! \p busy: the scene changes, animates or a window is made ahead; \p waited: a call waits.
  void CollectGarbage(bool busy, bool waited);
  bool Load(QQmlComponent& component);
  WindowKind Kind(const QString& name);
  QString WindowFile(const QString& name, WindowKind kind) const;
  QQmlComponent* Component(const QString& name, WindowKind kind);
  /*!
   * \brief Carry PrepareWindow() on: create once compiled, and keep the root once made.
   * \param now complete it at once, or give up on it if it is still being compiled
   */
  void Prepare(bool now);
  QSize Logical() const;
  void ApplySize();
  void PlaceWindow(SWindow& w);
  void ApplyOrder();
  void ApplyFocus();
  //! Gives Kodi each window's video area that changed since the last time.
  void ReportVideoAreas();
};

CQtUiHost::CQtUiHost() : m_impl(std::make_unique<Impl>())
{
}

CQtUiHost::~CQtUiHost()
{
  if (!m_thread)
  {
    m_impl->Stop();
    return;
  }
  // Everything of Qt's goes on its thread.
  m_thread->Call([this] {
    m_impl->Stop();
    m_impl.reset();
  });
  m_thread.reset();
}

void CQtUiHost::Impl::Stop()
{
  if (presenter)
    EndPresenting();
  for (const auto& [windowId, area] : videoAreas)
  {
    if (shared.backend)
      shared.backend->SetVideoArea(windowId, 0, 0, 0, 0);
  }
  videoAreas.clear();
  if (!renderControl)
    return;

  auto bound = renderer->Bind();
  subtitles.reset();
  windows.clear();
  preparing.reset();
  kept.clear();
  root.reset();
  // Textures go while the scene graph that made them still exists.
  shared.textures = nullptr;
  textures.reset();
  renderControl->invalidate();
  qDeleteAll(components);
  components.clear();
  shared.engine = nullptr;
  engine.reset();
  shared.state = nullptr;
  state.reset();
  SetHostContext(nullptr);
  window.reset();
  renderControl.reset();
  renderer->Release();

  if (pixmapCache)
  {
    // See MakePixmapCache().
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QQuickPixmap::purgeCache();
    for (const auto& timer : QAbstractEventDispatcher::instance()->timersForObject(pixmapCache))
      pixmapCache->killTimer(timer.timerId);
  }
}

void CQtUiHost::Impl::Unwind()
{
  Stop();
  renderer.reset();
  vulkanInfo = {};
}

bool CQtUiHost::HasApplication() const
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return HasApplication(); });
  return m_impl->app != nullptr;
}

#ifdef HAVE_DEBUG_TOOLS
bool KODI::QTUI::DebugFail(const char* step)
{
  static const std::string steps = [] {
    const char* value = std::getenv("KODI_DEBUG_FAIL");
    return value ? "," + std::string(value) + "," : std::string();
  }();
  return steps.find("," + std::string(step) + ",") != std::string::npos;
}
#endif

void CQtUiHost::SetThreaded(bool threaded)
{
  m_impl->threaded = threaded;
}

void CQtUiHost::SetBufferOptions(const VulkanOptions& options)
{
  m_impl->bufferOptions = options;
}

IBackend* CQtUiHost::StartThread(IBackend* backend)
{
  m_thread = std::make_unique<CQtUiThread>();
  m_impl->thread = m_thread.get();
  if (backend)
    m_served = std::make_unique<CServedBackend>(*backend, *m_thread);
  return m_served.get();
}

bool CQtUiHost::Initialize(
    void* eglDisplay, void* eglContext, int width, int height, IBackend* backend)
{
  Impl& d = *m_impl;
  if (d.threaded)
  {
    d.buffers = std::make_shared<CBufferPool>();
    auto renderer =
        CreateGlBufferRenderer(eglDisplay, eglContext, d.bufferOptions, d.buffers, d.vulkanInfo);
    // after InitializeVulkan() failed, on its thread
    IBackend* served = m_thread ? m_served.get() : StartThread(backend);
    return d.OnQt([&] { return d.Start(std::move(renderer), width, height, served); });
  }
  return d.Start(CreateGlRenderer(eglDisplay, eglContext), width, height, backend);
}

bool CQtUiHost::InitializeVulkan(const VulkanOptions& options,
                                 int width,
                                 int height,
                                 IBackend* backend)
{
#ifdef QTUI_VULKAN
  Impl& d = *m_impl;
  if (d.threaded && !m_thread)
  {
    IBackend* served = StartThread(backend);
    return d.OnQt([&] { return InitializeVulkan(options, width, height, served); });
  }
  d.buffers = std::make_shared<CBufferPool>();
  if (d.Start(CreateVulkanRenderer(options, QSize(width, height), d.buffers, d.vulkanInfo), width,
              height, backend))
    return true;
  d.Unwind();
  return false;
#else
  m_impl->error = "built without Vulkan (QTUI_VULKAN)";
  return false;
#endif
}

bool CQtUiHost::Impl::Start(std::unique_ptr<IRenderer> r, int w, int h, IBackend* backend)
{
  Impl& d = *this;
  if (HostContext() || d.renderer)
  {
    d.error = "only one host can exist";
    return false;
  }
  d.renderer = std::move(r);
  d.width = w;
  d.height = h;

  if (!d.renderer->PrepareApplication(d.error))
    return false;

  auto bound = d.renderer->Bind();

  // A renderer that failed before this one may have made them.
  if (!d.app)
  {
    // QCoreApplication adopts the environment's locale; the host keeps its own.
    const std::string locale = std::setlocale(LC_ALL, nullptr);
    qputenv("QT_QPA_PLATFORM", PLATFORM_NAME);
    // Qt sizes its texture atlas by the window, 4096x4096 at 4K (64 MB each), though native
    // windows load their artwork into textures of their own and leave it nearly empty.
    // QSG_ATLAS_WIDTH/HEIGHT set in the environment still apply.
    if (qEnvironmentVariableIsEmpty("QSG_ATLAS_WIDTH") &&
        qEnvironmentVariableIsEmpty("QSG_ATLAS_HEIGHT"))
    {
      qputenv("QSG_ATLAS_WIDTH", "2048");
      qputenv("QSG_ATLAS_HEIGHT", "2048");
    }
    d.app = std::make_unique<QGuiApplication>(d.argc, d.argv);
    std::setlocale(LC_ALL, locale.c_str());
    if (d.thread)
      d.pixmapCache = MakePixmapCache();

    d.driver = std::make_unique<CAnimationDriver>();
    d.driver->install();
  }

  d.renderControl = std::make_unique<QQuickRenderControl>();
  d.window = std::make_unique<QQuickWindow>(d.renderControl.get());
  d.window->setColor(Qt::transparent);
  d.window->setGeometry(0, 0, w, h);
  if (!d.renderer->CreateDevice(*d.window, d.error))
    return false;
  if (!d.renderControl->initialize())
  {
    d.error = "QQuickRenderControl::initialize failed";
    return false;
  }
  if (!d.renderer->CreateTargets(*d.renderControl, QSize(w, h), d.error))
    return false;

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
  d.shared.engine = d.engine.get();
  d.gcHeld = std::make_unique<SHeldCalls>(
      [&d]
      {
        if (!std::exchange(d.gcStepOwed, true))
          d.gcOwedNs = SteadyNs();
      });
  d.engine->installEventFilter(d.gcHeld.get());
  d.engine->addImageProvider(QStringLiteral("kodi"), new CKodiImageProvider(backend));
  d.engine->setIncubationController(&d.incubation);
  d.defaultImportPaths = d.engine->importPathList();
  if (d.dpr != 1.0)
    d.ApplySize();
  d.sceneChanged = d.pageWanted = true;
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
  sceneChanged = pageWanted = true;
  return true;
}

bool CQtUiHost::LoadData(const std::string& qml, const std::string& url)
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return LoadData(qml, url); });
  CEglCurrent host;
  QQmlComponent component(m_impl->engine.get());
  component.setData(QByteArray::fromStdString(qml), QUrl(QString::fromStdString(url)));
  return m_impl->Load(component);
}

bool CQtUiHost::LoadFile(const std::string& path)
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return LoadFile(path); });
  CEglCurrent host;
  QQmlComponent component(m_impl->engine.get(),
                          QUrl::fromLocalFile(QString::fromStdString(path)));
  return m_impl->Load(component);
}

void CQtUiHost::SetSkinDir(const std::string& dir, const std::string& nativeDir)
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return SetSkinDir(dir, nativeDir); });
  Impl& d = *m_impl;
  d.shared.skinDir = QString::fromStdString(dir);
  d.nativeDir = nativeDir.empty() ? QDir(d.shared.skinDir).filePath(QStringLiteral("native"))
                                  : QString::fromStdString(nativeDir);
  d.preparing.reset();
  d.kept.clear();
  d.windowKinds.clear();
  qDeleteAll(d.components);
  d.components.clear();
  ResetQmlSingleton(d.shared.skinDir.isEmpty() ? nullptr : d.shared.backend);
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
  const QDir dir(kind == WindowKind::Native ? nativeDir : shared.skinDir);
  return dir.filePath(name + QStringLiteral(".qml"));
}

bool CQtUiHost::HasWindow(const std::string& name) const
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return HasWindow(name); });
  return m_impl->Kind(QString::fromStdString(name)) != WindowKind::None;
}

bool CQtUiHost::IsNativeWindow(const std::string& name) const
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return IsNativeWindow(name); });
  return m_impl->Kind(QString::fromStdString(name)) == WindowKind::Native;
}

void CQtUiHost::SetNativeWindowsEnabled(bool enabled)
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return SetNativeWindowsEnabled(enabled); });
  Impl& d = *m_impl;
  if (d.nativeEnabled == enabled)
    return;
  d.nativeEnabled = enabled;
  d.preparing.reset();
  d.kept.clear();
  d.windowKinds.clear();
  // a name's component is of the kind it was compiled as
  qDeleteAll(d.components);
  d.components.clear();
}

QQmlComponent* CQtUiHost::Impl::Component(const QString& name, WindowKind kind)
{
  const QString key = kind == WindowKind::Native ? QStringLiteral("native/") + name : name;
  if (QQmlComponent* component = components.value(key))
  {
    if (!component->isLoading())
      return component;
    // still compiling for PrepareWindow(): a component of its own waits for that
    delete components.take(key);
  }

  const QUrl url = QUrl::fromLocalFile(WindowFile(name, kind));
  auto* component = new QQmlComponent(engine.get(), url, QQmlComponent::PreferSynchronous);
  if (component->isError())
  {
    error = component->errorString().trimmed().toStdString();
    delete component;
    return nullptr;
  }
  components.insert(key, component);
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
  renderer->SetRatio(*window, dpr);
  if (root)
    root->setSize(logical);
  for (auto& [id, w] : windows)
    PlaceWindow(w);
  sceneChanged = pageWanted = true;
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
  if (d.Away())
  {
    // the same size again needs no wait for a frame the Qt thread is drawing
    if (width == d.knownWidth && height == d.knownHeight)
      return false;
    return d.OnQt(
        [&]
        {
          const bool resized = Resize(width, height);
          if (d.renderControl)
          {
            d.knownWidth = d.width;
            d.knownHeight = d.height;
          }
          return resized;
        });
  }
  if (!d.renderControl || (width == d.width && height == d.height))
    return false;

  auto bound = d.renderer->Bind();
  // Without a device the targets are made at the new size once there is one.
  if (!d.deviceMissing &&
      !d.renderer->CreateTargets(*d.renderControl, QSize(width, height), d.error))
    return false;
  d.width = width;
  d.height = height;
  d.ApplySize();
  return true;
}

bool CQtUiHost::OpenWindow(int windowId, const std::string& name, bool allowNative)
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return OpenWindow(windowId, name, allowNative); });
  Impl& d = *m_impl;
  d.error.clear();
  if (!d.engine)
  {
    d.error = "the host is not initialized";
    return false;
  }

  // A window shown may be drawn before the next update: what it shows is read now.
  const auto pollShown = [&d]
  {
    if (d.shared.backend)
      d.shared.registry.PollStale(*d.shared.backend);
  };
  auto existing = d.windows.find(windowId);
  if (existing != d.windows.end())
  {
    existing->second.root->setProperty("open", true);
    pollShown();
    if (existing->second.native && TakesKeys(windowId))
      SetInputWindow(windowId);
    return true;
  }

  const bool stats = PollStatsEnabled();
  const auto start = std::chrono::steady_clock::now();
  const QString qmlName = QString::fromStdString(name);
  WindowKind kind = d.Kind(qmlName);
  if (kind == WindowKind::Native && !allowNative &&
      QFileInfo::exists(d.WindowFile(qmlName, WindowKind::Converted)))
    kind = WindowKind::Converted;

  if (d.preparing && d.preparing->windowId == windowId)
    d.Prepare(true);

  if (auto kept = d.kept.find(windowId); kept != d.kept.end())
  {
    if (kind == WindowKind::Native && kept->second.name == qmlName)
    {
      SWindow w = std::move(kept->second);
      d.kept.erase(kept);
      d.PlaceWindow(w);
      w.root->setVisible(true);
      // before it opens, so that what it does as it opens sees current values
      pollShown();
      w.root->setProperty("open", true);
      pollShown();
      d.windows.emplace(windowId, std::move(w));
      d.ApplyOrder();
      if (TakesKeys(windowId))
        SetInputWindow(windowId);
      d.sceneChanged = d.pageWanted = true;
      return true;
    }
  }

  QQmlComponent* component = d.Component(qmlName, kind);
  if (!component)
    return false;
  const auto compiled = std::chrono::steady_clock::now();

  // the window's objects start from the current state
  d.state->Update();

  SWindow w;
  w.native = kind == WindowKind::Native;
  w.name = qmlName;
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
  if (native && TakesKeys(windowId))
    SetInputWindow(windowId);
  d.sceneChanged = d.pageWanted = true;
  return true;
}

bool CQtUiHost::PrepareWindow(int windowId, const std::string& name)
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return PrepareWindow(windowId, name); });
  Impl& d = *m_impl;
  const QString qmlName = QString::fromStdString(name);
  if (!d.engine || d.preparing || d.windows.contains(windowId) || d.kept.contains(windowId) ||
      d.Kind(qmlName) != WindowKind::Native)
    return false;

  const QString key = QStringLiteral("native/") + qmlName;
  QQmlComponent* component = d.components.value(key);
  if (!component)
  {
    component = new QQmlComponent(d.engine.get());
    component->loadUrl(QUrl::fromLocalFile(d.WindowFile(qmlName, WindowKind::Native)),
                       QQmlComponent::Asynchronous);
    d.components.insert(key, component);
  }
  Impl::SPreparing p{windowId, qmlName, component,
                     std::make_unique<QQmlContext>(d.engine->rootContext()),
                     std::make_unique<CPreparedRoot>(d.window->contentItem())};
  p.context->setContextProperty(QStringLiteral("kodiWindowId"), windowId);
  p.context->setContextProperty(QStringLiteral("kodiNative"), true);
  d.preparing = std::move(p);
  d.Prepare(false);
  return true;
}

bool CQtUiHost::IsPreparing() const
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return IsPreparing(); });
  return m_impl->preparing.has_value();
}

void CQtUiHost::Impl::Prepare(bool now)
{
  SPreparing& p = *preparing;
  QQmlIncubator& incubator = *p.incubator;
  if (p.component->isLoading() && now)
  {
    preparing.reset();
    return;
  }
  if (p.component->isError())
  {
    Log(LogLevel::ERROR, "preparing " + p.name.toStdString() + ": " +
                             p.component->errorString().trimmed().toStdString());
    preparing.reset();
    return;
  }
  if (!p.component->isReady())
    return;
  if (incubator.isNull())
  {
    // the window's objects start from the current state
    state->Update();
    p.component->create(incubator, p.context.get());
  }
  if (incubator.isLoading() && now)
    incubator.forceCompletion();
  if (incubator.isLoading())
    return;

  auto* item = qobject_cast<QQuickItem*>(incubator.object());
  if (incubator.isError() || !item)
  {
    if (incubator.isError())
      Log(LogLevel::ERROR, "preparing " + p.name.toStdString() + ": " +
                               incubator.errors().value(0).toString().toStdString());
    delete incubator.object();
    preparing.reset();
    return;
  }
  SWindow w;
  w.native = true;
  w.name = p.name;
  w.context = std::move(p.context);
  w.root.reset(item);
  PlaceWindow(w);
  kept.insert_or_assign(p.windowId, std::move(w));
  preparing.reset();
}

void CQtUiHost::CloseWindow(int windowId)
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return CloseWindow(windowId); });
  auto it = m_impl->windows.find(windowId);
  if (it != m_impl->windows.end())
    it->second.root->setProperty("open", false);
}

void CQtUiHost::DestroyWindow(int windowId)
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return DestroyWindow(windowId); });
  Impl& d = *m_impl;
  auto it = d.windows.find(windowId);
  if (it == d.windows.end())
    return;
  if (it->second.native && it->second.root->property("keepAlive").toBool())
  {
    // hidden, its tree and delegates stay; what it shows it lets go of while it is not visible
    it->second.root->setProperty("open", false);
    it->second.root->setVisible(false);
    d.kept.insert_or_assign(windowId, std::move(it->second));
  }
  d.windows.erase(it);
  d.sceneChanged = d.pageWanted = true;
}

void CQtUiHost::DestroyAllWindows()
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return DestroyAllWindows(); });
  m_impl->windows.clear();
  m_impl->preparing.reset();
  m_impl->kept.clear();
  m_impl->sceneChanged = m_impl->pageWanted = true;
}

void CQtUiHost::SetWindowOrder(const std::vector<int>& windowIds)
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return SetWindowOrder(windowIds); });
  m_impl->order = windowIds;
  m_impl->ApplyOrder();
}

bool CQtUiHost::SetRootProperty(const std::string& name, bool value)
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return SetRootProperty(name, value); });
  return m_impl->root && m_impl->root->setProperty(name.c_str(), value);
}

bool CQtUiHost::Frame(int64_t nowMs)
{
  Impl& d = *m_impl;
  if (d.Away())
    return d.OnQt(
        [&]
        {
          const bool drew = Frame(nowMs);
          d.busyAtFrame.clear();
          for (const auto& [id, window] : d.windows)
          {
            if (window.root->property("busy").toBool())
              d.busyAtFrame.push_back(id);
          }
          return drew;
        });
  d.lastMs = nowMs;
  if (CKodiNative* kodi = CKodiNative::Instance())
    kodi->SetSettling(std::ranges::any_of(d.windows, [](const auto& window)
                                          { return window.second.root->property("busy").toBool(); }));

  SFrameTimes t;
#ifdef HAVE_DEBUG_TOOLS
  t.split = SplitEnabled();
  t.stats = PollStatsEnabled() || t.split;
#endif
  if (t.stats)
    t.start = std::chrono::steady_clock::now();
  if (d.presenter)
  {
    d.Update(nowMs, t);
    return d.pagesSinceFrame.exchange(false);
  }
  d.Advance(nowMs);
  d.Update(nowMs, t);
  const bool drew = d.Draw(nowMs, t);
  d.CollectGarbage(drew || d.sceneChanged || d.renderRequested || d.driver->isRunning() ||
                       d.preparing.has_value(),
                   false);
  return drew;
}

void CQtUiHost::Impl::Advance(int64_t nowMs)
{
  driver->SetTime(nowMs);
  if (driver->isRunning())
    driver->advance();
  // playback time moves on pages drawn while the application is busy, too
  if (state)
    state->AdvanceClock(nowMs);
}

void CQtUiHost::Impl::Update(int64_t nowMs, SFrameTimes& t)
{
  Impl& d = *this;
  if (d.state)
  {
    d.state->Update(nowMs);
    FollowSubtitles();
  }
  QCoreApplication::sendPostedEvents();
  QCoreApplication::processEvents();
  // Outside an event loop, objects whose deletion is deferred (delegates a
  // view lets go of, among others) are only deleted when asked for.
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  if (t.stats)
    RecordEventTime((t.events = std::chrono::steady_clock::now()) - t.start);
  if (d.shared.backend)
    d.shared.registry.PollAll(*d.shared.backend, nowMs, d.state ? d.state->Revision() : 0);
  if (t.stats)
    t.polled = std::chrono::steady_clock::now();
  const bool incubated = d.incubation.Incubate();
  const bool prepared = d.preparing.has_value();
  if (prepared)
    d.Prepare(false);
  // With pages, updates run apart from the drawing, so a page's split line has no events, poll
  // or incubation; an update that incubated or prepared something has a line of its own.
  if (t.split && d.presenter && (incubated || prepared))
    fprintf(stderr, "QtUi split update: events %.3f poll %.3f incubate %.3f\n",
            Ms(t.events - t.start), Ms(t.polled - t.events),
            Ms(std::chrono::steady_clock::now() - t.polled));
}

void CQtUiHost::Impl::FollowSubtitles()
{
  const SubtitleState& shown = state->Subtitles();
  if (!subtitles && shown.items.empty())
    return;
  if (!subtitles)
    subtitles = std::make_unique<CSubtitleItem>();
  const auto it = windows.find(WINDOW_FULLSCREEN_VIDEO);
  subtitles->Follow(shown, state->SubtitlesSequence(),
                    it != windows.end() ? it->second.root.get() : nullptr);
}

void CQtUiHost::Impl::ReportVideoAreas()
{
  if (!shared.backend)
    return;
  std::map<int, SVideoArea> areas;
  for (CVideoArea* area : shared.videoAreas)
  {
    const auto it = windows.find(area->WindowId());
    if (it == windows.end() || !it->second.native || !area->active() || !area->isVisible() ||
        area->width() <= 0 || area->height() <= 0)
      continue;
    const QVariant open = it->second.root->property("open");
    if (open.isValid() && !open.toBool())
      continue;
    const QRectF scene = area->mapRectToScene(QRectF(0, 0, area->width(), area->height()));
    SVideoArea found{area, QRectF(scene.topLeft() * dpr, scene.size() * dpr)};
    const auto [chosen, first] = areas.try_emplace(it->first, found);
    if (first)
      continue;
    // Of two in effect, the one given already stays.
    const auto given = videoAreas.find(it->first);
    if (given != videoAreas.end() && given->second.item == area)
      std::swap(chosen->second, found);
    found.item->Ignored();
  }
  for (const auto& [windowId, given] : videoAreas)
  {
    if (!areas.contains(windowId))
      shared.backend->SetVideoArea(windowId, 0, 0, 0, 0);
  }
  for (const auto& [windowId, area] : areas)
  {
    const auto given = videoAreas.find(windowId);
    if (given == videoAreas.end() || given->second.rect != area.rect)
      shared.backend->SetVideoArea(windowId, area.rect.x(), area.rect.y(), area.rect.width(),
                                   area.rect.height());
  }
  videoAreas = std::move(areas);
}

bool CQtUiHost::Impl::Draw(int64_t nowMs, SFrameTimes& t)
{
  Impl& d = *this;
  const bool stats = t.stats;
  const auto start = t.start;
  // After this frame's events: what is admitted arrives in the next one.
  SAdmitted admitted;
  if (nowMs != d.admittedMs)
  {
    d.admittedMs = nowMs;
    admitted = AdmitImages();
  }

  if (d.deviceMissing)
    d.RecoverDevice(nowMs);
  if (d.deviceMissing || (!d.sceneChanged && !d.renderRequested))
    return false;

  const bool pageWanted = d.pageWanted || d.renderRequested;
  // Cleared before polishing: what polishing changes (afterAnimating, updatePolish) asks for
  // the next frame.
  d.sceneChanged = false;
  d.renderRequested = false;
  d.pageWanted = false;
  const auto polled = stats ? std::chrono::steady_clock::now() : start;
  d.renderControl->polishItems();
  d.ReportVideoAreas();
  const auto polished = stats ? std::chrono::steady_clock::now() : start;
  // Changes only hidden items show (a kept window letting go of its tiles) are synchronised,
  // so what they release goes, with no page: the one shown already is the same.
  if (!pageWanted && !d.ChangesShown())
  {
    if (!d.renderer->BeginSync(*d.window))
    {
      d.sceneChanged = true;
      return false;
    }
    d.renderControl->beginFrame();
    d.renderControl->sync();
    d.renderControl->endFrame();
    d.textures->Collect();
    d.renderer->EndSync();
    ++d.syncedWithoutPage;
    return false;
  }

  if (!d.renderer->BeginFrame(*d.window))
  {
    d.sceneChanged = true;
    d.pageWanted = pageWanted;
    return false;
  }

  d.renderControl->beginFrame();
  d.renderControl->sync();
  const auto synced = stats ? std::chrono::steady_clock::now() : start;
  d.renderControl->render();
  const auto recorded = stats ? std::chrono::steady_clock::now() : start;
  d.renderControl->endFrame();
  d.textures->Collect();
  if (!d.renderer->EndFrame())
  {
    d.sceneChanged = true;
    if (d.renderer->DeviceLost())
      d.RecoverDevice(nowMs);
    return false;
  }
  if (t.split)
  {
    fprintf(stderr,
            "QtUi split: events %.3f poll %.3f incubate %.3f polish %.3f sync %.3f record %.3f "
            "submit+wait %.3f\n",
            Ms(t.events - start), Ms(t.polled - t.events), Ms(polled - t.polled),
            Ms(polished - polled), Ms(synced - polished), Ms(recorded - synced),
            Ms(std::chrono::steady_clock::now() - recorded));
  }
  else if (stats)
  {
    const auto end = std::chrono::steady_clock::now();
    const auto [uploads, bytes] = d.textures->TakeUploads();
    if (end - start > std::chrono::milliseconds(8) || uploads > 0 || admitted.images > 0)
      fprintf(stderr,
              "QtUi frame %.1f ms: events+poll %.1f, polish %.1f, sync %.1f (%d uploads, %zu KiB), "
              "render %.1f; admitted %d images, %zu KiB\n",
              Ms(end - start), Ms(polled - start), Ms(polished - polled), Ms(synced - polished),
              uploads, bytes / 1024, Ms(end - synced), admitted.images, admitted.bytes / 1024);
  }
  return true;
}

const QQuickItem* CQtUiHost::Impl::WindowRoot(const QQuickItem* item) const
{
  while (item && item->parentItem() && item->parentItem() != window->contentItem())
    item = item->parentItem();
  return item;
}

bool CQtUiHost::Impl::ChangesShown() const
{
  const auto shows = [](const QQuickItem* item)
  {
    for (; item; item = item->parentItem())
    {
      if (!item->isVisible() || item->opacity() <= 0.0)
        return false;
    }
    return true;
  };
  // Nothing dirty (what polishing dirtied was synchronised with it) shows nothing new: a render
  // Qt requests, or a page the host wants, is drawn without asking here.
  for (const QQuickItem* item = QQuickWindowPrivate::get(window.get())->dirtyItemList; item;
       item = QQuickItemPrivate::get(item)->nextDirtyItem)
  {
    const QQuickItemPrivate* p = QQuickItemPrivate::get(item);
    // windows' roots come and go by the host, which asks for a page when a shown one does
    if (item == window->contentItem() && p->dirtyAttributes == QQuickItemPrivate::ChildrenChanged)
      continue;
    // drawn into a layer or a ShaderEffectSource, which can show it while it is hidden, unless
    // its whole window is hidden: native windows' effects show their own items
    if (p->extra.isAllocated() && p->extra->recursiveEffectRefCount > 0 &&
        shows(WindowRoot(item)))
      return true;
    // hidden or transparent now, shown before only if it was ever drawn: a window made ahead
    // comes into the scene hidden
    const bool toggled =
        (p->dirtyAttributes & (QQuickItemPrivate::Visible | QQuickItemPrivate::OpacityValue)) &&
        p->itemNodeInstance;
    if (shows(item->parentItem()) && (shows(item) || toggled))
      return true;
  }
  return false;
}

bool CQtUiHost::IsAnimating() const
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return IsAnimating(); });
  return (m_impl->driver && m_impl->driver->isRunning()) ||
         m_impl->incubation.incubatingObjectCount() > 0 || QueuedImages() > 0;
}

bool CQtUiHost::IsLoading() const
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return IsLoading(); });
  return (m_impl->textures && m_impl->textures->IsLoading()) || PendingImages() > 0;
}

unsigned int CQtUiHost::GetTexture() const
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return GetTexture(); });
  return m_impl->renderer ? m_impl->renderer->Texture() : 0;
}

CQtUiBuffer CQtUiHost::AcquireBuffer() const
{
  return m_impl->buffers ? m_impl->buffers->Acquire() : CQtUiBuffer();
}

VulkanInfo CQtUiHost::GetVulkanInfo() const
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return GetVulkanInfo(); });
  return m_impl->vulkanInfo;
}

void CQtUiHost::SimulateDeviceLoss()
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return SimulateDeviceLoss(); });
  if (m_impl->renderer)
  {
    m_impl->renderer->SimulateDeviceLoss();
    m_impl->renderRequested = true;
  }
}

void CQtUiHost::Impl::RecoverDevice(int64_t nowMs)
{
  // The scene stays; its graphics resources are made again on a new device.
  if (!deviceMissing)
  {
    error = "the graphics device was lost";
    Log(LogLevel::WARNING, error + ", recreating it");
    textures->ReleaseTextures();
    renderControl->invalidate();
    deviceMissing = true;
    deviceRetryMs = nowMs;
  }
  if (nowMs < deviceRetryMs)
    return;
  std::string failure;
  if (!renderer->ResetDevice(*window, failure) || !renderControl->initialize() ||
      !renderer->CreateTargets(*renderControl, QSize(width, height), failure))
  {
    if (failure.empty())
      failure = "QQuickRenderControl::initialize failed";
    error = "the graphics device was lost and could not be recreated: " + failure;
    Log(LogLevel::ERROR, error);
    deviceRetryMs = nowMs + DEVICE_RETRY_MS;
    return;
  }
  deviceMissing = false;
  ApplySize();
  sceneChanged = pageWanted = true;
}

bool CQtUiHost::SendKey(int qtKey, const std::string& text)
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return SendKey(qtKey, text); });
  if (!m_impl->window)
    return false;

  const QString qtext = QString::fromStdString(text);
  QKeyEvent press(QEvent::KeyPress, qtKey, Qt::NoModifier, qtext);
  QCoreApplication::sendEvent(m_impl->window.get(), &press);
  QKeyEvent release(QEvent::KeyRelease, qtKey, Qt::NoModifier, qtext);
  QCoreApplication::sendEvent(m_impl->window.get(), &release);
  return press.isAccepted();
}

void CQtUiHost::KeyArrived() const
{
  // nothing to wake the Qt thread for while nobody listens
  CKodiNative* kodi = CKodiNative::Instance();
  if (kodi && kodi->IsKeyHeard())
    QMetaObject::invokeMethod(kodi, &CKodiNative::keyArrived, Qt::QueuedConnection);
}

bool CQtUiHost::IsWindowBusy(int windowId) const
{
  if (m_impl->Away())
    return std::ranges::find(m_impl->busyAtFrame, windowId) != m_impl->busyAtFrame.end();
  auto it = m_impl->windows.find(windowId);
  return it != m_impl->windows.end() && it->second.root->property("busy").toBool();
}

bool CQtUiHost::TakesEarlyKeys(int windowId) const
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return TakesEarlyKeys(windowId); });
  auto it = m_impl->windows.find(windowId);
  return it != m_impl->windows.end() && it->second.native &&
         it->second.root->property("earlyKeys").toBool();
}

bool CQtUiHost::TakesKeys(int windowId) const
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return TakesKeys(windowId); });
  auto it = m_impl->windows.find(windowId);
  if (it == m_impl->windows.end() || !it->second.native)
    return true;
  const QVariant takes = it->second.root->property("takesKeys");
  return !takes.isValid() || takes.toBool();
}

void CQtUiHost::SetEarlyWork(std::function<void()> work)
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { SetEarlyWork(std::move(work)); });
  m_impl->earlyWork = std::move(work);
}

void CQtUiHost::Sync()
{
  if (m_impl->Away())
    m_impl->OnQt([] {});
}

void CQtUiHost::WakeEarly()
{
  if (m_impl->thread)
    m_impl->thread->Wake();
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

int CQtUiHost::GetInputWindow() const
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return GetInputWindow(); });
  return m_impl->inputWindow;
}

void CQtUiHost::SetInputWindow(int windowId)
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return SetInputWindow(windowId); });
  m_impl->inputWindow = windowId;
  m_impl->ApplyFocus();
}

bool CQtUiHost::SendAction(NavKey key,
                           int id,
                           const std::string& name,
                           bool repeat,
                           unsigned int holdTime,
                           const std::string& text,
                           bool early)
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return SendAction(key, id, name, repeat, holdTime, text, early); });
  Impl& d = *m_impl;
  if (!d.window)
    return false;
  CKodiNative* kodi = CKodiNative::Instance();
  if (kodi)
    Q_EMIT kodi->keyArrived();
  if (key == NavKey::None)
    return kodi && kodi->TriggerAction(id, QString::fromStdString(name), holdTime,
                                       QString::fromStdString(text));
  // Without a focused item Qt reports a key event accepted that nobody saw.
  if (!d.window->activeFocusItem())
    return false;
  const int qtKey = QtKey(key);
  if (kodi)
  {
    kodi->SetHoldTime(holdTime);
    kodi->SetAnsweringEarly(early);
  }
  QKeyEvent press(QEvent::KeyPress, qtKey, Qt::NoModifier, QString(), repeat);
  QCoreApplication::sendEvent(d.window.get(), &press);
  QKeyEvent release(QEvent::KeyRelease, qtKey, Qt::NoModifier, QString(), repeat);
  QCoreApplication::sendEvent(d.window.get(), &release);
  if (kodi)
  {
    kodi->SetHoldTime(0);
    kodi->SetAnsweringEarly(false);
  }
  return press.isAccepted();
}

void CQtUiHost::SetDevicePixelRatio(double ratio)
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return SetDevicePixelRatio(ratio); });
  Impl& d = *m_impl;
  if (ratio <= 0 || ratio == d.dpr)
    return;
  d.dpr = ratio;
  if (d.window)
    d.ApplySize();
}

std::string CQtUiHost::GetError() const
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return GetError(); });
  return m_impl->error;
}

bool CQtUiHost::StartPresenting(IPagePresenter* presenter)
{
  Impl& d = *m_impl;
  if (!d.thread || !d.buffers || !presenter)
  {
    d.error = "only a threaded host with buffers can present";
    return false;
  }
  if (d.Away())
    return d.OnQt([&] { return StartPresenting(presenter); });
  if (d.presenter)
    StopPresenting();
  d.presenter = presenter;
  d.presentOffsetMs = d.lastMs - SteadyNs() / 1000000;
  d.driver->FollowWall(d.presentOffsetMs);
  d.pageMs = d.lastMs;
  d.pageTargetNs = 0;
  d.untaken = 0;
  // A presenter commits on its own path and timing: its estimates start again.
  d.firstCosts.clear();
  d.pageCosts.clear();
  d.lastDrawnNs = 0;
  d.expectedEndNs = 0;
  d.firstLeadEstimateNs = 0;
  d.firstMeasured = 0;
  {
    std::lock_guard lock(d.undecidedLock);
    d.undecided.clear();
    d.lastShownNs = 0;
    d.firstTargetNs = 0;
    d.lateFirstLead.reset();
  }
  d.presentation = std::make_unique<QTimer>();
  d.presentation->setSingleShot(true);
  d.presentation->setTimerType(Qt::PreciseTimer);
  QAbstractEventDispatcher* dispatcher = QAbstractEventDispatcher::instance();
  d.thread->SetIdle([&d] { d.Present(); }, [dispatcher] { dispatcher->wakeUp(); });
  // A buffer the presenter lets go of can take the next page.
  d.buffers->SetOnRelease([thread = d.thread] { thread->Wake(); });
  // A page at once, even of a still scene: a capture draws the page shown last.
  d.sceneChanged = d.pageWanted = true;
  return true;
}

void CQtUiHost::StopPresenting()
{
  Impl& d = *m_impl;
  if (d.Away())
    return d.OnQt([&] { StopPresenting(); });
  if (d.presenter)
    d.EndPresenting();
}

void CQtUiHost::Impl::EndPresenting()
{
  thread->SetIdle(nullptr, nullptr);
  buffers->SetOnRelease(nullptr);
  presenter = nullptr;
  driver->FollowWall(std::nullopt);
  presentation.reset();
  gpuWait.reset();
  for (int& fence : pageFences)
  {
    if (fence >= 0)
      close(std::exchange(fence, -1));
  }
  for (const SDrawing& page : drawing)
  {
    if (page.fence >= 0)
      close(page.fence);
  }
  drawing.clear();
}

int64_t IPagePresenter::DrawnAtNs(int fence, int64_t /*startNs*/, int64_t publishedNs)
{
  return fence < 0 ? publishedNs : SignalledAtNs(fence);
}

void CQtUiHost::PageTaken()
{
  --m_impl->untaken;
  if (m_thread)
    m_thread->Wake();
}

void CQtUiHost::PageShown(
    bool shown, bool late, int64_t targetNs, int64_t shownNs, bool refused, bool settling)
{
  ++(shown      ? m_impl->shown
     : refused  ? m_impl->refused
     : settling ? m_impl->settling
                : m_impl->dropped);
  if (shown && late)
    ++(settling ? m_impl->settling : m_impl->late);
  std::lock_guard lock(m_impl->undecidedLock);
  std::deque<int64_t>& undecided = m_impl->undecided;
  if (!targetNs && !undecided.empty())
    undecided.pop_front();
  while (targetNs && !undecided.empty() && undecided.front() <= targetNs)
    undecided.pop_front();
  if (shown)
    m_impl->lastShownNs = std::max(m_impl->lastShownNs, shownNs);
  Impl& d = *m_impl;
  if (targetNs && targetNs == d.firstTargetNs)
  {
    if (!settling)
      ++d.firstAfterStill[d.firstLead][shown ? (late ? 1 : 0) : 2];
    d.firstTargetNs = 0;
    d.lateFirstLead = shown && late && !settling ? std::optional(d.firstLead) : std::nullopt;
  }
  else if (d.lateFirstLead)
  {
    if (shown && late)
      ++d.firstAfterStill[*d.lateFirstLead][3];
    d.lateFirstLead.reset();
  }
}

// A page is shown a refresh after the one before it at the earliest: after a late page, the
// pages queued behind it are late too, and the next one is drawn for the refresh after them.
int64_t CQtUiHost::Impl::LastPageShownNs(int64_t periodNs)
{
  std::lock_guard lock(undecidedLock);
  int64_t shownNs = lastShownNs;
  for (const int64_t targetNs : undecided)
    shownNs = shownNs && targetNs < shownNs + periodNs / 2 ? shownNs + periodNs : targetNs;
  return std::max(shownNs, pageTargetNs);
}

PresentInfo CQtUiHost::GetPresentInfo() const
{
  PresentInfo info;
  info.published = m_impl->published;
  info.shown = m_impl->shown;
  info.late = m_impl->late;
  info.dropped = m_impl->dropped;
  info.refused = m_impl->refused;
  info.settling = m_impl->settling;
  info.syncedWithoutPage = m_impl->syncedWithoutPage;
  info.unscheduled = m_thread ? m_thread->Unscheduled() : 0;
  if (m_thread)
    info.unscheduledByName = m_thread->UnscheduledByName();
  std::lock_guard lock(m_impl->undecidedLock);
  info.firstAfterStill = m_impl->firstAfterStill;
  info.firstLeadNs = m_impl->firstLeadEstimateNs;
  info.firstMeasured = m_impl->firstMeasured;
  return info;
}

TextureInfo CQtUiHost::GetTextureInfo()
{
  if (m_impl->Away())
    return m_impl->OnQt([&] { return GetTextureInfo(); });
  const CTextureCache* textures = m_impl->textures.get();
  return textures ? TextureInfo{textures->Bytes(), textures->Count(), textures->Unused()}
                  : TextureInfo{};
}

// Qt thread, while presenting: draw a page when one is due, else wait for what makes one due.
// Pages are drawn ahead, each for the presentation after the last one's: with two queued, a
// frame that takes longer than a refresh is not missed as long as the next ones take less.
void CQtUiHost::Impl::Present()
{
  if (earlyWork)
    earlyWork();
  QCoreApplication::sendPostedEvents();
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  if (thread->CallPending())
    return;
  const bool animating =
      driver->isRunning() || QueuedImages() > 0 || (state && state->ClockRunning());
  if ((sceneChanged || renderRequested || animating || deviceMissing) && untaken < 2 &&
      buffers->HasFree() && GpuCaughtUp())
  {
    int64_t timeNs = 0;
    int64_t periodNs = 0;
    presenter->NextPresentation(timeNs, periodNs);
    MeasureGpu();
    const int64_t nowNs = SteadyNs();
    std::optional<int64_t> firstLeadNs;
    int64_t costNs = 0;
    if (const int64_t lastNs = LastPageShownNs(periodNs); timeNs < lastNs + periodNs / 2)
      timeNs = lastNs + periodNs;
    else if (timeNs - lastNs > STILL_NS)
    {
      firstLeadNs = timeNs - nowNs;
      const int64_t leadNs = FirstLeadNs(periodNs);
      while (timeNs - nowNs < leadNs)
        timeNs += periodNs;
      costNs = firstLeadEstimateNs ? leadNs - COMMIT_NS : 0;
    }
    if (!firstLeadNs)
    {
      costNs = PageCostNs();
      const int64_t endNs = std::max(nowNs, expectedEndNs) + costNs;
      while (costNs && timeNs < endNs + COMMIT_NS && timeNs < nowNs + FIRST_LEAD_MAX * periodNs)
        timeNs += periodNs;
    }
    const int64_t nowMs = timeNs / 1000000 + presentOffsetMs;
    if (nowMs > pageMs)
    {
      pageMs = nowMs;
      Advance(nowMs);
      SFrameTimes t;
#ifdef HAVE_DEBUG_TOOLS
      t.split = SplitEnabled();
      t.stats = PollStatsEnabled() || t.split;
#endif
      t.start = t.events = t.polled = std::chrono::steady_clock::now();
      const int64_t startNs = SteadyNs();
      // A page begun too late for its presentation is shown a refresh later anyway, and costs the
      // next one; a page after a first one may carry new content, so it costs no less than a first.
      [[maybe_unused]] const int64_t aimedNs = timeNs;
      const int64_t reaimCostNs = std::max(costNs, FirstLeadNs(periodNs) - COMMIT_NS);
      if (!firstLeadNs && firstLeadEstimateNs)
      {
        const int64_t endNs = std::max(startNs, expectedEndNs) + reaimCostNs + COMMIT_NS;
        while (timeNs < endNs && timeNs < startNs + FIRST_LEAD_MAX * periodNs)
          timeNs += periodNs;
      }
      if (Draw(nowMs, t))
      {
        pageTargetNs = timeNs;
        {
          std::lock_guard lock(undecidedLock);
          undecided.push_back(timeNs);
          if (firstLeadNs)
          {
            const auto& edges = PresentInfo::FIRST_LEAD_EDGES_MS;
            firstTargetNs = timeNs;
            firstLead = std::ranges::upper_bound(edges, *firstLeadNs / 1000000) - edges.begin();
          }
        }
        ++untaken;
        pagesSinceFrame = true;
        ++published;
        busyNs = startNs;
        CQtUiBuffer page = buffers->Acquire();
        if (pageFences[0] >= 0)
          close(pageFences[0]);
        pageFences[0] = std::exchange(pageFences[1], page.DupFence());
        drawing.push_back({page.DupFence(), startNs, SteadyNs(), firstLeadNs.has_value()});
        // Looked at once, a fence is stamped when it signals, not when it is next looked at.
        Signalled(drawing.back().fence);
        if (firstLeadNs)
          pageCosts.clear();
        expectedEndNs = std::max(startNs, expectedEndNs) + costNs;
        presenter->Publish(std::move(page), timeNs, startNs, SceneEmpty());
#ifdef HAVE_DEBUG_TOOLS
        if (firstLeadNs)
          presenter->FirstPageAimed(timeNs, nowNs, nowNs + *firstLeadNs, FirstLeadNs(periodNs));
        if (timeNs != aimedNs)
          presenter->PageReaimed(timeNs, aimedNs, startNs, reaimCostNs);
#endif
        return;
      }
    }
    // Nothing changed for this presentation: look again at the next one.
    if (animating || deviceMissing)
    {
      const int64_t waitNs = std::max<int64_t>(timeNs - SteadyNs(), 0) + periodNs / 2;
      presentation->start(std::chrono::milliseconds((waitNs + 999999) / 1000000));
    }
  }
  // The playback clock alone draws nothing: full-screen video with none of ours is still.
  CollectGarbage(sceneChanged || renderRequested || driver->isRunning() || QueuedImages() > 0 ||
                     preparing.has_value() || deviceMissing,
                 thread->CallPending());
  QAbstractEventDispatcher::instance()->processEvents(QEventLoop::WaitForMoreEvents);
}

// Read against Qt 6.10.2's QV4::MemoryManager (qv4mm_p.h): a cycle runs in steps, each queuing
// the next as a call to the engine object (nothing else queues calls to it); runGC() starts a
// cycle, onEventLoop() takes a step, markStack() is set while one is in progress.
static_assert(QT_VERSION >= QT_VERSION_CHECK(6, 10, 0) && QT_VERSION < QT_VERSION_CHECK(6, 11, 0),
              "CollectGarbage() uses Qt 6.10's private QV4::MemoryManager: check it for this Qt");

void CQtUiHost::Impl::CollectGarbage(bool busy, bool waited)
{
  if (!engine)
    return;
  QV4::MemoryManager& mm = *engine->handle()->memoryManager;
  const int64_t nowNs = SteadyNs();
  if (busy)
    busyNs = nowNs;
  if (mm.markStack())
  {
    if (gcStepOwed && (!(busy || waited) || nowNs - gcOwedNs > GC_HOLD_NS))
    {
      gcStepOwed = false;
      mm.onEventLoop();
    }
    return;
  }
  gcStepOwed = false;
  if (busy || waited)
    return;
  if (nowNs - busyNs < STILL_GC_NS)
  {
    // Nothing else may wake the Qt thread when the scene becomes still.
    if (presenter && gcWakeNs <= busyNs)
    {
      gcWakeNs = busyNs + STILL_GC_NS;
      QTimer::singleShot(std::chrono::nanoseconds(gcWakeNs - nowNs), gcHeld.get(), [] {});
    }
    return;
  }
  const size_t usedSlots =
      (mm.blockAllocator.usedMem() + mm.icAllocator.usedMem()) / QV4::Chunk::SlotSize;
  if (usedSlots * 100 < mm.usedSlotsAfterLastFullSweep * (100 + GC_GROWTH_PERCENT))
    return;
#ifdef HAVE_DEBUG_TOOLS
  ++gcStarted;
  std::fprintf(stderr,
               "QtUi: JS heap collected after %lld ms %s: %zu slots used, %zu after the last "
               "sweep\n",
               static_cast<long long>((nowNs - busyNs) / 1000000),
               SceneEmpty() ? "with nothing drawn" : "still", usedSlots,
               mm.usedSlotsAfterLastFullSweep);
#endif
  mm.runGC();
}

#ifdef HAVE_DEBUG_TOOLS
int CQtUiHost::CollectionsStarted() const
{
  return m_impl->gcStarted;
}
#endif

void CQtUiHost::Impl::MeasureGpu()
{
  while (!drawing.empty())
  {
    const SDrawing& page = drawing.front();
    const int64_t drawnNs = presenter->DrawnAtNs(page.fence, page.startNs, page.publishedNs);
    if (!drawnNs && drawing.size() <= MAX_DRAWING)
      return;
    if (!drawnNs)
    {
      // a fence that tells no time
      if (page.fence >= 0)
        close(page.fence);
      drawing.pop_front();
      continue;
    }
    // The GPU draws pages in order: a page's time starts when the one before it is done.
    const int64_t costNs = drawnNs - std::max(page.startNs, lastDrawnNs);
    lastDrawnNs = std::max(lastDrawnNs, drawnNs);
    std::deque<int64_t>& costs = page.first ? firstCosts : pageCosts;
    costs.push_back(costNs);
    if (costs.size() > (page.first ? FIRST_COSTS : PAGE_COSTS))
      costs.pop_front();
    if (page.first && firstCosts.size() >= MIN_MEASURED)
    {
      std::vector<int64_t> sorted(firstCosts.begin(), firstCosts.end());
      std::ranges::sort(sorted, std::greater<>());
      firstLeadEstimateNs = sorted[1] + COMMIT_NS;
    }
    firstMeasured = static_cast<int>(firstCosts.size());
    if (page.fence >= 0)
      close(page.fence);
    drawing.pop_front();
  }
}

int64_t CQtUiHost::Impl::FirstLeadNs(int64_t periodNs) const
{
  const int64_t estimateNs = firstLeadEstimateNs;
  return estimateNs ? std::min(estimateNs, FIRST_LEAD_MAX * periodNs) : PAGE_LEAD_NS;
}

int64_t CQtUiHost::Impl::PageCostNs() const
{
  if (pageCosts.empty())
  {
    const int64_t estimateNs = firstLeadEstimateNs;
    return estimateNs ? estimateNs - COMMIT_NS : 0;
  }
  std::vector<int64_t> sorted(pageCosts.begin(), pageCosts.end());
  std::ranges::sort(sorted);
  return sorted[sorted.size() / 2];
}

// Whether the GPU has drawn the page before last. A frame begun before would wait for it in Qt
// (Vulkan), and a call from the application with it; meanwhile the GPU has the last page to draw.
bool CQtUiHost::Impl::GpuCaughtUp()
{
  int& fence = pageFences[0];
  if (Signalled(fence))
  {
    gpuWait.reset();
    if (fence >= 0)
      close(std::exchange(fence, -1));
    return true;
  }
  if (!gpuWait)
  {
    gpuWait = std::make_unique<QSocketNotifier>(fence, QSocketNotifier::Read);
    // Readable from now on: once is enough to look again.
    QObject::connect(gpuWait.get(), &QSocketNotifier::activated, gpuWait.get(),
                     [this] { gpuWait->setEnabled(false); });
  }
  return false;
}

// Whether the scene draws nothing: no visible item with contents. Conservative: an item with
// contents may still draw nothing.
bool CQtUiHost::Impl::SceneEmpty() const
{
  std::vector<QQuickItem*> items{window->contentItem()};
  while (!items.empty())
  {
    const QQuickItem* item = items.back();
    items.pop_back();
    if (!item->isVisible() || item->opacity() <= 0.0)
      continue;
    if (item->flags().testFlag(QQuickItem::ItemHasContents) && item->width() > 0 &&
        item->height() > 0)
      return false;
    const QList<QQuickItem*> children = item->childItems();
    items.insert(items.end(), children.begin(), children.end());
  }
  return true;
}

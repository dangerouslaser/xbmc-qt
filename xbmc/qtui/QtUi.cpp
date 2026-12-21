/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUi.h"

#include "EarlyKeys.h"
#include "GUIInfoManager.h"
#include "GuilibBackend.h"
#include "MediaWindowSource.h"
#include "ServiceBroker.h"
#include "addons/Skin.h"
#include "application/ApplicationComponents.h"
#include "application/ApplicationPlayer.h"
#include "cores/VideoPlayer/VideoRenderers/OverlaySnapshot.h"
#include "application/ApplicationPowerHandling.h"
#include "dialogs/GUIDialogKaiToast.h"
#include "filesystem/SpecialProtocol.h"
#include "guilib/GUIComponent.h"
#include "guilib/GUIControl.h"
#include "guilib/GUITexture.h"
#include "guilib/GUIWindow.h"
#include "guilib/GUIWindowManager.h"
#include "guilib/WindowIDs.h"
#include "input/InputManager.h"
#include "input/actions/Action.h"
#include "input/actions/ActionIDs.h"
#include "interfaces/info/Info.h"
#include "interfaces/info/InfoBool.h"
#include "qtui/host/QtUiGlImport.h"
#include "qtui/host/QtUiHost.h"
#include "qtui/host/QtUiLog.h"
#include "rendering/gles/RenderSystemGLES.h"
#include "settings/AdvancedSettings.h"
#include "settings/SettingsComponent.h"
#include "utils/CharsetConverter.h"
#include "utils/FrameStats.h"
#include "utils/StringUtils.h"
#include "utils/URIUtils.h"
#include "utils/log.h"
#include "windowing/GraphicContext.h"
#include "windowing/GuiPageSink.h"
#include "windowing/WinSystem.h"

#include <algorithm>
#include <atomic>
#include <string_view>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <drm_fourcc.h>
#include <fcntl.h>
#include <unistd.h>

#include "system_gl.h"

using namespace KODI::QTUI;

namespace
{
constexpr unsigned int STATISTICS_FRAMES = 600;

// Native windows are laid out this tall.
constexpr double NATIVE_HEIGHT = 1080.0;

// The longest a native window's close transition holds up guilib.
constexpr std::chrono::milliseconds CLOSE_TIMEOUT{2000};

// How long the scene rests, in frames, before a native window is made ahead of its first open.
constexpr int PREPARE_AFTER_IDLE_FRAMES = 120;

NavKey KeyOf(int actionId)
{
  switch (actionId)
  {
    case ACTION_MOVE_LEFT:
      return NavKey::Left;
    case ACTION_MOVE_RIGHT:
      return NavKey::Right;
    case ACTION_MOVE_UP:
      return NavKey::Up;
    case ACTION_MOVE_DOWN:
      return NavKey::Down;
    case ACTION_SELECT_ITEM:
      return NavKey::Select;
    case ACTION_NAV_BACK:
    case ACTION_PREVIOUS_MENU:
      return NavKey::Back;
    case ACTION_CONTEXT_MENU:
      return NavKey::ContextMenu;
    case ACTION_SHOW_INFO:
      return NavKey::Info;
    case ACTION_PAGE_UP:
      return NavKey::PageUp;
    case ACTION_PAGE_DOWN:
      return NavKey::PageDown;
    case ACTION_FIRST_PAGE:
      return NavKey::Home;
    case ACTION_LAST_PAGE:
      return NavKey::End;
    case ACTION_PLAYER_PLAY:
      return NavKey::Play;
    case ACTION_PAUSE:
      return NavKey::Pause;
    case ACTION_PLAYER_PLAYPAUSE:
      return NavKey::PlayPause;
    case ACTION_STOP:
      return NavKey::Stop;
    case ACTION_NEXT_ITEM:
      return NavKey::Next;
    case ACTION_PREV_ITEM:
      return NavKey::Previous;
    case ACTION_PLAYER_FORWARD:
      return NavKey::FastForward;
    case ACTION_PLAYER_REWIND:
      return NavKey::Rewind;
    default:
      return NavKey::None;
  }
}

double DevicePixelRatio(const RESOLUTION_INFO& res)
{
  return res.iHeight / NATIVE_HEIGHT;
}

int64_t SteadyNs()
{
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

int64_t NsOf(std::chrono::steady_clock::time_point time)
{
  return std::chrono::duration_cast<std::chrono::nanoseconds>(time.time_since_epoch()).count();
}

//! The render node of the display's GPU, opened; -1 if EGL does not say.
int OpenRenderNode(EGLDisplay display)
{
  const auto queryDisplay = reinterpret_cast<PFNEGLQUERYDISPLAYATTRIBEXTPROC>(
      eglGetProcAddress("eglQueryDisplayAttribEXT"));
  const auto queryDevice = reinterpret_cast<PFNEGLQUERYDEVICESTRINGEXTPROC>(
      eglGetProcAddress("eglQueryDeviceStringEXT"));
  EGLAttrib device = 0;
  if (!queryDisplay || !queryDevice || !queryDisplay(display, EGL_DEVICE_EXT, &device))
    return -1;
  const auto eglDevice = reinterpret_cast<EGLDeviceEXT>(device);
  const char* node = queryDevice(eglDevice, EGL_DRM_RENDER_NODE_FILE_EXT);
  if (!node)
    node = queryDevice(eglDevice, EGL_DRM_DEVICE_FILE_EXT);
  return node ? open(node, O_RDWR | O_CLOEXEC) : -1;
}

std::string ModifierList(const std::vector<uint64_t>& modifiers)
{
  std::string list;
  for (const uint64_t modifier : modifiers)
    list += StringUtils::Format("{}{:#x}", list.empty() ? "" : " ", modifier);
  return list.empty() ? "none" : list;
}

//! The condition of a "// qtui-when: <condition>" line among the file's first lines.
std::string NativeCondition(const std::filesystem::path& file)
{
  constexpr std::string_view PREFIX = "// qtui-when:";
  std::ifstream stream(file);
  std::string line;
  for (int i = 0; i < 20 && std::getline(stream, line); ++i)
  {
    StringUtils::Trim(line);
    if (StringUtils::StartsWith(line, PREFIX))
      return StringUtils::Trim(line.erase(0, PREFIX.size()));
  }
  return {};
}

// A native window that did not load is drawn by Kodi's skin instead: say so in the log with the
// QML's file and line and, in a debug build or with debug logging on, on screen.
void ReportNativeFailure(const std::string& name, std::string error)
{
  StringUtils::Replace(error, "\n", " | ");
  CLog::Log(LOGERROR, "QtUi: the native window {} did not load, Kodi's skin draws it: {}", name,
            error);
#ifdef NDEBUG
  if (!CServiceBroker::GetLogging().IsLogLevelLogged(LOGDEBUG))
    return;
#endif
  // the first error, from its file's name: "Home.qml:12 Expected ...", where as the heading
  std::string first = error.substr(0, error.find(" | "));
  if (const size_t slash = first.rfind('/', first.find(".qml:")); slash != std::string::npos)
    first.erase(0, slash + 1);
  const size_t space = first.find(' ');
  std::string where = first.substr(0, space);
  StringUtils::TrimRight(where, ":");
  const std::string what = space == std::string::npos ? std::string() : first.substr(space + 1);
  CGUIDialogKaiToast::QueueNotification(CGUIDialogKaiToast::Error, where, what, 15000, false);
}

std::shared_ptr<const SubtitleLook> MakeLook(
    const std::shared_ptr<const OVERLAY::SSubtitleContent>& content)
{
  auto look = std::make_shared<SubtitleLook>();
  look->owner = content;
  if (!content->rgba.empty())
  {
    look->width = content->width;
    look->height = content->height;
    look->argb = content->rgba.data();
  }
  for (const OVERLAY::SQuads& page : content->pages)
  {
    SubtitleLook::Atlas atlas{page.size_x, page.size_y, page.texture.data(), {}};
    atlas.glyphs.reserve(page.quad.size());
    for (const OVERLAY::SQuad& q : page.quad)
      atlas.glyphs.push_back({q.u, q.v, q.x, q.y, q.w, q.h, q.r, q.g, q.b, q.a});
    look->atlases.push_back(std::move(atlas));
  }
  return look;
}

} // namespace

//! Hands the pages Qt's thread draws to the window system.
class CQtUi::CPagePublisher : public IPagePresenter
{
public:
  CPagePublisher(CQtUiHost& host, KODI::WINDOWING::IGuiPageSink& sink)
    : m_host(host), m_sink(sink), m_modeNs(sink.ModeCommittedNs())
  {
  }

  void NextPresentation(int64_t& timeNs, int64_t& periodNs) override
  {
    if (!m_sink.NextPageTime(timeNs, periodNs))
    {
      periodNs = 16'666'667;
      timeNs = SteadyNs() + periodNs;
    }
    m_periodNs = periodNs;
  }

#ifdef HAVE_DEBUG_TOOLS
  void FirstPageAimed(int64_t timeNs, int64_t chosenNs, int64_t nextNs, int64_t leadNs) override
  {
    if (CFrameStats::Enabled())
      CLog::Log(LOGINFO, "QtUi: first page for {:.3f} ms: aimed {:.1f}, next presentation {:.1f}, "
                "lead {:.1f}",
                timeNs / 1e6, (chosenNs - timeNs) / 1e6, (nextNs - timeNs) / 1e6, leadNs / 1e6);
  }

  void PageReaimed(int64_t timeNs, int64_t aimedNs, int64_t startNs, int64_t costNs) override
  {
    if (CFrameStats::Enabled())
      CLog::Log(LOGINFO, "QtUi: page for {:.3f} ms re-aimed from {:.3f} ms: begun {:.1f} ahead of "
                "it, expected cost {:.1f}",
                timeNs / 1e6, aimedNs / 1e6, (aimedNs - startNs) / 1e6, costNs / 1e6);
  }
#endif

  void Publish(CQtUiBuffer buffer, int64_t timeNs, int64_t startNs, bool empty) override
  {
    const BufferInfo& info = buffer.Info();
    KODI::WINDOWING::IGuiPageSink::Page page;
    page.bufferId = info.id;
    page.width = info.width;
    page.height = info.height;
    page.format = info.format;
    page.modifier = info.modifier;
    page.planeCount = info.planeCount;
    for (uint32_t i = 0; i < info.planeCount && i < 4; ++i)
      page.planes[i] = {info.planes[i].fd, info.planes[i].offset, info.planes[i].stride};
    page.fenceFd = buffer.DupFence();
    page.targetNs = timeNs;
    page.empty = empty;
    page.hold = std::make_shared<CQtUiBuffer>(std::move(buffer));
    auto times = std::make_shared<STimes>();
    times->key = m_keyNs.exchange(0);
    times->start = startNs;
    times->published = SteadyNs();
    if (CFrameStats::Enabled())
      times->fence = static_cast<CQtUiBuffer*>(page.hold.get())->DupFence();
    page.taken = [this, times]
    {
      times->taken = SteadyNs();
      m_host.PageTaken();
    };
    page.decided = [this, times, timeNs, periodNs = m_periodNs,
                    hold = page.hold](bool shown, int64_t shownNs)
    {
      if (shown)
      {
        std::lock_guard lock(m_shownLock);
        m_shown = *std::static_pointer_cast<CQtUiBuffer>(hold);
      }
      if (!times->taken)
        m_host.PageTaken();
      const bool late = shown && shownNs - timeNs > periodNs / 2;
      int64_t modeNs = 0;
      const bool settling = Settling(timeNs, late || !shown, modeNs);
      m_host.PageShown(shown, late, timeNs, shownNs, false, settling);
      if (CFrameStats::Enabled())
      {
        // relative to the presentation the page was drawn for
        const int64_t drawnNs = times->fence < 0 ? times->published : SignalledAtNs(times->fence);
        // taken: when the presenter took it for its commit
        CLog::Log(LOGINFO,
                  "QtUi: page for {:.3f} ms: begun {:.1f}, published {:.1f}, drawn {}, {}, taken {}",
                  timeNs / 1e6, (times->start - timeNs) / 1e6, (times->published - timeNs) / 1e6,
                  drawnNs ? StringUtils::Format("{:.1f}", (drawnNs - timeNs) / 1e6)
                          : std::string("not yet"),
                  shown ? StringUtils::Format("shown {:.1f}", (shownNs - timeNs) / 1e6)
                        : std::string("dropped"),
                  times->taken ? StringUtils::Format("{:.1f}", (times->taken - timeNs) / 1e6)
                               : std::string("not"));
      }
      if ((late || !shown) && CFrameStats::Enabled())
        CLog::Log(LOGINFO,
                  "QtUi: page for {:.3f} ms {}: drawn from {:.1f} ms before it, published {:.1f}{}",
                  timeNs / 1e6,
                  shown ? StringUtils::Format("shown {:.1f} ms late", (shownNs - timeNs) / 1e6)
                        : std::string("dropped"),
                  (timeNs - times->start) / 1e6, (timeNs - times->published) / 1e6,
                  settling ? StringUtils::Format(", {:.1f} ms after a mode commit",
                                                 (timeNs - modeNs) / 1e6)
                           : std::string());
      if (shown && times->key)
        CLog::Log(LOGINFO,
                  "QtUi: key to page shown {:.1f} ms: drawn from {:.1f}, published {:.1f}, taken "
                  "{:.1f}, committed {:.1f}, vertical blank {:.1f}",
                  (SteadyNs() - times->key) / 1e6, (times->start - times->key) / 1e6,
                  (times->published - times->key) / 1e6, (times->taken - times->key) / 1e6,
                  (SteadyNs() - times->key) / 1e6, (shownNs - times->key) / 1e6);
    };
    if (!m_sink.PublishPage(std::move(page)))
    {
      m_host.PageTaken();
      m_host.PageShown(false, false, timeNs, 0, true);
    }
  }

  //! KODI_FRAME_STATS: the scene took a key pressed at \p ns; the next page shows it.
  void KeyTaken(int64_t ns) { m_keyNs = ns; }

  //! The page shown last, held.
  CQtUiBuffer Shown()
  {
    std::lock_guard lock(m_shownLock);
    return m_shown;
  }
  void ForgetShown()
  {
    std::lock_guard lock(m_shownLock);
    m_shown.Reset();
  }

private:
  //! At most this long after a mode change: a page decided later is not the presenter's first
  //! after it (a mode change at a start, then nothing until the OSD).
  static constexpr int64_t MODE_SETTLING_NS = 1'000'000'000;

  /*!
   * \brief Whether a decided page drawn for \p timeNs, \p missed or not, is counted as settling:
   * the first commits after a mode change can miss their refresh while the display re-locks to
   * the new signal anyway. Each mode change makes the next two decided pages, whatever their
   * fate, the ones that can be.
   */
  bool Settling(int64_t timeNs, bool missed, int64_t& modeNs)
  {
    modeNs = m_sink.ModeCommittedNs();
    std::lock_guard lock(m_settlingLock);
    if (modeNs != m_modeNs)
    {
      m_modeNs = modeNs;
      m_settlingLeft = 2;
    }
    if (m_settlingLeft == 0)
      return false;
    --m_settlingLeft;
    return missed && timeNs >= modeNs && timeNs - modeNs <= MODE_SETTLING_NS;
  }

  //! Of a page, from SteadyNs()
  struct STimes
  {
    ~STimes()
    {
      if (fence >= 0)
        close(fence);
    }
    int64_t key{0}; //!< of the key it shows first, if any
    int64_t start{0};
    int64_t published{0};
    std::atomic<int64_t> taken{0};
    int fence{-1}; //!< KODI_FRAME_STATS: render-done
  };

  CQtUiHost& m_host;
  KODI::WINDOWING::IGuiPageSink& m_sink;
  std::atomic<int64_t> m_keyNs{0};
  int64_t m_periodNs{16'666'667};
  std::mutex m_shownLock;
  CQtUiBuffer m_shown;
  std::mutex m_settlingLock;
  int64_t m_modeNs{0}; //!< the mode change the pages last decided came after
  int m_settlingLeft{0};
};

CQtUi::CQtUi(CGUIWindowManager& windowManager)
  : m_windowManager(windowManager),
    m_backend(std::make_unique<CGuilibBackend>(windowManager)),
    m_threading(
        []
        {
          const char* value = std::getenv("KODI_QTUI_THREAD");
          const std::string mode = value ? value : "";
          if (mode == "0")
            return Threading::Off;
          if (mode == "gl")
            return Threading::Gl;
          return Threading::Vulkan;
        }())
{
}

CQtUi::~CQtUi() = default;

namespace
{
// The taps may still hold it while the application shuts down: never destroyed.
CEarlyKeys& EarlyKeys()
{
  static auto* early = new CEarlyKeys;
  return *early;
}
} // namespace

void CQtUi::LoadSkin()
{
  m_skinDir.clear();
  m_nativeDir.clear();
  m_qmlNames.clear();
  m_nativeNames.clear();
  m_nativeWhen.clear();

  const char* env = std::getenv("QTUI_SKIN_DIR");
  const std::string dir =
      env && *env ? env : CSpecialProtocol::TranslatePath("special://skin/qml");

  const auto scan = [](const std::filesystem::path& dir,
                       std::unordered_map<std::string, std::string>& names)
  {
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(dir, error))
    {
      if (entry.path().extension() != ".qml" || !entry.is_regular_file(error))
        continue;
      const std::string name = entry.path().stem().string();
      names.emplace(StringUtils::ToLower(name), name);
    }
  };
  scan(dir, m_qmlNames);
  // A skin's own native/ is its set of native windows, whole; without one, Kodi's for the skin.
  std::filesystem::path native = std::filesystem::path(dir) / "native";
  scan(native, m_nativeNames);
  const auto gui = CServiceBroker::GetGUI();
  const auto skin = gui ? gui->GetSkinInfo() : nullptr;
  if (m_nativeNames.empty() && skin)
  {
    native = CSpecialProtocol::TranslatePath("special://xbmc/qtui/native/" + skin->ID());
    scan(native, m_nativeNames);
  }
  for (const auto& [lower, name] : m_nativeNames)
  {
    std::string condition = NativeCondition(native / (name + ".qml"));
    if (!condition.empty())
      m_nativeWhen.emplace(lower, std::move(condition));
  }
  if (m_qmlNames.empty() && m_nativeNames.empty())
    return;

  CLog::Log(LOGINFO, "QtUi: {} windows in {}, {} native in {}", m_qmlNames.size(), dir,
            m_nativeNames.size(), native.string());
  m_skinDir = dir;
  m_nativeDir = native.string();
  m_backend->LoadSkin();
  if (m_host && !m_hostFailed)
    m_host->SetSkinDir(m_skinDir, m_nativeDir);
}

void CQtUi::UnloadSkin()
{
  Reset();
  m_failedNames.clear();
  // the reloaded skin numbers its settings anew
  m_offCondition.reset();
  m_nativeOffCondition.reset();
  m_backend->UnloadSkin();
  m_skinDir.clear();
  m_nativeDir.clear();
  m_qmlNames.clear();
  m_nativeNames.clear();
  m_nativeWhen.clear();
  m_toPrepare.clear();
}

void CQtUi::Reset()
{
  if (m_host && !m_hostFailed)
  {
    m_backend->BeginFrame();
    m_host->DestroyAllWindows();
    m_host->SetInputWindow(0);
  }
  m_windows.clear();
  m_order.clear();
  m_inputWindow = -1;
}

void CQtUi::Destroy()
{
  StopPublishing();
  UnloadSkin();
  m_drawn.Reset();
  m_import.reset();
  m_publisher.reset();
  m_host.reset();
}

bool CQtUi::CreateHost()
{
  if (m_host)
    return !m_hostFailed;

  SetLogSink([](LogLevel level, const std::string& message)
             { CLog::Log(level == LogLevel::ERROR ? LOGERROR : LOGWARNING, "QtUi: {}", message); });

  const RESOLUTION_INFO res = CServiceBroker::GetWinSystem()->GetGfxContext().GetResInfo();
  const auto newHost = [&]
  {
    m_host = std::make_unique<CQtUiHost>();
    m_host->SetDevicePixelRatio(DevicePixelRatio(res));
    m_host->SetNativeWindowsEnabled(!m_nativeOff);
  };
  const auto name = [](Threading threading)
  {
    return threading == Threading::Vulkan ? "threaded Vulkan"
           : threading == Threading::Gl   ? "threaded OpenGL ES"
                                          : "unthreaded OpenGL ES";
  };
  newHost();
  while (m_threading != Threading::Off ? !InitializeThreaded(res.iWidth, res.iHeight)
                                       : !m_host->Initialize(eglGetCurrentDisplay(),
                                                             eglGetCurrentContext(), res.iWidth,
                                                             res.iHeight, m_backend.get()))
  {
    const Threading next = m_threading == Threading::Vulkan ? Threading::Gl : Threading::Off;
    if (m_threading == Threading::Off || (next == Threading::Off && m_host->HasApplication()))
    {
      CLog::Log(LOGERROR, "QtUi: {} failed ({}){}", name(m_threading), m_host->GetError(),
                m_threading == Threading::Off ? "" : "; Qt started on its thread, so stays there");
      // Qt's application object cannot be created a second time; keep what exists.
      m_hostFailed = true;
      return false;
    }
    CLog::Log(LOGWARNING, "QtUi: {} not available ({}), {} instead", name(m_threading),
              m_host->GetError(), name(next));
    // Vulkan's host gives OpenGL ES its thread; unthreaded, Qt starts on this one.
    if (next == Threading::Off)
      newHost();
    m_threading = next;
  }

  CLog::Log(LOGINFO, "QtUi: scene at {}x{}, {}", res.iWidth, res.iHeight, name(m_threading));
  m_host->SetSkinDir(m_skinDir, m_nativeDir);
  return true;
}

bool CQtUi::InitializeThreaded(int width, int height)
{
  VulkanOptions options;
  options.eglDisplay = eglGetCurrentDisplay();
  // one buffer on screen, one being committed, one queued, one drawn into
  options.bufferCount = 4;
  m_sink = CServiceBroker::GetWinSystem()->GetGuiPageSink();
  if (m_sink)
  {
    options.modifiers = m_sink->ScanoutModifiers(DRM_FORMAT_ABGR8888);
    options.requireScanout = true;
    options.consumersOptional = true;
  }

  m_host->SetThreaded(true);
  if (m_threading == Threading::Vulkan)
  {
    options.drmFd = OpenRenderNode(options.eglDisplay);
    const bool initialized = m_host->InitializeVulkan(options, width, height, m_backend.get());
    if (options.drmFd >= 0)
      close(options.drmFd);
    if (!initialized)
      return false;
  }
  else
  {
    m_host->SetBufferOptions(options);
    if (!m_host->Initialize(options.eglDisplay, eglGetCurrentContext(), width, height,
                            m_backend.get()))
      return false;
  }

  const VulkanInfo info = m_host->GetVulkanInfo();
  m_scanout = m_sink && info.scanout;
  CLog::Log(LOGINFO, "QtUi: threaded, {}, {} buffers of {} ({} planes){}{}", info.device,
            info.bufferCount, info.modifierName, info.planeCount,
            m_scanout ? ", scanned out" : "",
            info.layoutWhy.empty() ? "" : ", " + info.layoutWhy);
  if (m_sink && !m_scanout)
    CLog::Log(LOGWARNING,
              "QtUi: the GUI plane scans out none of the layouts the renderer draws into "
              "(plane: {}): {}; the main loop shows the scene",
              ModifierList(options.modifiers), info.consumersMissed);
  m_import = std::make_unique<CQtUiGlImport>(options.eglDisplay);
  if (m_scanout)
    m_publisher = std::make_unique<CPagePublisher>(*m_host, *m_sink);
  return true;
}

bool CQtUi::UpdatePublishing()
{
  // Only while Qt shows every window guilib renders and nothing is drawn below it.
  bool opening = false;
  const bool all = CGUIControl::s_qtBelowScene == 0 &&
                   std::ranges::all_of(m_rendered,
                                       [this, &opening](const CGUIWindow* window)
                                       {
                                         const auto it =
                                             std::ranges::find(m_windows, window, &Window::window);
                                         if (it == m_windows.end() || it->name.empty())
                                           return false;
                                         // seen first this frame, Qt opens it in the next
                                         opening |= !it->open;
                                         return true;
                                       });
  if (m_publishing)
  {
    if (!all || (m_order.empty() && !opening) || !m_sink->PagesOpen())
    {
      StopPublishing();
      return false;
    }
    // the shown page stays until Qt draws the windows it opens
    return opening;
  }
  const RESOLUTION_INFO res = CServiceBroker::GetWinSystem()->GetGfxContext().GetResInfo();
  if (!all || opening || m_order.empty() || !m_publisher ||
      !m_sink->OpenPages(static_cast<uint32_t>(res.iWidth), static_cast<uint32_t>(res.iHeight)))
    return false;
  if (!m_host->StartPresenting(m_publisher.get()))
  {
    m_sink->ClosePages();
    return false;
  }
  m_publishing = true;
  m_drawn.Reset();
  m_drawnTexture = 0;
  return false;
}

void CQtUi::TakeSubtitles()
{
  const auto entry = std::ranges::find(m_windows, WINDOW_FULLSCREEN_VIDEO, &Window::id);
  const auto& appPlayer = CServiceBroker::GetAppComponents().GetComponent<CApplicationPlayer>();
  SubtitleState state;
  OVERLAY::SSubtitleFrame frame;
  if (entry != m_windows.end() && entry->open && appPlayer->TakeSubtitles(frame))
  {
    m_subtitlesTaken = true;
    state.drawn = m_publishing;
    const CGraphicContext& gfx = CServiceBroker::GetWinSystem()->GetGfxContext();
    state.screenWidth = static_cast<float>(gfx.GetWidth());
    state.screenHeight = static_cast<float>(gfx.GetHeight());
    decltype(m_subtitleLooks) looks;
    for (const OVERLAY::SSubtitlePlaced& item : frame.items)
    {
      std::shared_ptr<const SubtitleLook>& look = looks[item.content.get()];
      if (const auto it = m_subtitleLooks.find(item.content.get()); it != m_subtitleLooks.end())
        look = it->second;
      else if (!look)
        look = MakeLook(item.content);
      state.items.push_back({look, item.x, item.y, item.width, item.height});
    }
    m_subtitleLooks.swap(looks);
  }
  else
  {
    if (m_subtitlesTaken)
      appPlayer->LeaveSubtitles();
    m_subtitlesTaken = false;
    m_subtitleLooks.clear();
  }
  if (const bool inScene = m_subtitlesTaken && state.drawn; inScene != m_subtitlesInScene)
  {
    m_subtitlesInScene = inScene;
    CLog::Log(LOGINFO, "QtUi: the {} draws the subtitles", inScene ? "scene" : "main loop");
  }
  m_backend->SetSubtitles(std::move(state));
}

void CQtUi::StopPublishing()
{
  if (!m_publishing)
    return;
  StopEarlyKeys();
  m_host->StopPresenting();
  m_sink->ClosePages();
  m_publisher->ForgetShown();
  m_publishing = false;
  m_windowManager.MarkDirty();
}

std::string CQtUi::FindQmlName(const CGUIWindow& window,
                               bool& native,
                               std::shared_ptr<INFO::InfoBool>* when) const
{
  native = false;
  // the pointer has to follow the mouse without the scene's latency
  if (window.GetID() == WINDOW_DIALOG_POINTER)
    return {};

  const std::string xmlFile = window.GetProperty("xmlfile").asString();
  // add-on windows name their XML by path, which is the skin's only if the skin provides it
  if (xmlFile.find('/') != std::string::npos)
  {
    const auto skin = CServiceBroker::GetGUI()->GetSkinInfo();
    if (!skin || !URIUtils::PathHasParent(xmlFile, skin->Path()))
      return {};
  }

  std::string name = URIUtils::GetFileName(xmlFile);
  URIUtils::RemoveExtension(name);
  // guilib finds a window's XML file in lower case too
  StringUtils::ToLower(name);
  // as CQtUiHost chooses between the two
  const std::string* found = nullptr;
  if (const auto it = m_nativeNames.find(name); !m_nativeOff && it != m_nativeNames.end())
  {
    found = &it->second;
    native = true;
    if (const auto condition = m_nativeWhen.find(name); condition != m_nativeWhen.end())
    {
      auto info = CServiceBroker::GetGUI()->GetInfoManager().Register(condition->second,
                                                                      window.GetID());
      native = info->Get(window.GetID());
      // switching needs the converted QML to switch to
      const auto converted = m_qmlNames.find(name);
      if (converted == m_qmlNames.end())
        native = true;
      else if (when)
        *when = std::move(info);
      if (!native)
        found = &converted->second;
    }
  }
  else if (const auto it2 = m_qmlNames.find(name); it2 != m_qmlNames.end())
    found = &it2->second;
  if (!found || m_failedNames.contains(*found))
  {
    native = false;
    return {};
  }
  return *found;
}

bool CQtUi::IsOff()
{
  // a skin setting hands every window back to guilib, to compare the two
  if (!m_offCondition)
    m_offCondition =
        CServiceBroker::GetGUI()->GetInfoManager().Register("Skin.HasSetting(QtUiOff)");
  return m_offCondition->Get(INFO::DEFAULT_CONTEXT);
}

bool CQtUi::IsNativeOff()
{
  // hands native windows over to their converted QML, or to guilib, to compare the two tiers
  if (!m_nativeOffCondition)
    m_nativeOffCondition =
        CServiceBroker::GetGUI()->GetInfoManager().Register("Skin.HasSetting(QtUiNativeOff)");
  return m_nativeOffCondition->Get(INFO::DEFAULT_CONTEXT);
}

CQtUi::Window* CQtUi::FindEntry(const CGUIWindow& window)
{
  const auto it = std::ranges::find(m_windows, &window, &Window::window);
  return it != m_windows.end() && it->id == window.GetID() ? &*it : nullptr;
}

CQtUi::Kind CQtUi::KindOf(const CGUIWindow& window)
{
  if (m_skinDir.empty() || m_hostFailed || IsOff())
    return Kind::None;
  bool native;
  if (const Window* entry = FindEntry(window))
  {
    if (entry->name.empty())
      return Kind::None;
    native = entry->native;
  }
  else if (FindQmlName(window, native).empty())
    return Kind::None;
  return native ? Kind::Native : Kind::Converted;
}

bool CQtUi::DrawsWindow(const CGUIWindow& window)
{
  return KindOf(window) != Kind::None;
}

bool CQtUi::IsNative(const CGUIWindow& window)
{
  return KindOf(window) == Kind::Native;
}

bool CQtUi::IsClosing(const CGUIWindow& window)
{
  const Window* entry = FindEntry(window);
  // not yet seen closing by Process(), or its transition still running
  return entry && entry->native && entry->open && !entry->closed;
}

void CQtUi::PrepareWindow(CGUIWindow& window)
{
  const std::string xmlFile = window.GetProperty("xmlfile").asString();
  if (m_skinDir.empty() || xmlFile.find('/') != std::string::npos || IsOff() || IsNativeOff() ||
      window.GetLoadType() != CGUIWindow::KEEP_IN_MEMORY)
    return;
  std::string name = URIUtils::GetFileName(xmlFile);
  URIUtils::RemoveExtension(name);
  StringUtils::ToLower(name);
  const auto it = m_nativeNames.find(name);
  if (it == m_nativeNames.end())
    return;
  // its controls are read while it is open
  window.Initialize();
  m_toPrepare.emplace_back(window.GetID(), it->second);
}

bool CQtUi::OnAction(const CGUIWindow& window, const CAction& action)
{
  if (!m_host || m_hostFailed || action.IsMouse() || action.IsGesture())
    return false;
  const Window* entry = FindEntry(window);
  if (!entry || !entry->native || !entry->open || entry->closing || !entry->takesKeys)
  {
    m_host->KeyArrived();
    return false;
  }

  CEarlyKeys& early = EarlyKeys();
  if (early.Answered(entry->id, action.GetID()))
  {
    m_backend->RunMoves();
    return true;
  }

  // guilib's choice of the window that takes the action wins over the one Process() last saw
  SetInputWindow(entry->id);
  m_backend->BeginFrame();
  std::string text;
  if (action.GetUnicode())
    g_charsetConverter.wToUTF8(std::wstring(1, action.GetUnicode()), text);
  const int64_t keyNs = SteadyNs();
  const bool taken = m_host->SendAction(KeyOf(action.GetID()), action.GetID(), action.GetName(),
                                        action.GetHoldTime() > 0, action.GetHoldTime(), text);
  early.Delivered(entry->id, action.GetID(), taken);
  m_backend->RunMoves();
  if (CFrameStats::Enabled())
  {
    // from when the key came in, where the early keys saw it
    const auto tapped = early.TappedAt();
    const int64_t tappedNs = tapped ? NsOf(*tapped) : keyNs;
    CLog::Log(LOGINFO, "QtUi: key {} at {:.3f} ms, in the scene after {:.1f} ms", action.GetID(),
              tappedNs / 1e6, (SteadyNs() - tappedNs) / 1e6);
    if (m_publisher && m_publishing)
      m_publisher->KeyTaken(tappedNs);
  }
  return taken;
}

void CQtUi::SetInputWindow(int windowId)
{
  if (windowId == m_inputWindow)
    return;
  m_inputWindow = windowId;
  m_earlyKeysWindow = -1;
  m_host->SetInputWindow(windowId);
}

// Keys reach the early path only while a native window that takes them gets the keymap's and the
// actions, and nothing else takes keys first.
void CQtUi::UpdateEarlyKeys()
{
#ifdef HAVE_DEBUG_TOOLS
  // Debug: QTUI_EARLY_KEYS=observe compares the keys with the main loop's and answers none;
  // QTUI_EARLY_KEYS=off leaves every key to the main loop, unseen.
  static const std::string mode = []
  {
    const char* value = std::getenv("QTUI_EARLY_KEYS");
    return std::string(value ? value : "");
  }();
  if (mode == "off")
  {
    static constexpr const char* SWITCHED_OFF = "QTUI_EARLY_KEYS=off";
    if (m_earlyKeysOff != SWITCHED_OFF)
    {
      m_earlyKeysOff = SWITCHED_OFF;
      CLog::Log(LOGINFO, "QtUi: early keys off: {}", SWITCHED_OFF);
    }
    return;
  }
#else
  constexpr std::string_view mode;
#endif
  CEarlyKeys& early = EarlyKeys();
  const int keymapWindow = m_windowManager.GetActiveWindowOrDialog();
  const auto entry = std::ranges::find(m_windows, m_inputWindow, &Window::id);
  const char* off = nullptr;
  if (!m_publishing)
    off = "not publishing";
  else if (keymapWindow != m_inputWindow)
    off = "keymap window is not the input window";
  else if (entry == m_windows.end() || !entry->native || !entry->open || entry->closing)
    off = "not an open native window";
  bool on = !off;
  if (on && m_earlyKeysWindow != m_inputWindow)
  {
    m_earlyKeysWindow = m_inputWindow;
    // Debug: QTUI_EARLY_OBSERVE_ALL=1 observes the keys of every native window.
    static const bool all = [] {
#ifdef HAVE_DEBUG_TOOLS
      const char* value = std::getenv("QTUI_EARLY_OBSERVE_ALL");
      return value && std::string(value) == "1";
#else
      return false;
#endif
    }();
    const bool takes = m_host->TakesEarlyKeys(m_inputWindow);
    m_earlyKeys = all || takes;
    m_earlyAnswers = takes && mode != "observe";
  }
  if (on)
  {
    const auto power =
        CServiceBroker::GetAppComponents().GetComponent<CApplicationPowerHandling>();
    if (!m_earlyKeys)
      off = "the window does not take them";
    else if (power->IsInScreenSaver() || power->IsDPMSActive())
      off = "screensaver";
    else if (CServiceBroker::GetInputManager().HasKeyboardDriverHandlers())
      off = "a keyboard driver handler";
    on = !off;
  }
  const bool answering = on && m_earlyAnswers;
  if (off != m_earlyKeysOff || answering != m_earlyAnswering)
  {
    m_earlyKeysOff = off;
    CLog::Log(LOGINFO, "QtUi: early keys {} in window {}{}",
              answering ? "answered" : on ? "observed" : "off", m_inputWindow,
              off ? StringUtils::Format(": {}", off) : "");
  }
  if (on != early.IsOn() || answering != m_earlyAnswering)
  {
    m_earlyAnswering = answering;
    if (on)
    {
      if (!early.IsOn())
        m_host->SetEarlyWork([&early] { early.Process(); });
      CQtUiHost* host = m_host.get();
      CEarlyKeys::AnswerFunction answer;
      if (answering)
        answer = [this, host](int windowId, int actionId, unsigned int holdTime,
                              std::chrono::steady_clock::time_point tapped)
        {
          // the scene already has another input window: Kodi's to say which window gets it
          const bool taken =
              host->GetInputWindow() == windowId &&
              host->SendAction(KeyOf(actionId), actionId, {}, holdTime > 0, holdTime, {}, true);
          if (CFrameStats::Enabled())
          {
            CLog::Log(LOGINFO, "QtUi: key {} at {:.3f} ms, answered early after {:.1f} ms{}",
                      actionId, NsOf(tapped) / 1e6, (SteadyNs() - NsOf(tapped)) / 1e6,
                      taken ? "" : ", declined");
            if (taken && m_publisher)
              m_publisher->KeyTaken(NsOf(tapped));
          }
          return taken;
        };
      early.SetOn([host] { host->WakeEarly(); }, std::move(answer),
                  [host] { host->Sync(); });
    }
    else
      early.SetOn({});
  }
  early.Update(keymapWindow, m_inputWindow);
}

void CQtUi::StopEarlyKeys()
{
  if (!EarlyKeys().IsOn())
    return;
  EarlyKeys().SetOn({});
  m_earlyAnswering = false;
  m_host->SetEarlyWork(nullptr);
}

bool CQtUi::Process(CGUIWindow* activeWindow,
                    const std::vector<std::shared_ptr<CGUIWindow>>& dialogs,
                    unsigned int currentTime)
{
  if (m_skinDir.empty() || m_hostFailed)
    return false;

  if (IsOff())
  {
    if (m_windows.empty())
      return false;
    // guilib draws every window now: its frames, not Qt's last page, are shown
    StopPublishing();
    Reset();
    return true;
  }

  // A workaround: Mesa's amdgpu driver destroys the buffers its cache holds (the video
  // decoder's, about 290 MB at 4K) only when it frees another one 0.5 s or more after them,
  // and while Qt draws the menus Kodi's GL frees none. So it frees one, 5 s after video.
  const auto now = std::chrono::steady_clock::now();
  if (CServiceBroker::GetAppComponents().GetComponent<CApplicationPlayer>()->IsPlayingVideo())
    m_freeDriverBufferAt = now + std::chrono::seconds(5);
  else if (m_freeDriverBufferAt != std::chrono::steady_clock::time_point{} &&
           now >= m_freeDriverBufferAt)
  {
    FreeDriverBuffer();
    m_freeDriverBufferAt = {};
  }

  bool changed = false;
  if (const bool nativeOff = IsNativeOff(); nativeOff != m_nativeOff)
  {
    m_nativeOff = nativeOff;
    Reset();
    if (m_host)
      m_host->SetNativeWindowsEnabled(!nativeOff);
    changed = true;
  }

  if (m_host)
  {
    const RESOLUTION_INFO res = CServiceBroker::GetWinSystem()->GetGfxContext().GetResInfo();
    if (m_host->Resize(res.iWidth, res.iHeight))
    {
      CLog::Log(LOGINFO, "QtUi: scene at {}x{}", res.iWidth, res.iHeight);
      m_host->SetDevicePixelRatio(DevicePixelRatio(res));
      // windows are placed for the output size when they open
      Reset();
    }
  }

  m_rendered.clear();
  if (activeWindow)
    m_rendered.push_back(activeWindow);
  for (const auto& dialog : dialogs)
  {
    if (dialog->IsDialogRunning())
      m_rendered.push_back(dialog.get());
  }

  m_backend->BeginFrame();
  m_backend->TrackFrame(currentTime, activeWindow, m_rendered);

  std::erase_if(m_windows,
                [this, &changed](const Window& entry)
                {
                  if (std::ranges::find(m_rendered, entry.window) != m_rendered.end())
                    return false;
                  if (entry.open)
                  {
                    m_host->DestroyWindow(entry.id);
                    changed = true;
                  }
                  m_backend->SetVideoArea(entry.id, 0, 0, 0, 0);
                  return true;
                });

  std::vector<int>& order = m_nextOrder;
  order.clear();
  for (CGUIWindow* window : m_rendered)
  {
    auto it = std::ranges::find(m_windows, window, &Window::window);
    if (it == m_windows.end())
    {
      bool native;
      std::shared_ptr<INFO::InfoBool> when;
      std::string name = FindQmlName(*window, native, &when);
      Window entry{};
      entry.window = window;
      entry.id = window->GetID();
      entry.name = std::move(name);
      entry.native = native;
      entry.when = std::move(when);
      entry.bound = ViewBindCount(entry.id);
      it = m_windows.insert(it, std::move(entry));
    }
    Window& entry = *it;
    if (entry.name.empty())
      continue;

    // the window's content decides again whenever its view is given items
    if (entry.when && entry.open && !entry.closing)
    {
      if (const uint32_t bound = ViewBindCount(entry.id); bound != entry.bound)
      {
        entry.bound = bound;
        if (const bool native = entry.when->Get(entry.id); native != entry.native)
        {
          m_host->DestroyWindow(entry.id);
          entry.open = false;
          entry.native = native;
          changed = true;
        }
      }
    }

    const bool closing = window->IsAnimating(ANIM_TYPE_WINDOW_CLOSE);
    if (entry.open && entry.closing && !closing)
    {
      // opened again before its close animation ended: a native window turns its
      // transition around
      if (entry.native)
      {
        m_host->OpenWindow(entry.id, entry.name);
        entry.closing = false;
        entry.closed = false;
        m_inputWindow = -1;
        changed = true;
      }
      else
      {
        m_host->DestroyWindow(entry.id);
        entry.open = false;
      }
    }
    if (!entry.open && entry.pending)
    {
      entry.pending = false;
      changed = true;
      continue;
    }
    if (!entry.open)
    {
      if (!CreateHost())
        return false;
      if (!m_host->HasWindow(entry.name))
      {
        entry.name.clear();
        continue;
      }
      if (!m_host->OpenWindow(entry.id, entry.name, entry.native))
      {
        if (entry.native && m_host->IsNativeWindow(entry.name))
          ReportNativeFailure(entry.name, m_host->GetError());
        else
          CLog::Log(LOGERROR, "QtUi: {}: {}", entry.name, m_host->GetError());
        m_failedNames.insert(entry.name);
        entry.name.clear();
        continue;
      }
      entry.native = entry.native && m_host->IsNativeWindow(entry.name);
      entry.takesKeys = !entry.native || m_host->TakesKeys(entry.id);
      entry.open = true;
      entry.closing = false;
      entry.closed = false;
      // opening a native window makes it the host's input window
      if (entry.native && entry.takesKeys)
        m_inputWindow = -1;
      changed = true;
    }
    if (closing && !entry.closing)
    {
      m_host->CloseWindow(entry.id);
      entry.closing = true;
      if (entry.native)
      {
        entry.closeStart = std::chrono::steady_clock::now();
        // guilib finishes closing it after a frame it renders
        changed = true;
      }
    }
    order.push_back(entry.id);
  }

  if (order != m_order)
  {
    m_host->SetWindowOrder(order);
    m_order.swap(order);
    changed = true;
  }

  const bool videoDirty = UpdateVideoArea(activeWindow);
  if (!m_host)
    return changed || videoDirty;

  // the window guilib hands actions to: the topmost modal dialog, else the active window
  int inputWindow = m_windowManager.GetTopmostModalDialog(true);
  // A native one that takes no keys leaves them with the window under it, while that one stays;
  // whether it takes them is known once it is open.
  if (const auto top = std::ranges::find(m_windows, inputWindow, &Window::id);
      top != m_windows.end() && top->native && !top->name.empty() &&
      (!top->open || !top->takesKeys))
    inputWindow = m_inputWindow != inputWindow && m_windowManager.IsWindowActive(m_inputWindow)
                      ? m_inputWindow
                      : WINDOW_INVALID;
  if (inputWindow == WINDOW_INVALID)
    inputWindow = activeWindow ? activeWindow->GetID() : 0;
  SetInputWindow(inputWindow);

  if (m_threading != Threading::Off)
  {
    const bool held = UpdatePublishing();
    UpdateEarlyKeys();
    if (held)
      return true;
  }

  if (m_order.empty() && !changed)
    return videoDirty;

  // what the scene's update would read of the lists, read while the scene draws
  m_backend->PrepareLists();
  TakeSubtitles();
  const auto start = std::chrono::steady_clock::now();
  const bool drew = m_host->Frame(currentTime);
  const auto end = std::chrono::steady_clock::now();
  const auto spent = end - start;
  if (m_threading != Threading::Off && !m_publishing)
  {
    // The newest buffer, held until the next frame: GL has read it by then.
    if (CQtUiBuffer buffer = m_host->AcquireBuffer(); buffer.Serial() != m_drawn.Serial())
    {
      m_drawn = std::move(buffer);
      m_drawnTexture = m_import->Texture(m_drawn);
    }
  }
  else if (m_publishing && m_drawn)
  {
    // drawn for a capture (DrawShownPage())
    m_drawn.Reset();
    m_drawnTexture = 0;
  }

  for (Window& entry : m_windows)
  {
    if (!entry.native || !entry.closing || entry.closed)
      continue;
    const bool timedOut = end - entry.closeStart >= CLOSE_TIMEOUT;
    if (m_host->IsWindowBusy(entry.id) && !timedOut)
      continue;
    if (timedOut)
      CLog::Log(LOGWARNING, "QtUi: {} still busy closing after {} ms", entry.name,
                CLOSE_TIMEOUT.count());
    entry.closed = true;
    changed = true;
  }

  ++m_frames;
  if (drew)
  {
    ++m_draws;
    m_drawTime += spent;
    m_drawTimeMax = std::max(m_drawTimeMax, spent);
  }
  else
    m_idleTime += spent;
  if (m_frames >= STATISTICS_FRAMES)
    LogStatistics();

  // one at a time, once the scene has rested a while
  m_idleFrames = drew || changed ? 0 : m_idleFrames + 1;
  if (m_idleFrames >= PREPARE_AFTER_IDLE_FRAMES && !m_toPrepare.empty() && !m_host->IsPreparing())
  {
    const auto [id, name] = m_toPrepare.back();
    m_toPrepare.pop_back();
    m_host->PrepareWindow(id, name);
    // making one draws nothing, so the rest it needs is counted from here
    m_idleFrames = 0;
  }

  return drew || changed || videoDirty;
}

bool CQtUi::UpdateVideoArea(const CGUIWindow* activeWindow)
{
  // Under a converted or guilib window, guilib's own windows and controls draw the video. Once the
  // presenter has given the output back, the bridge refuses the engine's picture to the main loop
  // here; full-screen video engages the presenter again.
  CRect area;
  const auto appPlayer = CServiceBroker::GetAppComponents().GetComponent<CApplicationPlayer>();
  const Window* active = activeWindow ? FindEntry(*activeWindow) : nullptr;
  if (active && active->native && appPlayer->IsRenderingVideo() &&
      !CServiceBroker::GetWinSystem()->PresenterGaveBack())
  {
    for (auto id = m_order.rbegin(); id != m_order.rend() && area.IsEmpty(); ++id)
    {
      const auto it = std::ranges::find(m_windows, *id, &Window::id);
      if (it != m_windows.end() && it->native && !it->closing)
        area = m_backend->GetVideoArea(*id);
    }
  }
  const bool changed = area != m_videoArea;
  m_videoArea = area;
  m_nativeActive = active && active->native;
  // as CGUIVideoControl::Process(): the GUI pass draws the video, so every frame
  return changed || (!area.IsEmpty() && !appPlayer->IsRenderingVideoLayer() &&
                     !CServiceBroker::GetWinSystem()->CanReuseGuiComposite());
}

void CQtUi::RenderVideo(bool gui) const
{
  auto& components = CServiceBroker::GetAppComponents();
  const auto appPlayer = components.GetComponent<CApplicationPlayer>();
  if (!appPlayer->IsRenderingVideo())
    return;
  // A native window without the video: the engaged presenter is told it is placed nowhere, or
  // it would keep showing it where full-screen video last placed it.
  if (m_videoArea.IsEmpty() &&
      (gui || !m_nativeActive || !CServiceBroker::GetWinSystem()->PresenterEngaged()))
    return;

  CGraphicContext& gfx = CServiceBroker::GetWinSystem()->GetGfxContext();
  gfx.SetRenderingResolution(gfx.GetResInfo(), false);
  gfx.SetViewWindow(m_videoArea.x1, m_videoArea.y1, m_videoArea.x2, m_videoArea.y2);
  TransformMatrix mat;
  gfx.SetTransform(mat, 1.0, 1.0);
  if (!gui)
    appPlayer->Render(false, 255, false);
  else
  {
    if (!appPlayer->IsPausedPlayback())
      components.GetComponent<CApplicationPowerHandling>()->ResetScreenSaver();
    // The video on its own layer, or the HDR composite's, shows through a hole in the GUI.
    if (appPlayer->IsRenderingVideoLayer() || CServiceBroker::GetWinSystem()->IsHdrComposite())
    {
      const CRect old = gfx.GetScissors();
      CRect region = m_videoArea;
      region.Intersect(old);
      gfx.SetScissors(region);
      if (gfx.GetRenderOrder() == RENDER_ORDER_BACK_TO_FRONT)
        CGUITexture::DrawQuad(region, 0x00000000, nullptr, nullptr, -1.0f, false);
      else if (gfx.GetRenderOrder() == RENDER_ORDER_ALL_BACK_TO_FRONT)
        gfx.Clear(0);
      gfx.SetScissors(old);
    }
    if (!appPlayer->IsRenderingVideoLayer())
      appPlayer->Render(false, gfx.MergeAlpha(0xFF000000) >> 24);
  }
  gfx.RemoveTransform();
}

void CQtUi::LogStatistics()
{
  using FloatMs = std::chrono::duration<double, std::milli>;
  const unsigned int idle = m_frames - m_draws;
  CLog::Log(LOGINFO,
            "QtUi: frames={} drawn={} draw_ms_avg={:.3f} draw_ms_max={:.3f} idle_ms_avg={:.4f} "
            "windows={}",
            m_frames, m_draws, m_draws ? FloatMs(m_drawTime).count() / m_draws : 0.0,
            FloatMs(m_drawTimeMax).count(), idle ? FloatMs(m_idleTime).count() / idle : 0.0,
            m_order.size());
  const TextureInfo textures = m_host->GetTextureInfo();
  CLog::Log(LOGINFO, "QtUi: textures {:.1f} MB in {} entries, {} unused",
            textures.bytes / 1048576.0, textures.entries, textures.unused);
  if (m_threading != Threading::Off)
  {
    const PresentInfo info = m_host->GetPresentInfo();
    std::string calls;
    for (const auto& [name, count] : info.unscheduledByName)
      calls += StringUtils::Format(" {}={}", name, count);
    CLog::Log(LOGINFO,
              "QtUi: pages published={} shown={} late={} dropped={} refused={} settling={}, "
              "publishing={}; frames synced without a page: {}; calls outside a rendezvous={}{}",
              info.published, info.shown, info.late, info.dropped, info.refused, info.settling,
              m_publishing,
              info.syncedWithoutPage, info.unscheduled, calls);
    std::string first;
    const auto& edges = PresentInfo::FIRST_LEAD_EDGES_MS;
    for (size_t i = 0; i < info.firstAfterStill.size(); ++i)
    {
      const auto& [onTime, late, dropped, nextLate] = info.firstAfterStill[i];
      first += i == 0 ? StringUtils::Format(" <{}", edges[0])
               : i == edges.size() ? StringUtils::Format(" {}+", edges[i - 1])
                                   : StringUtils::Format(" {}-{}", edges[i - 1], edges[i]);
      first += StringUtils::Format(" {}/{}({})/{}", onTime, late, nextLate, dropped);
    }
    CLog::Log(LOGINFO, "QtUi: first pages after a still scene by lead in ms, on time/late (the "
              "next page late too)/dropped:{}; aimed {}, from {} measured", first,
              info.firstLeadNs ? StringUtils::Format("{:.1f} ms ahead", info.firstLeadNs / 1e6)
                               : std::string("by the fixed lead"),
              info.firstMeasured);
    if (const std::string early = EarlyKeys().TakeStatistics(); !early.empty())
      CLog::Log(LOGINFO, "QtUi: early keys {}", early);
#ifdef HAVE_DEBUG_TOOLS
    const VulkanInfo buffers = m_host->GetVulkanInfo();
    CLog::Log(LOGINFO, "QtUi: buffers drawn={} reader_waits={} starved={}", buffers.drawn,
              buffers.readerWaits, buffers.starved);
#endif
  }
  m_frames = 0;
  m_draws = 0;
  m_drawTime = {};
  m_drawTimeMax = {};
  m_idleTime = {};
}

bool CQtUi::IsPresented(const CGUIWindow* window) const
{
  return std::ranges::any_of(m_windows, [window](const Window& entry)
                             { return entry.window == window && entry.open; });
}

void CQtUi::RenderWindow(CGUIWindow& window) const
{
  const auto it = std::ranges::find_if(m_windows, [&window](const Window& entry)
                                       { return entry.window == &window && entry.open; });
  // a native window has no controls that guilib draws
  if (it != m_windows.end() && it->native)
    return;
  CGUIControl::s_qtPresented = it != m_windows.end();
  window.DoRender();
  CGUIControl::s_qtPresented = false;
}

void CQtUi::RenderPass(CGUIWindow* activeWindow,
                       const std::vector<std::shared_ptr<CGUIWindow>>& dialogs) const
{
  // as CGUIWindowManager::RenderPassSingle() and RenderPassDual()
  auto renderList = dialogs;
  std::ranges::stable_sort(renderList, {},
                           [](const std::shared_ptr<CGUIWindow>& window)
                           { return window->GetRenderOrder(); });

  if (activeWindow)
    activeWindow->ClearBackground();

  CGraphicContext& gfx = CServiceBroker::GetWinSystem()->GetGfxContext();
  if (CServiceBroker::GetSettingsComponent()->GetAdvancedSettings()->m_guiFrontToBackRendering)
  {
    gfx.SetRenderOrder(RENDER_ORDER_FRONT_TO_BACK);
    for (auto it = renderList.rbegin(); it != renderList.rend(); ++it)
    {
      if ((*it)->IsDialogRunning())
        RenderWindow(**it);
    }
    if (activeWindow)
      RenderWindow(*activeWindow);
    gfx.SetRenderOrder(RENDER_ORDER_BACK_TO_FRONT);
  }

  RenderVideo(true);

  // the scene goes above the windows it shows, and below the first other dialog above them
  bool presentedBelow = false;
  bool drawn = false;
  if (activeWindow)
  {
    presentedBelow = IsPresented(activeWindow);
    RenderWindow(*activeWindow);
  }
  for (const auto& window : renderList)
  {
    if (!window->IsDialogRunning())
      continue;
    const bool presented = IsPresented(window.get());
    if (presentedBelow && !presented && !drawn)
    {
      DrawScene();
      drawn = true;
    }
    presentedBelow |= presented;
    RenderWindow(*window);
  }
  if (!drawn)
    DrawScene();
}

bool CQtUi::DrawShownPage()
{
  if (!m_publishing)
    return false;
  // held until the next frame, as a buffer drawn when not publishing
  m_drawn = m_publisher->Shown();
  m_drawnTexture = m_drawn ? m_import->Texture(m_drawn) : 0;
  if (!m_drawnTexture)
    return false;
  // The target still holds an older frame; on the TV the page is shown over black.
  CServiceBroker::GetRenderSystem()->ClearBuffers(0);
  DrawScene();
  return true;
}

void CQtUi::DrawScene() const
{
  CRenderSystemGLES* renderSystem =
      dynamic_cast<CRenderSystemGLES*>(CServiceBroker::GetRenderSystem());
  if (!renderSystem)
    return;

  CGraphicContext& gfx = CServiceBroker::GetWinSystem()->GetGfxContext();
  const RESOLUTION_INFO res = gfx.GetResInfo();
  gfx.SetRenderingResolution(res, false);

  const bool threaded = m_threading != Threading::Off;
  if (threaded && !m_drawnTexture)
    return;
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, threaded ? m_drawnTexture : m_host->GetTexture());
  glEnable(GL_BLEND);
  glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

  renderSystem->EnableGUIShader(ShaderMethodGLES::SM_TEXTURE_NOBLEND);
  const GLint posLoc = renderSystem->GUIShaderGetPos();
  const GLint tex0Loc = renderSystem->GUIShaderGetCoord0();
  // Qt's output is premultiplied; the shader's limited-range offset has to follow alpha.
  glUniform1f(renderSystem->GUIShaderGetPma(), 1.0f);
  glUniform1f(renderSystem->GUIShaderGetDepth(), 1.0f);

  const GLfloat width = static_cast<GLfloat>(res.iWidth);
  const GLfloat height = static_cast<GLfloat>(res.iHeight);
  const GLfloat ver[4][2] = {{0.0f, 0.0f}, {width, 0.0f}, {width, height}, {0.0f, height}};
  // The host's texture has its rows bottom first, a buffer top first.
  const GLfloat t0 = threaded ? 0.0f : 1.0f;
  const GLfloat t1 = 1.0f - t0;
  const GLfloat tex[4][2] = {{0.0f, t0}, {1.0f, t0}, {1.0f, t1}, {0.0f, t1}};
  const GLubyte idx[4] = {0, 1, 3, 2};

  glVertexAttribPointer(posLoc, 2, GL_FLOAT, GL_FALSE, 0, ver);
  glVertexAttribPointer(tex0Loc, 2, GL_FLOAT, GL_FALSE, 0, tex);
  glEnableVertexAttribArray(posLoc);
  glEnableVertexAttribArray(tex0Loc);

  glDrawElements(GL_TRIANGLE_STRIP, 4, GL_UNSIGNED_BYTE, idx);
  // the Dolby Vision engine treats a GUI pass that drew nothing as empty
  CRenderSystemBase::m_GUIElementCount++;

  glDisableVertexAttribArray(posLoc);
  glDisableVertexAttribArray(tex0Loc);
  renderSystem->DisableGUIShader();
  glDisable(GL_BLEND);
  glBindTexture(GL_TEXTURE_2D, 0);
}

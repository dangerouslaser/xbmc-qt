/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// Renders a window of a converted skin to a PNG, with a fixture in place of Kodi.

#include "FixtureBackend.h"
#include "QtUiGlImport.h"
#include "QtUiHost.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtGui/QImage>
#include <fcntl.h>
#include <gbm.h>

namespace
{

void Usage()
{
  std::fprintf(stderr,
               "usage: qtui-player --skin <dir> --window <name> --fixture <file.json> --out "
               "<file.png>\n"
               "                   [--size WxH] [--frames N] [--time ms] [--background RRGGBB]\n"
               "                   [--idle N] [--device /dev/dri/renderD128]\n"
               "                   [--dpr R] [--script file] [--log file] [--threaded] [--split]\n"
               "                   [--vulkan [--buffers N] [--max-planes N] [--modifiers M,M...]\n"
               "                    [--validation]]\n");
}

struct SOptions
{
  std::string skin;
  std::string window;
  std::string fixture;
  std::string out;
  std::string device{"/dev/dri/renderD128"};
  int width{1920};
  int height{1080};
  int frames{0};
  double timeMs{0};
  int idleFrames{10};
  uint32_t background{0x000000};
  double dpr{0}; //!< 0: output height / 1080
  std::string script;
  std::string log;
  bool vulkan{false};
  bool threaded{false};
  bool split{false};
  KODI::QTUI::VulkanOptions vulkanOptions;
};

bool ParseOptions(int argc, char** argv, SOptions& o)
{
  for (int i = 1; i < argc; ++i)
  {
    const std::string arg = argv[i];
    const char* value = i + 1 < argc ? argv[i + 1] : nullptr;
    if (arg == "-h" || arg == "--help")
      return false;
    if (arg == "--vulkan" || arg == "--validation")
    {
      (arg == "--vulkan" ? o.vulkan : o.vulkanOptions.validation) = true;
      continue;
    }
    if (arg == "--threaded" || arg == "--split")
    {
      (arg == "--threaded" ? o.threaded : o.split) = true;
      continue;
    }
    if (!value)
    {
      std::fprintf(stderr, "%s needs a value\n", arg.c_str());
      return false;
    }
    ++i;
    if (arg == "--skin")
      o.skin = value;
    else if (arg == "--window")
      o.window = value;
    else if (arg == "--fixture")
      o.fixture = value;
    else if (arg == "--out")
      o.out = value;
    else if (arg == "--device")
      o.device = value;
    else if (arg == "--size")
    {
      if (std::sscanf(value, "%dx%d", &o.width, &o.height) != 2 || o.width <= 0 || o.height <= 0)
      {
        std::fprintf(stderr, "bad --size %s\n", value);
        return false;
      }
    }
    else if (arg == "--frames")
      o.frames = std::atoi(value);
    else if (arg == "--time")
      o.timeMs = std::atof(value);
    else if (arg == "--idle")
      o.idleFrames = std::max(1, std::atoi(value));
    else if (arg == "--dpr")
      o.dpr = std::atof(value);
    else if (arg == "--script")
      o.script = value;
    else if (arg == "--log")
      o.log = value;
    else if (arg == "--buffers")
      o.vulkanOptions.bufferCount = std::atoi(value);
    else if (arg == "--max-planes")
      o.vulkanOptions.maxPlanes = std::atoi(value);
    else if (arg == "--modifiers")
    {
      std::istringstream list(value);
      std::string m;
      while (std::getline(list, m, ','))
        o.vulkanOptions.modifiers.push_back(std::strtoull(m.c_str(), nullptr, 0));
    }

    else if (arg == "--background")
      o.background = static_cast<uint32_t>(std::strtoul(value[0] == '#' ? value + 1 : value,
                                                        nullptr, 16));
    else
    {
      std::fprintf(stderr, "unknown option %s\n", arg.c_str());
      return false;
    }
  }
  if (o.skin.empty() || o.window.empty() || o.out.empty())
  {
    std::fprintf(stderr, "--skin, --window and --out are required\n");
    return false;
  }
  return true;
}

// A GBM/EGL OpenGL ES 3 context made current, as Kodi's GBM window system makes its own.
bool CreateContext(const std::string& node, int width, int height, int& fd, EGLDisplay& display,
                   EGLContext& context)
{
  fd = open(node.c_str(), O_RDWR | O_CLOEXEC);
  if (fd < 0)
  {
    std::perror(node.c_str());
    return false;
  }
  gbm_device* gbm = gbm_create_device(fd);
  display = eglGetPlatformDisplay(EGL_PLATFORM_GBM_KHR, gbm, nullptr);
  if (!gbm || display == EGL_NO_DISPLAY || !eglInitialize(display, nullptr, nullptr))
  {
    std::fprintf(stderr, "no EGL display on %s\n", node.c_str());
    return false;
  }
  eglBindAPI(EGL_OPENGL_ES_API);

  const EGLint configAttribs[] = {EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE,
                                  EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8,
                                  EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
  EGLConfig configs[64];
  EGLint count = 0;
  eglChooseConfig(display, configAttribs, configs, 64, &count);
  EGLConfig config = nullptr;
  for (EGLint i = 0; i < count; ++i)
  {
    EGLint visual = 0;
    eglGetConfigAttrib(display, configs[i], EGL_NATIVE_VISUAL_ID, &visual);
    if (visual == GBM_FORMAT_ARGB8888)
    {
      config = configs[i];
      break;
    }
  }
  if (!config)
  {
    std::fprintf(stderr, "no ARGB8888 EGL config\n");
    return false;
  }
  gbm_surface* gbmSurface =
      gbm_surface_create(gbm, width, height, GBM_FORMAT_ARGB8888, GBM_BO_USE_RENDERING);
  EGLSurface surface = eglCreatePlatformWindowSurface(display, config, gbmSurface, nullptr);
  const EGLint contextAttribs[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
  context = eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttribs);
  if (surface == EGL_NO_SURFACE || context == EGL_NO_CONTEXT ||
      !eglMakeCurrent(display, surface, surface, context))
  {
    std::fprintf(stderr, "could not create the host context (0x%x)\n", eglGetError());
    return false;
  }
  return true;
}

// What the host drew last as a texture of the player's context; with buffers (Vulkan or
// threaded) its newest buffer, imported and held until Release().
class CScene
{
public:
  CScene(KODI::QTUI::CQtUiHost& host, EGLDisplay display, bool buffers)
    : m_host(host), m_import(display), m_buffers(buffers)
  {
  }
  GLuint Texture()
  {
    if (!m_buffers)
      return m_host.GetTexture();
    m_held = m_host.AcquireBuffer();
    return m_import.Texture(m_held);
  }
  void Release() { m_held.Reset(); }
  bool TopFirst() const { return m_buffers; }

private:
  KODI::QTUI::CQtUiHost& m_host;
  KODI::QTUI::CQtUiGlImport m_import;
  KODI::QTUI::CQtUiBuffer m_held;
  bool m_buffers;
};

// The scene, premultiplied, over an opaque background colour.
QImage ReadBack(CScene& scene, int width, int height, uint32_t background)
{
  const GLuint texture = scene.Texture();
  GLuint fbo = 0;
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
  std::vector<unsigned char> rgba(static_cast<size_t>(width) * height * 4);
  glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fbo);
  scene.Release();

  const int bg[3] = {static_cast<int>((background >> 16) & 0xff),
                     static_cast<int>((background >> 8) & 0xff),
                     static_cast<int>(background & 0xff)};
  QImage image(width, height, QImage::Format_RGB888);
  for (int y = 0; y < height; ++y)
  {
    const unsigned char* src =
        rgba.data() + static_cast<size_t>(scene.TopFirst() ? y : height - 1 - y) * width * 4;
    unsigned char* dst = image.scanLine(y);
    for (int x = 0; x < width; ++x, src += 4, dst += 3)
    {
      const int a = src[3];
      for (int c = 0; c < 3; ++c)
        dst[c] = static_cast<unsigned char>(std::min(255, src[c] + (bg[c] * (255 - a) + 127) / 255));
    }
  }
  return image;
}

constexpr double FRAME_MS = 1000.0 / 60.0;
constexpr double CPU_BUDGET_MS = 8.0;
// The longest the player waits for a scene to settle.
constexpr double MAX_MS = 30000.0;

// Drives the host frame by frame on a simulated clock and measures what the frames cost.
class CClock
{
public:
  CClock(KODI::QTUI::CQtUiHost& host, KODI::QTUI::CFixtureBackend& backend, CScene& scene)
    : m_host(host), m_backend(backend), m_scene(scene)
  {
    m_backend.SetClock(m_now);
  }

  //! One frame; textures arrive within it. \return true if the scene was drawn
  bool Step(bool advance = true)
  {
    if (advance)
      m_now += FRAME_MS;
    m_backend.SetClock(m_now);
    bool drew = TimedFrame(false);
    while (m_host.IsLoading())
    {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      drew |= TimedFrame(true);
    }
    ++m_frames;
    m_draws += drew;
    if (onFrame)
      onFrame();
    if (m_measuring && !drew)
      m_idle.push_back(m_lastCpu);
    return drew;
  }

  //! Called after every frame, for recording.
  std::function<void()> onFrame;

private:
  /*!
   * One Frame(). While measuring, a drawn frame is timed twice: until Frame() returns
   * (CPU), and until a pixel of the scene can be read back, which waits for the GPU to
   * finish it (with GPU). \p loaded marks a frame drawn because an image arrived.
   */
  bool TimedFrame(bool loaded)
  {
    const auto t0 = std::chrono::steady_clock::now();
    const bool drew = m_host.Frame(static_cast<int64_t>(m_now));
    const auto t1 = std::chrono::steady_clock::now();
    m_lastCpu = std::chrono::duration<double, std::milli>(t1 - t0).count();
    // Kodi's budget for the Qt side of a frame, drawn or not.
    if (m_measuring && m_lastCpu > CPU_BUDGET_MS)
      std::fprintf(stderr, "measure %s: frame %d: CPU %.2f ms, over %.0f ms%s\n", m_label.c_str(),
                   m_frames, m_lastCpu, CPU_BUDGET_MS, drew ? "" : " (not drawn)");
    if (!drew || !m_measuring)
      return drew;
    WaitForGpu();
    const double gpu =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    m_cpu.push_back(m_lastCpu);
    m_gpu.push_back(gpu);
    if (gpu > FRAME_MS)
      std::fprintf(stderr, "measure %s: frame %d%s: CPU %.2f, with GPU %.2f ms\n",
                   m_label.c_str(), m_frames, loaded ? " (image arrived)" : "", m_lastCpu, gpu);
    return drew;
  }

  void WaitForGpu()
  {
    if (!m_fbo)
      glGenFramebuffers(1, &m_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                           m_scene.Texture(), 0);
    unsigned char pixel[4];
    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    m_scene.Release();
  }

public:

  //! Frames until nothing is drawn or animated for \p idleFrames. \return frames run
  int Settle(int idleFrames, double maxMs = 30000)
  {
    const double start = m_now;
    int idle = 0;
    int frames = 0;
    while (idle < idleFrames && m_now - start < maxMs)
    {
      idle = Step() || m_host.IsAnimating() ? 0 : idle + 1;
      ++frames;
    }
    return frames;
  }

  void Wait(double ms)
  {
    const double end = m_now + ms;
    while (m_now + FRAME_MS / 2 < end)
      Step();
  }

  void BeginMeasure(const std::string& label)
  {
    EndMeasure();
    // Unmeasured frames are not waited for, and the GPU may still be drawing them.
    WaitForGpu();
    m_label = label;
    m_measuring = true;
    m_cpu.clear();
    m_gpu.clear();
    m_idle.clear();
  }

  void EndMeasure()
  {
    if (!m_measuring)
      return;
    m_measuring = false;
    const auto at = [](std::vector<double>& v, double q) {
      if (v.empty())
        return 0.0;
      std::sort(v.begin(), v.end());
      return v[std::min(v.size() - 1, static_cast<size_t>(q * v.size()))];
    };
    const auto mean = [](const std::vector<double>& v) {
      double sum = 0;
      for (double x : v)
        sum += x;
      return v.empty() ? 0.0 : sum / v.size();
    };
    // Frames are timed one at a time: while measuring, the CPU work of a frame never
    // overlaps the GPU work of the one before, as it can in Kodi.
    const double cpuMean = mean(m_cpu);
    const double cpuMedian = at(m_cpu, 0.5);
    const double cpuP95 = at(m_cpu, 0.95);
    const double cpuMax = at(m_cpu, 1.0);
    const size_t over =
        std::count_if(m_gpu.begin(), m_gpu.end(), [](double ms) { return ms > FRAME_MS; });
    std::printf("measure %s: %zu frames, %zu drawn; drawn frame CPU median %.2f p95 %.2f max %.2f "
                "mean %.2f ms; with GPU median %.2f p95 %.2f max %.2f mean %.2f ms, %zu over "
                "%.1f ms; idle frame mean %.4f ms\n",
                m_label.c_str(), m_cpu.size() + m_idle.size(), m_cpu.size(), cpuMedian, cpuP95,
                cpuMax, cpuMean, at(m_gpu, 0.5), at(m_gpu, 0.95), at(m_gpu, 1.0), mean(m_gpu),
                over, FRAME_MS, mean(m_idle));
    std::fflush(stdout);
  }

  double Now() const { return m_now; }
  int Frames() const { return m_frames; }
  int Draws() const { return m_draws; }

private:
  KODI::QTUI::CQtUiHost& m_host;
  KODI::QTUI::CFixtureBackend& m_backend;
  CScene& m_scene;
  double m_now{1000};
  int m_frames{0};
  int m_draws{0};
  bool m_measuring{false};
  std::string m_label;
  std::vector<double> m_cpu;
  std::vector<double> m_gpu;
  std::vector<double> m_idle;
  double m_lastCpu{0};
  GLuint m_fbo{0};
};

bool KeyByName(const std::string& name, KODI::QTUI::NavKey& key, int& id)
{
  using KODI::QTUI::NavKey;
  // Kodi's action ids, so that the log reads like Kodi's.
  static const struct
  {
    const char* name;
    NavKey key;
    int id;
  } keys[] = {
      {"left", NavKey::Left, 1},          {"right", NavKey::Right, 2},
      {"up", NavKey::Up, 3},              {"down", NavKey::Down, 4},
      {"pageup", NavKey::PageUp, 5},      {"pagedown", NavKey::PageDown, 6},
      {"select", NavKey::Select, 7},      {"back", NavKey::Back, 92},
      {"info", NavKey::Info, 11},         {"menu", NavKey::ContextMenu, 117},
      {"home", NavKey::Home, 159},        {"end", NavKey::End, 160},
      {"play", NavKey::Play, 79},         {"pause", NavKey::Pause, 12},
      {"playpause", NavKey::PlayPause, 229}, {"stop", NavKey::Stop, 13},
      {"next", NavKey::Next, 14},         {"previous", NavKey::Previous, 15},
      {"forward", NavKey::FastForward, 77}, {"rewind", NavKey::Rewind, 78},
  };
  for (const auto& k : keys)
  {
    if (name == k.name)
    {
      key = k.key;
      id = k.id;
      return true;
    }
  }
  return false;
}

// The GPU memory this process holds, as the DRM driver reports it per open device.
void PrintGpuMemory(const std::string& label)
{
  const QDir fds(QStringLiteral("/proc/self/fd"));
  std::vector<QByteArray> clients;
  for (const QString& fd : fds.entryList(QDir::Files | QDir::System))
  {
    if (!QFile::symLinkTarget(fds.filePath(fd)).startsWith(QStringLiteral("/dev/dri/")))
      continue;
    QFile info(QStringLiteral("/proc/self/fdinfo/") + fd);
    if (!info.open(QIODevice::ReadOnly))
      continue;
    std::string memory;
    bool seen = false;
    for (const QByteArray& line : info.readAll().split('\n'))
    {
      // Descriptors of one client report the same memory.
      if (line.startsWith("drm-client-id"))
      {
        seen = std::find(clients.begin(), clients.end(), line) != clients.end();
        clients.push_back(line);
      }
      else if (line.startsWith("drm-memory-") || line.startsWith("drm-total-") ||
          line.startsWith("drm-resident-"))
        memory += " " + line.simplified().toStdString();
    }
    if (!memory.empty() && !seen)
      std::printf("memory %s: fd %s%s\n", label.c_str(), fd.toStdString().c_str(),
                  memory.c_str());
  }
  std::fflush(stdout);
}

std::string Dir(const std::string& path)
{
  const size_t slash = path.rfind('/');
  return slash == std::string::npos ? std::string(".") : path.substr(0, slash);
}

/*!
 * Runs a script (README.md). \return false on a bad line, a failed window, or an
 * unwritable shot.
 */
bool RunScript(const SOptions& o,
               KODI::QTUI::CQtUiHost& host,
               KODI::QTUI::CFixtureBackend& backend,
               CScene& scene,
               CClock& clock)
{
  std::ifstream in(o.script);
  if (!in)
  {
    std::fprintf(stderr, "qtui-player: cannot read %s\n", o.script.c_str());
    return false;
  }
  const int windowId = backend.WindowId();
  int dialogId = -1;
  std::string line;
  int number = 0;
  while (std::getline(in, line))
  {
    ++number;
    std::istringstream words(line);
    std::string command;
    if (!(words >> command) || command[0] == '#')
      continue;
    std::string arg;
    words >> arg;
    std::string rest;
    std::getline(words, rest);
    if (!rest.empty() && rest[0] == ' ')
      rest.erase(0, 1);

    if (command == "key")
    {
      KODI::QTUI::NavKey key;
      int id = 0;
      if (!KeyByName(arg, key, id))
      {
        std::fprintf(stderr, "%s:%d: unknown key %s\n", o.script.c_str(), number, arg.c_str());
        return false;
      }
      // "hold" marks a key repeat, "hold <ms>" one held that long
      const bool hold = rest.starts_with("hold");
      const unsigned int holdTime = hold ? std::atoi(rest.c_str() + 4) : 0;
      const bool accepted = host.SendAction(key, id, arg, hold, holdTime);
      backend.Log("key " + arg + (accepted ? " accepted" : " unhandled"));
      // as Kodi's media window does with Back its QML declined
      if (!accepted && key == KODI::QTUI::NavKey::Back)
        backend.MediaBack();
      clock.Step();
    }
    else if (command == "holdkey")
    {
      // the key held for <ms>: a press, then repeats every 50 ms, as a remote repeats
      KODI::QTUI::NavKey key;
      int id = 0;
      if (!KeyByName(arg, key, id))
      {
        std::fprintf(stderr, "%s:%d: unknown key %s\n", o.script.c_str(), number, arg.c_str());
        return false;
      }
      const int duration = std::atoi(rest.c_str());
      for (int held = 0; held <= duration; held += 50)
      {
        host.SendAction(key, id, arg, held > 0, static_cast<unsigned int>(held));
        clock.Wait(50);
      }
      backend.Log("holdkey " + arg + " " + rest);
    }
    else if (command == "type")
    {
      // a typed character, as Kodi's KEY_UNICODE action
      const bool accepted = host.SendAction(KODI::QTUI::NavKey::None, 0xFFFE, "unicode", false, 0, arg);
      backend.Log("type " + arg + (accepted ? " accepted" : " unhandled"));
      clock.Step();
    }
    else if (command == "action")
    {
      const bool accepted = host.SendAction(KODI::QTUI::NavKey::None, std::atoi(arg.c_str()), rest);
      backend.Log("action " + rest + (accepted ? " accepted" : " unhandled"));
      clock.Step();
    }
    else if (command == "watched")
    {
      if (!backend.ToggleWatched())
        backend.Log("watched: no item");
      clock.Step();
    }
    else if (command == "epg")
    {
      if (!backend.UpdateGuide())
        backend.Log("epg: no guide");
      clock.Step();
    }
    else if (command == "wait")
      clock.Wait(std::atof(arg.c_str()));
    else if (command == "settle")
    {
      if (clock.Settle(o.idleFrames, MAX_MS) && host.IsAnimating())
        std::fprintf(stderr, "qtui-player: line %d: still animating after %g ms\n", number, MAX_MS);
    }
    else if (command == "shot")
    {
      const std::string path = arg[0] == '/' ? arg : Dir(o.out) + "/" + arg;
      if (!ReadBack(scene, o.width, o.height, o.background)
               .save(QString::fromStdString(path), "PNG"))
      {
        std::fprintf(stderr, "qtui-player: cannot write %s\n", path.c_str());
        return false;
      }
    }
    else if (command == "record")
    {
      const std::string dir = arg[0] == '/' ? arg : Dir(o.out) + "/" + arg;
      const int every = std::max(1, std::atoi(rest.c_str()));
      QDir().mkpath(QString::fromStdString(dir));
      clock.onFrame = [&o, &scene, dir, every, frame = 0, saved = 0]() mutable {
        if (frame++ % every != 0)
          return;
        char name[32];
        std::snprintf(name, sizeof(name), "/%04d.png", saved++);
        ReadBack(scene, o.width, o.height, o.background)
            .save(QString::fromStdString(dir + name), "PNG");
      };
    }
    else if (command == "stop")
      clock.onFrame = nullptr;
    else if (command == "close")
      host.CloseWindow(windowId);
    else if (command == "waitbusy")
    {
      const double start = clock.Now();
      while (host.IsWindowBusy(windowId) && clock.Now() - start < 10000)
        clock.Step();
      std::printf("busy for %.0f ms after closing\n", clock.Now() - start);
    }
    else if (command == "destroy")
    {
      host.DestroyWindow(windowId);
      clock.Step();
    }
    else if (command == "open")
    {
      if (!host.OpenWindow(windowId, o.window))
      {
        std::fprintf(stderr, "qtui-player: %s\n", host.GetError().c_str());
        return false;
      }
      clock.Step();
    }
    else if (command == "dialog")
    {
      // another window over the first, as Kodi opens a dialog; it takes the keys
      dialogId = std::atoi(rest.c_str());
      if (!host.OpenWindow(dialogId, arg))
      {
        std::fprintf(stderr, "qtui-player: %s\n", host.GetError().c_str());
        return false;
      }
      host.SetWindowOrder({windowId, dialogId});
      host.SetInputWindow(dialogId);
      clock.Step();
    }
    else if (command == "closedialog")
    {
      // as guilib closes it: once its root is no longer busy
      if (dialogId < 0)
        continue;
      host.CloseWindow(dialogId);
      clock.Step();
      const double start = clock.Now();
      while (host.IsWindowBusy(dialogId) && clock.Now() - start < 2000)
        clock.Step();
      host.DestroyWindow(dialogId);
      host.SetWindowOrder({windowId});
      host.SetInputWindow(windowId);
      dialogId = -1;
      clock.Step();
    }
    else if (command == "measure")
      clock.BeginMeasure(arg + (rest.empty() ? "" : " " + rest));
    else if (command == "end")
      clock.EndMeasure();
    else if (command == "state")
    {
      if (!backend.SetState(arg, rest))
      {
        std::fprintf(stderr, "%s:%d: unknown state %s\n", o.script.c_str(), number, arg.c_str());
        return false;
      }
      clock.Step();
    }
    else if (command == "memory")
      PrintGpuMemory(arg + (rest.empty() ? "" : " " + rest));
    else if (command == "print")
      std::printf("%s%s%s\n", arg.c_str(), rest.empty() ? "" : " ", rest.c_str());
    else
    {
      std::fprintf(stderr, "%s:%d: unknown command %s\n", o.script.c_str(), number,
                   command.c_str());
      return false;
    }
  }
  clock.EndMeasure();
  return true;
}

} // namespace

int main(int argc, char** argv)
{
  SOptions options;
  if (!ParseOptions(argc, argv, options))
  {
    Usage();
    return 2;
  }

  KODI::QTUI::CFixtureBackend backend;
  std::string error;
  if (!backend.Load(options.skin, options.fixture, error))
  {
    std::fprintf(stderr, "qtui-player: %s\n", error.c_str());
    return 2;
  }

  int fd = -1;
  EGLDisplay display = EGL_NO_DISPLAY;
  EGLContext context = EGL_NO_CONTEXT;
  if (!CreateContext(options.device, options.width, options.height, fd, display, context))
    return 2;

  FILE* log = nullptr;
  if (!options.log.empty())
  {
    log = std::fopen(options.log.c_str(), "w");
    if (!log)
    {
      std::fprintf(stderr, "qtui-player: cannot write %s\n", options.log.c_str());
      return 2;
    }
    backend.SetLog(log);
  }

  if (options.split)
    setenv("QTUI_FRAME_SPLIT", "1", 1);
  KODI::QTUI::CQtUiHost host;
  host.SetThreaded(options.threaded);
  host.SetDevicePixelRatio(options.dpr > 0 ? options.dpr : options.height / 1080.0);
  options.vulkanOptions.drmFd = fd;
  options.vulkanOptions.eglDisplay = display;
  if (!(options.vulkan
            ? host.InitializeVulkan(options.vulkanOptions, options.width, options.height, &backend)
            : host.Initialize(display, context, options.width, options.height, &backend)))
  {
    std::fprintf(stderr, "qtui-player: %s\n", host.GetError().c_str());
    return 2;
  }
  const bool buffers = options.vulkan || options.threaded;
  if (buffers)
  {
    const KODI::QTUI::VulkanInfo info = host.GetVulkanInfo();
    std::printf("buffers: %s; %d buffers %s, %u plane(s), %sscanout\n", info.device.c_str(),
                info.bufferCount, info.modifierName.c_str(), info.planeCount,
                info.scanout ? "" : "no ");
  }
  CScene scene(host, display, buffers);
  host.SetSkinDir(options.skin);
  if (!host.OpenWindow(backend.WindowId(), options.window))
  {
    std::fprintf(stderr, "qtui-player: %s\n", host.GetError().c_str());
    return 1;
  }

  // Simulated time: textures arrive within the frame that asked for them.
  CClock clock(host, backend, scene);
  const double start = clock.Now();
  const auto wallStart = std::chrono::steady_clock::now();
  if (options.frames > 0 || options.timeMs > 0)
  {
    clock.Step(false);
    while ((options.frames <= 0 || clock.Frames() < options.frames) &&
           (options.timeMs <= 0 || clock.Now() - start < options.timeMs))
      clock.Step();
  }
  else
  {
    clock.Step(false);
    clock.Settle(options.idleFrames, MAX_MS);
    if (clock.Now() - start >= MAX_MS)
      std::fprintf(stderr, "qtui-player: still animating after %.0f ms; rendering anyway\n",
                   MAX_MS);
  }
  if (!options.script.empty() && !RunScript(options, host, backend, scene, clock))
    return 2;
  const double wallMs =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - wallStart)
          .count();

  const QImage image = ReadBack(scene, options.width, options.height, options.background);
  if (!image.save(QString::fromStdString(options.out), "PNG"))
  {
    std::fprintf(stderr, "qtui-player: cannot write %s\n", options.out.c_str());
    return 2;
  }
  std::fprintf(stderr,
               "qtui-player: %s: %d frames (%.0f ms simulated, %d drawn, %.0f ms real), %s\n",
               options.window.c_str(), clock.Frames(), clock.Now() - start, clock.Draws(), wallMs,
               options.out.c_str());
  if (log)
    std::fclose(log);
  return 0;
}

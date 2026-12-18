/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// Renders a window of a converted skin to a PNG, with a fixture in place of Kodi.

#include "FixtureBackend.h"
#include "QtUiHost.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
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
               "                   [--idle N] [--device /dev/dri/renderD128]\n");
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
};

bool ParseOptions(int argc, char** argv, SOptions& o)
{
  for (int i = 1; i < argc; ++i)
  {
    const std::string arg = argv[i];
    const char* value = i + 1 < argc ? argv[i + 1] : nullptr;
    if (arg == "-h" || arg == "--help")
      return false;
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
bool CreateContext(const std::string& node, int width, int height, EGLDisplay& display,
                   EGLContext& context)
{
  const int fd = open(node.c_str(), O_RDWR | O_CLOEXEC);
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

// The scene's premultiplied texture over an opaque background colour.
QImage ReadBack(unsigned int texture, int width, int height, uint32_t background)
{
  GLuint fbo = 0;
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
  std::vector<unsigned char> rgba(static_cast<size_t>(width) * height * 4);
  glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fbo);

  const int bg[3] = {static_cast<int>((background >> 16) & 0xff),
                     static_cast<int>((background >> 8) & 0xff),
                     static_cast<int>(background & 0xff)};
  QImage image(width, height, QImage::Format_RGB888);
  for (int y = 0; y < height; ++y)
  {
    // Texture rows are bottom first.
    const unsigned char* src = rgba.data() + static_cast<size_t>(height - 1 - y) * width * 4;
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

  EGLDisplay display = EGL_NO_DISPLAY;
  EGLContext context = EGL_NO_CONTEXT;
  if (!CreateContext(options.device, options.width, options.height, display, context))
    return 2;

  KODI::QTUI::CQtUiHost host;
  if (!host.Initialize(display, context, options.width, options.height, &backend))
  {
    std::fprintf(stderr, "qtui-player: %s\n", host.GetError().c_str());
    return 2;
  }
  host.SetSkinDir(options.skin);
  if (!host.OpenWindow(backend.WindowId(), options.window))
  {
    std::fprintf(stderr, "qtui-player: %s\n", host.GetError().c_str());
    return 1;
  }

  // Simulated time: textures arrive within the frame that asked for them.
  constexpr double FRAME_MS = 1000.0 / 60.0;
  constexpr double MAX_MS = 30000.0;
  const bool fixed = options.frames > 0 || options.timeMs > 0;
  const int64_t start = 1000;
  double now = start;
  int frame = 0;
  int draws = 0;
  int idle = 0;
  const auto wallStart = std::chrono::steady_clock::now();
  while (true)
  {
    bool drew = host.Frame(static_cast<int64_t>(now));
    while (host.IsLoading())
    {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      drew |= host.Frame(static_cast<int64_t>(now));
    }
    ++frame;
    draws += drew;
    idle = drew || host.IsAnimating() ? 0 : idle + 1;

    if (options.frames > 0 && frame >= options.frames)
      break;
    if (options.timeMs > 0 && now - start >= options.timeMs)
      break;
    if (!fixed && idle >= options.idleFrames)
      break;
    if (!fixed && now - start >= MAX_MS)
    {
      std::fprintf(stderr, "qtui-player: still animating after %.0f ms; rendering anyway\n",
                   MAX_MS);
      break;
    }
    now += FRAME_MS;
  }
  const double wallMs =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - wallStart)
          .count();

  const QImage image =
      ReadBack(host.GetTexture(), options.width, options.height, options.background);
  if (!image.save(QString::fromStdString(options.out), "PNG"))
  {
    std::fprintf(stderr, "qtui-player: cannot write %s\n", options.out.c_str());
    return 2;
  }
  std::fprintf(stderr,
               "qtui-player: %s: %d frames (%.0f ms simulated, %d drawn, %.0f ms real), %s\n",
               options.window.c_str(), frame, now - start, draws, wallMs,
               options.out.c_str());
  return 0;
}

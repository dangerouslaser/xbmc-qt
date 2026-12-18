/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// Checks CQtUiHost against a GBM/EGL OpenGL ES context set up the way Kodi's
// GBM window system sets up its own, without a display.

#include "QtUiHost.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <fcntl.h>
#include <gbm.h>
#include <unistd.h>

namespace
{

constexpr int WIDTH = 3840;
constexpr int HEIGHT = 2160;

// Qt Key values, so that the probe needs no Qt headers.
constexpr int KEY_RETURN = 0x01000004;

const char* SCENE = R"(
import QtQuick

Item {
    id: root
    focus: true
    property bool animate: false
    property bool busy: false
    property color keyColor: "#00ff00"

    Rectangle { x: 0; y: 0; width: 200; height: 100; color: "#ff0000" }
    Rectangle { x: 400; y: 0; width: 200; height: 100; color: "#0000ff"; opacity: 0.5 }
    Rectangle { x: 800; y: 0; width: 100; height: 100; color: root.keyColor }
    Text { x: 100; y: 300; text: "Kodi on Qt Quick"; color: "white"; font.pixelSize: 96 }

    Rectangle {
        y: 1000; width: 100; height: 100; color: "#ffffff"
        NumberAnimation on x { running: root.animate; from: 0; to: 1000; duration: 1000 }
    }

    // A video OSD's worth of items: a scrim, a seek bar, labels and a row of artwork tiles.
    Item {
        anchors.fill: parent
        visible: root.busy
        Rectangle {
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: 700
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#00000000" }
                GradientStop { position: 1.0; color: "#e0000000" }
            }
        }
        Rectangle { x: 200; y: 1900; width: 3440; height: 12; radius: 6; color: "#60ffffff" }
        Rectangle {
            x: 200; y: 1900; height: 12; radius: 6; color: "#ffffff"
            NumberAnimation on width { running: root.busy; from: 0; to: 3440; duration: 4000
                                       loops: Animation.Infinite }
        }
        Text { x: 200; y: 1700; text: "Saving Private Ryan"; color: "white"; font.pixelSize: 110 }
        Text { x: 200; y: 1960; text: "1:49:40 / 2:49:28   Dolby Vision   TrueHD 7.1"
               color: "#c0ffffff"; font.pixelSize: 56 }
        Row {
            x: 200; y: 1150; spacing: 40
            Repeater {
                model: 9
                Rectangle {
                    width: 340; height: 480; radius: 24
                    color: Qt.hsla(index / 9, 0.5, 0.4, 1)
                    border { width: 6; color: index === 3 ? "#ffffff" : "#00000000" }
                    Text { anchors.centerIn: parent; text: "Tile " + index; color: "white"
                           font.pixelSize: 48 }
                }
            }
        }
    }

    Keys.onPressed: (event) => {
        if (event.key === Qt.Key_Return) {
            root.keyColor = "#ff00ff"
            event.accepted = true
        }
    }
}
)";

int g_failures = 0;

void Check(bool ok, const char* what, const std::string& detail = {})
{
  std::printf("%-4s %s%s%s\n", ok ? "PASS" : "FAIL", what, detail.empty() ? "" : ": ",
              detail.c_str());
  if (!ok)
    ++g_failures;
}

struct Pixel
{
  unsigned char r, g, b, a;
  std::string Str() const
  {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "(%d,%d,%d,%d)", r, g, b, a);
    return buf;
  }
  bool Near(int rr, int gg, int bb, int aa, int tolerance = 2) const
  {
    return std::abs(r - rr) <= tolerance && std::abs(g - gg) <= tolerance &&
           std::abs(b - bb) <= tolerance && std::abs(a - aa) <= tolerance;
  }
};

// Reads from the host's context; x and y count from the scene's top left.
class CReader
{
public:
  CReader() { glGenFramebuffers(1, &m_fbo); }
  void Attach(GLuint texture)
  {
    glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
  }
  Pixel At(int x, int y) const
  {
    Pixel p{};
    glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
    glReadPixels(x, HEIGHT - 1 - y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &p);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return p;
  }
  int CoveredIn(int x, int y, int w, int h) const
  {
    std::vector<unsigned char> data(static_cast<size_t>(w) * h * 4);
    glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
    glReadPixels(x, HEIGHT - y - h, w, h, GL_RGBA, GL_UNSIGNED_BYTE, data.data());
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    int covered = 0;
    for (size_t i = 3; i < data.size(); i += 4)
      covered += data[i] > 128;
    return covered;
  }

private:
  GLuint m_fbo{0};
};

double Ms(std::chrono::steady_clock::duration d)
{
  return std::chrono::duration<double, std::milli>(d).count();
}

struct HostState
{
  EGLContext context;
  EGLSurface draw;
  GLint viewport[4];
  GLint scissor[4];
  GLint program;
  GLint activeTexture;
  GLint texture;
  GLint framebuffer;
  GLboolean scissorTest;
  GLboolean blend;

  static HostState Get()
  {
    HostState s{};
    s.context = eglGetCurrentContext();
    s.draw = eglGetCurrentSurface(EGL_DRAW);
    glGetIntegerv(GL_VIEWPORT, s.viewport);
    glGetIntegerv(GL_SCISSOR_BOX, s.scissor);
    glGetIntegerv(GL_CURRENT_PROGRAM, &s.program);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &s.activeTexture);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &s.texture);
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &s.framebuffer);
    s.scissorTest = glIsEnabled(GL_SCISSOR_TEST);
    s.blend = glIsEnabled(GL_BLEND);
    return s;
  }
  bool operator==(const HostState& o) const { return std::memcmp(this, &o, sizeof(*this)) == 0; }
};

} // namespace

int main(int argc, char** argv)
{
  const char* node = argc > 1 ? argv[1] : "/dev/dri/renderD128";
  const int fd = open(node, O_RDWR | O_CLOEXEC);
  if (fd < 0)
  {
    std::perror(node);
    return 2;
  }
  gbm_device* gbm = gbm_create_device(fd);
  EGLDisplay display = eglGetPlatformDisplay(EGL_PLATFORM_GBM_KHR, gbm, nullptr);
  if (!gbm || display == EGL_NO_DISPLAY || !eglInitialize(display, nullptr, nullptr))
  {
    std::fprintf(stderr, "no EGL display on %s\n", node);
    return 2;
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
    return 2;
  }
  gbm_surface* gbmSurface =
      gbm_surface_create(gbm, WIDTH, HEIGHT, GBM_FORMAT_ARGB8888, GBM_BO_USE_RENDERING);
  EGLSurface surface = eglCreatePlatformWindowSurface(display, config, gbmSurface, nullptr);
  const EGLint contextAttribs[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
  EGLContext context = eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttribs);
  if (surface == EGL_NO_SURFACE || context == EGL_NO_CONTEXT ||
      !eglMakeCurrent(display, surface, surface, context))
  {
    std::fprintf(stderr, "could not create the host context (0x%x)\n", eglGetError());
    return 2;
  }
  std::printf("host: %s, %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));

  // State a host leaves set between its own draws.
  GLuint hostTexture = 0;
  glGenTextures(1, &hostTexture);
  const GLuint hostProgram = glCreateProgram();
  glViewport(1, 2, 3, 4);
  glEnable(GL_SCISSOR_TEST);
  glScissor(5, 6, 7, 8);
  glUseProgram(hostProgram);
  glActiveTexture(GL_TEXTURE3);
  glBindTexture(GL_TEXTURE_2D, hostTexture);
  const HostState before = HostState::Get();

  KODI::QTUI::CQtUiHost host;
  if (!host.Initialize(display, context, WIDTH, HEIGHT) || !host.LoadData(SCENE, "probe.qml"))
  {
    std::fprintf(stderr, "host: %s\n", host.GetError().c_str());
    return 1;
  }
  Check(std::strcmp(std::setlocale(LC_NUMERIC, nullptr), "C") == 0,
        "the host's locale is untouched");

  int64_t now = 1000;
  Check(host.Frame(now), "the first frame draws");
  Check(HostState::Get() == before, "host context, surface and GL state are untouched");

  // The readback changes host state on purpose from here on.
  glDisable(GL_SCISSOR_TEST);
  CReader reader;
  reader.Attach(host.GetTexture());

  Pixel p = reader.At(100, 50);
  Check(p.Near(255, 0, 0, 255), "opaque red at the top left (rows are bottom first)", p.Str());
  p = reader.At(500, 50);
  Check(p.Near(0, 0, 128, 128), "half-transparent blue is premultiplied", p.Str());
  p = reader.At(2000, 800);
  Check(p.Near(0, 0, 0, 0), "an empty area is transparent", p.Str());
  const int glyphs = reader.CoveredIn(100, 300, 900, 120);
  Check(glyphs > 2000, "text is rasterised", std::to_string(glyphs) + " covered pixels");

  // Qt may ask for one more pass after the first (glyphs uploaded during it).
  int settling = 0;
  for (int i = 0; i < 10; ++i)
    settling += host.Frame(now += 16);
  int draws = 0;
  for (int i = 0; i < 300; ++i)
    draws += host.Frame(now += 16);
  Check(draws == 0 && settling <= 1, "an idle scene is not drawn again",
        std::to_string(settling) + " settling draws, then " + std::to_string(draws) +
            " in 300 frames");
  Check(!host.IsAnimating(), "an idle scene reports no animation");

  Check(host.SendKey(KEY_RETURN, "\r"), "a key press reaches the focused item");
  Check(host.Frame(now += 16), "the key press redraws the scene");
  p = reader.At(850, 50);
  Check(p.Near(255, 0, 255, 255), "the key handler changed the colour", p.Str());

  host.SetRootProperty("animate", true);
  host.Frame(now += 16);
  const int64_t start = now;
  draws = 0;
  while (now < start + 500)
    draws += host.Frame(now += 20);
  p = reader.At(550, 1050);
  const Pixel left = reader.At(50, 1050);
  Check(p.Near(255, 255, 255, 255) && left.Near(0, 0, 0, 0),
        "the animation follows the host's clock (x = 500 after 500 ms)",
        p.Str() + " " + left.Str());
  Check(draws == 25, "every animated frame draws", std::to_string(draws) + " of 25");
  Check(host.IsAnimating(), "a running animation is reported");
  while (now < start + 1100)
    host.Frame(now += 20);
  draws = 0;
  for (int i = 0; i < 100; ++i)
    draws += host.Frame(now += 16);
  Check(draws == 0 && !host.IsAnimating(), "the scene is idle again after the animation",
        std::to_string(draws) + " draws in 100 frames");

  // Cost of an idle frame: what every host frame pays while nothing changes.
  auto t0 = std::chrono::steady_clock::now();
  for (int i = 0; i < 1000; ++i)
    host.Frame(now += 16);
  const double idleMs = Ms(std::chrono::steady_clock::now() - t0) / 1000;

  // Cost of a drawn frame with an OSD's worth of items, the GPU's work included.
  host.SetRootProperty("busy", true);
  for (int i = 0; i < 30; ++i)
    host.Frame(now += 16);
  reader.At(0, 0);
  std::vector<double> cpu;
  std::vector<double> total;
  for (int i = 0; i < 240; ++i)
  {
    t0 = std::chrono::steady_clock::now();
    const bool drew = host.Frame(now += 16);
    const auto t1 = std::chrono::steady_clock::now();
    // Reading the texture back waits for the GPU to finish Qt's frame.
    reader.At(0, 0);
    const auto t2 = std::chrono::steady_clock::now();
    if (drew)
    {
      cpu.push_back(Ms(t1 - t0));
      total.push_back(Ms(t2 - t0));
    }
  }
  std::sort(cpu.begin(), cpu.end());
  std::sort(total.begin(), total.end());
  Check(cpu.size() == 240, "the OSD scene draws every frame", std::to_string(cpu.size()));
  if (!cpu.empty())
    std::printf("time at %dx%d: idle frame %.4f ms; drawn frame CPU median %.2f ms, "
                "max %.2f ms; CPU and GPU median %.2f ms, max %.2f ms\n",
                WIDTH, HEIGHT, idleMs, cpu[cpu.size() / 2], cpu.back(),
                total[total.size() / 2], total.back());

  Check(eglGetCurrentContext() == context && eglGetCurrentSurface(EGL_DRAW) == surface,
        "the host context is current at the end");
  std::printf("%s\n", g_failures == 0 ? "ALL PASS" : "FAILURES");
  return g_failures == 0 ? 0 : 1;
}

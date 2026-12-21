/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// Checks CQtUiHost against a GBM/EGL OpenGL ES context set up the way Kodi's
// GBM window system sets up its own, without a display.

#include "NativeChecks.h"
#include "QtUiBackend.h"
#include "QtUiGlImport.h"
#include "QtUiHost.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <fcntl.h>
#include <gbm.h>
#include <linux/dma-buf.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>

namespace
{

constexpr int WIDTH = 3840;
constexpr int HEIGHT = 2160;

// Qt Key values, so that the probe needs no Qt headers.
constexpr int KEY_RETURN = 0x01000004;
// Kodi's action ids, as the probe's TranslateAction() gives them.
constexpr int ACTION_LEFT = 1;
constexpr int ACTION_RIGHT = 2;
constexpr int ACTION_SELECT = 7;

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

// Reads what the host drew last, in the host's context; x and y count from the scene's top left.
class CReader
{
public:
  CReader() { glGenFramebuffers(1, &m_fbo); }
  //! OpenGL ES mode: the host's texture, rows bottom first.
  void Attach(GLuint texture)
  {
    glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
  }
  //! Vulkan mode: the buffer drawn last, held while it is read, rows top first.
  void Attach(KODI::QTUI::CQtUiHost& host, KODI::QTUI::CQtUiGlImport& import)
  {
    m_host = &host;
    m_import = &import;
  }
  Pixel At(int x, int y) const { return At(Latest(), x, y); }
  //! Vulkan mode: a buffer the caller holds.
  Pixel At(const KODI::QTUI::CQtUiBuffer& buffer, int x, int y) const
  {
    Pixel p{};
    Read(buffer, x, y, 1, 1, &p);
    return p;
  }
  //! The first mostly covered pixel of row \p y of \p buffer; -1 if none.
  int FirstCovered(const KODI::QTUI::CQtUiBuffer& buffer, int y) const
  {
    std::vector<unsigned char> row(static_cast<size_t>(buffer.Info().width) * 4);
    Read(buffer, 0, y, static_cast<int>(buffer.Info().width), 1, row.data());
    for (size_t i = 3; i < row.size(); i += 4)
      if (row[i] > 128)
        return static_cast<int>(i / 4);
    return -1;
  }
  //! The pixels of a rectangle, in no particular row order.
  std::vector<Pixel> Region(int x, int y, int w, int h) const
  {
    std::vector<Pixel> data(static_cast<size_t>(w) * h);
    Read(Latest(), x, y, w, h, data.data());
    return data;
  }
  int CoveredIn(int x, int y, int w, int h) const
  {
    std::vector<unsigned char> data(static_cast<size_t>(w) * h * 4);
    Read(Latest(), x, y, w, h, data.data());
    int covered = 0;
    for (size_t i = 3; i < data.size(); i += 4)
      covered += data[i] > 128;
    return covered;
  }
  //! The whole scene, rows top first.
  std::vector<unsigned char> Picture(int w, int h) const
  {
    std::vector<unsigned char> data(static_cast<size_t>(w) * h * 4);
    Read(Latest(), 0, 0, w, h, data.data());
    if (!m_import)
    {
      const size_t row = static_cast<size_t>(w) * 4;
      for (int y = 0; y < h / 2; ++y)
        std::swap_ranges(data.begin() + y * row, data.begin() + (y + 1) * row,
                         data.begin() + (h - 1 - y) * row);
    }
    return data;
  }

private:
  KODI::QTUI::CQtUiBuffer Latest() const
  {
    return m_host ? m_host->AcquireBuffer() : KODI::QTUI::CQtUiBuffer{};
  }
  void Read(const KODI::QTUI::CQtUiBuffer& buffer, int x, int y, int w, int h, void* data) const
  {
    glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
    if (m_import)
    {
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                             m_import->Texture(buffer), 0);
      glReadPixels(x, y, w, h, GL_RGBA, GL_UNSIGNED_BYTE, data);
    }
    else
      glReadPixels(x, HEIGHT - y - h, w, h, GL_RGBA, GL_UNSIGNED_BYTE, data);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
  }

  GLuint m_fbo{0};
  KODI::QTUI::CQtUiHost* m_host{nullptr};
  KODI::QTUI::CQtUiGlImport* m_import{nullptr};
};

// GL and Vulkan pictures: a GL run writes them at named points of the checks, a Vulkan run
// compares its own with them.
std::string g_dumpDir;
std::string g_refDir;
constexpr int SAME_TOLERANCE = 4;

bool Snapshots()
{
  return !g_dumpDir.empty() || !g_refDir.empty();
}

struct SDiff
{
  int max{0};
  int x{0};
  int y{0};
  size_t differ{0};
  size_t beyond{0};
  std::string Str() const
  {
    char buf[128];
    std::snprintf(buf, sizeof(buf), "max %d at (%d,%d), %zu pixels differ, %zu by more than %d",
                  max, x, y, differ, beyond, SAME_TOLERANCE);
    return buf;
  }
};

SDiff Compare(const std::vector<unsigned char>& a, const std::vector<unsigned char>& b, int width)
{
  SDiff d;
  for (size_t i = 0; i < a.size() && i < b.size(); i += 4)
  {
    int m = 0;
    for (size_t c = 0; c < 4; ++c)
      m = std::max(m, std::abs(a[i + c] - b[i + c]));
    d.differ += m > 0;
    d.beyond += m > SAME_TOLERANCE;
    if (m > d.max)
    {
      d.max = m;
      d.x = static_cast<int>(i / 4 % width);
      d.y = static_cast<int>(i / 4 / width);
    }
  }
  return d;
}

// Draws the scene again into new buffers.
std::function<void()> g_redraw;
// Pictures that differed once and not when drawn again. On Intel a blend now and then reads a
// wrong destination pixel while another GPU client draws; it does not repeat.
int g_transients = 0;

void Transient(const std::string& name,
               const std::vector<unsigned char>& wrong,
               const std::vector<unsigned char>& right)
{
  const SDiff d = Compare(wrong, right, WIDTH);
  const size_t at = (static_cast<size_t>(d.y) * WIDTH + d.x) * 4;
  std::printf("transient picture difference: %s: %s; at its worst %d,%d,%d,%d, drawn again "
              "%d,%d,%d,%d\n",
              name.c_str(), d.Str().c_str(), wrong[at], wrong[at + 1], wrong[at + 2],
              wrong[at + 3], right[at], right[at + 1], right[at + 2], right[at + 3]);
  ++g_transients;
}

void Snapshot(const CReader& reader, const std::string& name, int tolerance = SAME_TOLERANCE)
{
  if (!Snapshots())
    return;
  std::vector<unsigned char> picture = reader.Picture(WIDTH, HEIGHT);
  if (!g_dumpDir.empty())
  {
    // The reference is a picture drawn twice the same; when the two differ, a third decides.
    if (g_redraw)
    {
      g_redraw();
      std::vector<unsigned char> again = reader.Picture(WIDTH, HEIGHT);
      if (again != picture)
      {
        g_redraw();
        const std::vector<unsigned char> third = reader.Picture(WIDTH, HEIGHT);
        Check(third == picture || third == again, ("the GL picture repeats: " + name).c_str());
        if (third == picture)
          Transient(name, again, picture);
        else
          Transient(name, picture, again);
        picture = third;
      }
    }
    if (FILE* f = std::fopen((g_dumpDir + "/" + name + ".rgba").c_str(), "wb"))
    {
      std::fwrite(picture.data(), 1, picture.size(), f);
      std::fclose(f);
    }
    return;
  }
  std::vector<unsigned char> ref(picture.size());
  FILE* f = std::fopen((g_refDir + "/" + name + ".rgba").c_str(), "rb");
  const bool read = f && std::fread(ref.data(), 1, ref.size(), f) == ref.size();
  if (f)
    std::fclose(f);
  SDiff d = Compare(picture, ref, WIDTH);
  if (read && d.max > tolerance && g_redraw)
  {
    g_redraw();
    const std::vector<unsigned char> again = reader.Picture(WIDTH, HEIGHT);
    const SDiff second = Compare(again, ref, WIDTH);
    if (second.max <= tolerance)
      Transient(name, picture, again);
    d = second;
  }
  Check(read && d.max <= tolerance, ("GL and Vulkan draw alike: " + name).c_str(),
        read ? d.Str() : "no GL picture");
}

double Ms(std::chrono::steady_clock::duration d)
{
  return std::chrono::duration<double, std::milli>(d).count();
}

// How long the probe's threads (its own, Qt's, the loaders') have waited for a CPU, in ms: how
// much the host starved it. -1 when the kernel does not say.
double WaitedForCpuMs()
{
  double ns = 0;
  bool read = false;
  std::error_code error;
  for (const auto& task : std::filesystem::directory_iterator("/proc/self/task", error))
  {
    std::ifstream stat(task.path() / "schedstat");
    double running = 0;
    double waiting = 0;
    if (stat >> running >> waiting)
    {
      ns += waiting;
      read = true;
    }
  }
  return read ? ns / 1e6 : -1;
}

// What the probe's threads wait for a CPU from its construction to Ms(); -1 when not available.
class CCpuWait
{
public:
  double Ms() const
  {
    const double end = WaitedForCpuMs();
    return m_start < 0 || end < 0 ? -1 : end - m_start;
  }

private:
  double m_start = WaitedForCpuMs();
};

// Checks of real-time behaviour run again, once, when they failed while the probe's threads
// waited a refresh or more for a CPU; the run reports how many did.
int g_starvedRetries = 0;

struct STimedResult
{
  bool ok = false;
  std::string detail;
  //! CCpuWait::Ms() over the check
  double waitedMs = -1;
};

void TimedCheck(const char* what, const std::function<STimedResult()>& run)
{
  STimedResult result = run();
  std::string first;
  if (!result.ok && result.waitedMs >= 1000.0 / 60)
  {
    std::printf("starved retry: %s: %s; waited %.1f ms for a CPU\n", what,
                result.detail.c_str(), result.waitedMs);
    ++g_starvedRetries;
    char line[96];
    std::snprintf(line, sizeof(line), "; run again, the first run waited %.1f ms for a CPU",
                  result.waitedMs);
    first = line;
    result = run();
  }
  char line[64];
  if (result.waitedMs < 0)
    std::snprintf(line, sizeof(line), "; CPU wait not available");
  else
    std::snprintf(line, sizeof(line), "; waited %.1f ms for a CPU", result.waitedMs);
  Check(result.ok, what, result.detail + line + first);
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


// The Kodi QML types, textures and windows, against a backend the checks change.

using namespace KODI::QTUI;

class CTestBackend : public CBackendDefaults
{
public:
  std::map<std::string, bool> bools;
  std::map<std::string, std::string> labels;
  std::map<int, ControlState> controls;
  std::map<int, ContainerState> containers;
  std::map<int, std::vector<ChildInfo>> groups;
  std::map<std::string, int> boolWindows; //!< expression -> window it was registered for
  std::map<int, uint64_t> itemGenerations; //!< item index -> generation, as CGUIListItem's
  int labelRegistrations{0};
  int64_t getCalls{0};
  //! Calls that came on a thread other than the one that made the backend, LoadImage() aside.
  std::atomic<int> offThread{0};

  int RegisterBool(int windowId, const std::string& expression) override
  {
    OnDriver();
    boolWindows[expression] = windowId;
    return Handle(m_boolNames, expression);
  }
  bool GetBool(int handle, const ItemRef&) override
  {
    OnDriver();
    ++getCalls;
    ++m_boolPolls[handle];
    auto it = bools.find(m_boolNames[handle]);
    return it != bools.end() && it->second;
  }
  int RegisterLabel(int, const std::string& label, const std::string& fallback) override
  {
    OnDriver();
    ++labelRegistrations;
    const int handle = Handle(m_labelNames, label);
    m_fallbacks[handle] = fallback;
    return handle;
  }
  std::string GetLabel(int handle, const ItemRef& item) override
  {
    OnDriver();
    ++getCalls;
    // "$INFO[name]" -> labels["name"], for an item labels["name<index>"]
    const std::string& label = m_labelNames[handle];
    const size_t open = label.find('[');
    std::string name = label.substr(open + 1, label.size() - open - 2);
    ++m_labelPolls[handle];
    if (item.index >= 0)
      name += std::to_string(item.index);
    auto it = labels.find(name);
    return it != labels.end() && !it->second.empty() ? it->second : m_fallbacks[handle];
  }
  bool UpdateLabel(int handle, const ItemRef& item, std::string& label, uint64_t& stamp) override
  {
    OnDriver();
    if (item.index >= 0)
    {
      const uint64_t generation = itemGenerations[item.index];
      if (generation != 0 && generation == stamp)
        return false;
      stamp = generation;
    }
    return CBackendDefaults::UpdateLabel(handle, item, label, stamp);
  }
  ControlState GetControl(int, int id) override
  {
    OnDriver();
    auto it = controls.find(id);
    return it != controls.end() ? it->second : ControlState{};
  }
  ContainerState GetContainer(int, int id) override
  {
    OnDriver();
    auto it = containers.find(id);
    return it != containers.end() ? it->second : ContainerState{};
  }
  std::vector<ChildInfo> GetChildren(int, int id) override
  {
    OnDriver();
    auto it = groups.find(id);
    return it != groups.end() ? it->second : std::vector<ChildInfo>{};
  }
  uint32_t GetColor(const std::string& name) override
  {
    OnDriver();
    // and the two of Estuary's that the native dialogs' text and marks use
    if (name == "white")
      return 0xffffffff;
    if (name == "button_focus")
      return 0xff12a0c7;
    return name == "probegreen" ? 0xff00ff00 : 0;
  }

  bool LoadImage(const std::string& url, int maxWidth, int maxHeight, Image& image) override
  {
    {
      std::lock_guard<std::mutex> lock(m_mutex);
      ++loads[url];
      requests[url] = {maxWidth, maxHeight};
      if (std::this_thread::get_id() == m_mainThread)
        loadedOnMainThread = true;
    }
    if (url == "slow")
      std::this_thread::sleep_for(std::chrono::milliseconds(100));

    using Fn = std::function<uint32_t(int, int)>; // ARGB, straight alpha
    int w = 4;
    int h = 4;
    Fn fn;
    if (url == "red" || url == "slow" || url == "hidden")
      fn = [](int, int) { return 0xffff0000u; };
    else if (url == "blue")
      fn = [](int, int) { return 0xff0000ffu; };
    else if (url == "white")
      fn = [](int, int) { return 0xffffffffu; };
    else if (url == "half")
      fn = [](int, int) { return 0x80ffffffu; };
    else if (url == "nine")
    {
      w = h = 30;
      fn = [](int x, int y) {
        const int edges = (x < 10 || x >= 20) + (y < 10 || y >= 20);
        return edges == 2 ? 0xff0000ffu : (edges == 1 ? 0xff00ff00u : 0xffff0000u);
      };
    }
    else if (url == "wide")
    {
      w = 200;
      h = 100;
      fn = [](int x, int) { return x < 100 ? 0xffff0000u : 0xff0000ffu; };
    }
    else if (url == "small")
    {
      w = h = 20;
      fn = [](int, int) { return 0xff00ff00u; };
    }
    else if (url == "big")
    {
      w = h = 2000;
      if (maxWidth > 0)
        w = std::min(w, maxWidth);
      if (maxHeight > 0)
        h = std::min(h, maxHeight);
      w = h = std::min(w, h);
      fn = [](int, int) { return 0xffffffffu; };
    }
    else
      return false;

    image.width = w;
    image.height = h;
    image.bgra.resize(static_cast<size_t>(w) * h * 4);
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x)
      {
        const uint32_t argb = fn(x, y);
        unsigned char* px = &image.bgra[(static_cast<size_t>(y) * w + x) * 4];
        px[0] = argb & 0xff;
        px[1] = (argb >> 8) & 0xff;
        px[2] = (argb >> 16) & 0xff;
        px[3] = argb >> 24;
      }
    return true;
  }

  std::map<std::string, int> Loads()
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    return loads;
  }
  std::pair<int, int> Request(const std::string& url)
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    return requests[url];
  }
  bool loadedOnMainThread{false};

  //! Times an expression or a "$INFO[name]" label was asked for.
  int64_t Polls(const std::string& name) const
  {
    for (size_t i = 0; i < m_boolNames.size(); ++i)
      if (m_boolNames[i] == name)
        return m_boolPolls[i];
    for (size_t i = 0; i < m_labelNames.size(); ++i)
      if (m_labelNames[i] == "$INFO[" + name + "]")
        return m_labelPolls[i];
    return 0;
  }

  NATIVE_PROBE::CNativeBackend native;
  int OpenList(int windowId, const ListSpec& spec) override
  {
    OnDriver();
    return native.OpenList(windowId, spec);
  }
  void CloseList(int handle) override { OnDriver(); native.CloseList(handle); }
  int OpenWindowItems(int windowId, int controlId) override
  {
    OnDriver();
    return native.OpenWindowItems(windowId, controlId);
  }
  void ClickControl(int windowId, int controlId) override
  {
    OnDriver();
    native.ClickControl(windowId, controlId);
  }
  void DoControlAction(int windowId, int controlId, int action, const std::string& text) override
  {
    OnDriver();
    native.controlActions.emplace_back(windowId, controlId, action);
    native.controlTexts.push_back(text);
    // as Kodi's controls answer the actions meant for them
    auto it = controls.find(controlId);
    if (it == controls.end() || !it->second.enabled || !it->second.visible)
      return;
    ControlState& control = it->second;
    if (control.type == "radiobutton" && action == ACTION_SELECT)
      control.selected = !control.selected;
    else if (control.type == "spincontrolex" && (action == ACTION_LEFT || action == ACTION_RIGHT))
      control.label2 = std::to_string(std::stoi(control.label2) + (action == ACTION_RIGHT ? 1 : -1));
    else if (control.type == "edit" && action == ACTION_SELECT)
      control.label2 = "typed";
  }
  void SubscribeState(uint32_t domains) override { OnDriver(); native.state.Subscribe(domains); }
  StateValue WatchState(const StateKey& key) override
  {
    OnDriver();
    return native.state.Watch(key);
  }
  bool TakeStateChanges(StateBatch& batch) override
  {
    OnDriver();
    return native.TakeStateChanges(batch);
  }
  std::vector<ItemRow> GetListItems(int handle) override
  {
    OnDriver();
    return native.GetListItems(handle);
  }
  bool GetListItem(int handle, int row, ItemData& item) override
  {
    OnDriver();
    return native.GetListItem(handle, row, item);
  }
  std::string GetListItemLabel(int handle, int row, const std::string& label) override
  {
    OnDriver();
    return native.GetListItemLabel(handle, row, label);
  }
  bool DoListItemAction(int handle, int row, int action) override
  {
    OnDriver();
    return native.DoListItemAction(handle, row, action);
  }
  int TranslateAction(const std::string& name) override
  {
    OnDriver();
    return native.TranslateAction(name);
  }
  int RequestItemDetails(const std::string& mediaType, int dbId) override
  {
    OnDriver();
    return native.RequestItemDetails(mediaType, dbId);
  }
  bool ExecuteBuiltin(int windowId, const std::string& builtin) override
  {
    OnDriver();
    return native.ExecuteBuiltin(windowId, builtin);
  }
  std::string Localize(int id) override { OnDriver(); return native.Localize(id); }
  std::vector<std::pair<int, std::string>> GetStrings() override
  {
    OnDriver();
    return native.GetStrings();
  }
  std::string ExpandCondition(const std::string& condition) override
  {
    OnDriver();
    return native.ExpandCondition(condition);
  }
  bool SetSetting(const std::string& id, const std::string& value) override
  {
    OnDriver();
    return native.SetSetting(id, value);
  }
  int OpenTv(bool radio) override
  {
    OnDriver();
    return native.OpenTv(radio);
  }
  void CloseTv(int handle) override { OnDriver(); native.CloseTv(handle); }
  void SetTvGroup(int handle, int groupId) override
  {
    OnDriver();
    native.SetTvGroup(handle, groupId);
  }
  void WantTvGuide(int handle,
                   const std::vector<int64_t>& channels,
                   int64_t from,
                   int64_t to) override
  {
    OnDriver();
    native.WantTvGuide(handle, channels, from, to);
  }
  void ActOnTv(int handle, int64_t channel, unsigned int programme, TvAction action) override
  {
    OnDriver();
    native.ActOnTv(handle, channel, programme, action);
  }
  int OpenMediaWindow(int windowId) override
  {
    OnDriver();
    return native.OpenMediaWindow(windowId);
  }
  void SelectMediaItem(int handle, int row) override
  {
    OnDriver();
    native.SelectMediaItem(handle, row);
  }
  void CancelMediaLoad(int handle) override { OnDriver(); native.CancelMediaLoad(handle); }
  // not OnDriver(): called on any thread
  void SendPlayerCommand(const PlayerCommand& command) override
  {
    native.SendPlayerCommand(command);
  }
  // not OnDriver(): called on any thread
  void SetVideoArea(int windowId, float x, float y, float width, float height) override
  {
    native.SetVideoArea(windowId, x, y, width, height);
  }
  void SendMediaAction(int handle, int action, const std::string& text) override
  {
    OnDriver();
    native.SendMediaAction(handle, action, text);
  }
  void SendMediaCommand(int handle,
                        KODI::QTUI::MediaCommand command,
                        int value,
                        const std::string& text) override
  {
    OnDriver();
    native.SendMediaCommand(handle, command, value, text);
  }

private:
  void OnDriver()
  {
    if (std::this_thread::get_id() != m_mainThread)
      ++offThread;
  }

  static int Handle(std::vector<std::string>& names, const std::string& name)
  {
    auto it = std::find(names.begin(), names.end(), name);
    if (it != names.end())
      return static_cast<int>(it - names.begin());
    names.push_back(name);
    return static_cast<int>(names.size() - 1);
  }

  std::vector<std::string> m_boolNames;
  std::vector<std::string> m_labelNames;
  std::vector<int64_t> m_boolPolls = std::vector<int64_t>(1000);
  std::vector<int64_t> m_labelPolls = std::vector<int64_t>(1000);
  std::map<int, std::string> m_fallbacks;
  std::mutex m_mutex;
  std::map<std::string, int> loads;
  std::map<std::string, std::pair<int, int>> requests;
  std::thread::id m_mainThread{std::this_thread::get_id()};
};

const char* TYPES_QML = R"(
import QtQuick
import Kodi

Item {
    id: root
    property bool open: false
    readonly property color good: "#00ff00"
    readonly property color bad: "#ff0000"

    InfoBool { id: flag; expression: "flag" }
    InfoBool { id: empty; expression: "" }
    InfoLabel { id: name; text: "$INFO[name]" }
    InfoLabel { id: plain; text: "plain text" }
    InfoLabel { id: withFallback; text: "$INFO[nothing]"; fallback: "fallback" }
    ControlState { id: control; controlId: 9000 }
    ControlState { id: missing; controlId: 9999 }
    ContainerState { id: list; controlId: 50 }
    GroupState { id: group; controlId: 60 }

    Rectangle { x: 0; y: 1000; width: 50; height: 50; color: flag.value ? root.good : "#0000ff" }
    Rectangle { x: 100; y: 1000; width: 50; height: 50; color: empty.value ? root.good : root.bad }
    Rectangle {
        x: 200; y: 1000; width: 50; height: 50
        color: name.value === "alpha" ? root.good : (name.value === "beta" ? "#0000ff" : root.bad)
    }
    Rectangle {
        x: 300; y: 1000; width: 50; height: 50
        color: plain.value === "plain text" && withFallback.value === "fallback" ? root.good : root.bad
    }
    Rectangle {
        x: 400; y: 1000; width: 50; height: 50
        color: control.exists ? (control.focused ? root.good : "#0000ff") : root.bad
    }
    Rectangle { x: 500; y: 1000; width: 50; height: 50; color: missing.exists ? root.bad : root.good }
    Rectangle { x: 600; y: 1000; width: 50; height: 50; color: Kodi.color("probegreen") }
    Rectangle { x: 700; y: 1000; width: 50; height: 50; color: Kodi.color("80FF0000") }
    Rectangle { x: 600 + list.cursor * 100; y: 1100; width: 50; height: 50; color: root.good }
    Repeater {
        model: group.children
        Rectangle {
            required property var modelData
            required property int index
            x: index * 100; y: 1200; width: 50; height: 50
            color: modelData.type === "button" ? root.good : "#0000ff"
        }
    }
    // Followed every frame without changing.
    Repeater {
        model: 300
        Item {
            required property int index
            InfoBool { expression: "load" + index }
            InfoLabel { text: "$INFO[load" + index + "]" }
        }
    }
}
)";

const char* TEXTURES_QML = R"(
import QtQuick
import Kodi

Item {
    property bool open: false

    Texture { x: 0; y: 0; width: 100; height: 100; source: "red" }
    Texture { x: 100; y: 0; width: 100; height: 100; source: "white"; diffuse: "#80ff0000" }
    Texture { x: 200; y: 0; width: 100; height: 100; source: "half" }
    Texture {
        x: 0; y: 200; width: 300; height: 200; source: "nine"
        borderLeft: 10; borderTop: 10; borderRight: 10; borderBottom: 10
    }
    Texture {
        x: 0; y: 450; width: 100; height: 4; source: "nine"
        borderLeft: 10; borderTop: 10; borderRight: 10; borderBottom: 10
    }
    Texture { x: 400; y: 200; width: 100; height: 100; source: "wide"; aspect: Texture.Keep }
    Texture { x: 600; y: 200; width: 100; height: 100; source: "wide"; aspect: Texture.Keep; alignY: -1 }
    Texture { x: 800; y: 200; width: 100; height: 100; source: "wide"; aspect: Texture.Scale }
    Texture { x: 1000; y: 200; width: 100; height: 100; source: "wide"; aspect: Texture.Scale; alignX: -1 }
    Texture { x: 1200; y: 200; width: 100; height: 100; source: "small"; aspect: Texture.Center }
    Texture { x: 1400; y: 200; width: 100; height: 100; source: "wide"; flipX: true }
    Texture { x: 1600; y: 200; width: 100; height: 100; source: "" }
    Texture { id: missing; x: 1800; y: 200; width: 100; height: 100; source: "missing" }
    Rectangle {
        x: 1800; y: 400; width: 20; height: 20
        color: missing.status === Texture.Error ? "#00ff00" : "#ff0000"
    }
    Repeater {
        model: 50
        Texture {
            required property int index
            x: 2000 + index * 4; y: 0; width: 4; height: 4; source: "blue"
        }
    }
    Texture { x: 0; y: 600; width: 100; height: 100; source: "big" }
    InfoLabel { id: fadeSource; text: "$INFO[fadesource]" }
    Texture { x: 200; y: 600; width: 100; height: 100; source: fadeSource.value; fadeTime: 200 }
    Item {
        visible: hiddenShown.value
        InfoBool { id: hiddenShown; expression: "showhidden" }
        Texture { x: 600; y: 600; width: 100; height: 100; source: "hidden" }
    }
    InfoLabel { id: slowSource; text: "$INFO[slowsource]" }
    Texture { x: 400; y: 600; width: 100; height: 100; source: slowSource.value }
}
)";

const char* WIN_A_QML = R"(
import QtQuick
Item {
    property bool open: false
    Rectangle { x: 0; y: 1400; width: 200; height: 100; color: "#ff0000" }
}
)";

const char* WIN_B_QML = R"(
import QtQuick
Item {
    property bool open: false
    opacity: open ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 100 } }
    Rectangle { x: 100; y: 1400; width: 200; height: 100; color: "#0000ff" }
}
)";

const char* WIN_SCALED_QML = R"(
import QtQuick
Item {
    property bool open: false
    property int skinWidth: 1920
    property int skinHeight: 1080
    Rectangle { x: 960; y: 540; width: 10; height: 20; color: "#00ff00" }
}
)";

const char* BROKEN_QML = R"(
import QtQuick
Item {
    property bool open: false
    Rectangle { width: }
}
)";

// Objects in items that cannot be seen are not polled; what shows them updates them in the same frame.
const char* VISIBILITY_QML = R"(
import QtQuick
import Kodi

Item {
    id: root
    property bool open: false
    readonly property color good: "#00ff00"
    readonly property color bad: "#ff0000"

    // hidden by its own condition
    Item {
        y: 1600
        visible: shown.value
        InfoBool { id: shown; expression: "shown" }
        InfoLabel { id: own; text: "$INFO[own]" }
        Rectangle { width: 50; height: 50; color: own.value === "now" ? root.good : root.bad }
        Item {
            InfoLabel { id: inner; text: "$INFO[inner]" }
            Rectangle { x: 100; width: 50; height: 50; color: inner.value === "now" ? root.good : root.bad }
        }
        Item {
            visible: nested.value
            InfoBool { id: nested; expression: "nested" }
            Item {
                InfoLabel { id: deep; text: "$INFO[deep]" }
                Rectangle { x: 200; width: 50; height: 50; color: deep.value === "now" ? root.good : root.bad }
            }
        }
    }
    // fading out: transparent, still visible
    Item {
        opacity: 0
        InfoLabel { text: "$INFO[faded]" }
    }
    // a pooled item laid out by Qt.callLater(), as KContainer reuses its layouts
    Item {
        id: list
        y: 1700
        ContainerState { id: cs; controlId: 70; onCursorChanged: Qt.callLater(list.relayout) }
        function relayout() {
            cell.visible = cs.cursor >= 0;
            if (cs.cursor >= 0)
                cell.itemIndex = cs.cursor;
        }
        Item {
            id: cell
            visible: false
            property int itemIndex: -1
            Item {
                InfoLabel { id: item; text: "$INFO[item]"; containerId: 70; itemIndex: cell.itemIndex }
                InfoLabel { text: "$INFO[timed]"; containerId: 70; itemIndex: cell.itemIndex; infoUpdate: 100 }
                Rectangle {
                    width: 50; height: 50
                    color: item.value === "second" ? root.good : (item.value === "first" ? "#0000ff" : root.bad)
                }
            }
        }
    }
}
)";

bool WriteFile(const std::string& path, const char* text)
{
  FILE* f = std::fopen(path.c_str(), "w");
  if (!f)
    return false;
  std::fputs(text, f);
  std::fclose(f);
  return true;
}

// Frames until the scene is idle with no texture loading. \return the frames drawn
int Settle(CQtUiHost& host, int64_t& now)
{
  int draws = 0;
  int idle = 0;
  for (int i = 0; i < 500 && idle < 5; ++i)
  {
    bool drew = host.Frame(now += 16);
    while (host.IsLoading())
    {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      drew |= host.Frame(now);
    }
    draws += drew;
    idle = drew || host.IsAnimating() ? 0 : idle + 1;
  }
  return draws;
}

int CountDraws(CQtUiHost& host, int64_t& now, int frames)
{
  int draws = 0;
  for (int i = 0; i < frames; ++i)
    draws += host.Frame(now += 16);
  return draws;
}

bool Near(const Pixel& p, int r, int g, int b, int a, int tolerance = 3)
{
  return p.Near(r, g, b, a, tolerance);
}

void VisibilityChecks(CQtUiHost& host, CTestBackend& backend, CReader& reader, int64_t& now)
{
  backend.containers[70] = ContainerState{.exists = true, .itemCount = 2, .cursor = -1};
  backend.labels["item0"] = "first";
  backend.labels["item1"] = "second";
  Check(host.OpenWindow(40, "Visibility"), "the visibility window opens", host.GetError());
  Settle(host, now);

  auto polled = [&](const std::vector<std::string>& names)
  {
    std::vector<int64_t> before;
    for (const std::string& name : names)
      before.push_back(backend.Polls(name));
    CountDraws(host, now, 10);
    std::string polls;
    for (size_t i = 0; i < names.size(); ++i)
      polls += names[i] + "=" + std::to_string(backend.Polls(names[i]) - before[i]) + " ";
    return polls;
  };
  std::string polls = polled({"shown", "nested", "own", "inner", "deep", "faded", "item"});
  Check(polls == "shown=10 nested=0 own=0 inner=0 deep=0 faded=10 item=0 ",
        "only what can be seen and what shows a hidden item is polled", polls);

  backend.bools["shown"] = true;
  backend.bools["nested"] = true;
  backend.labels["own"] = backend.labels["inner"] = backend.labels["deep"] = "now";
  bool drew = host.Frame(now += 16);
  Check(drew && Near(reader.At(25, 1625), 0, 255, 0, 255) &&
            Near(reader.At(125, 1625), 0, 255, 0, 255) &&
            Near(reader.At(225, 1625), 0, 255, 0, 255),
        "a shown item is current in the frame that shows it",
        reader.At(25, 1625).Str() + reader.At(125, 1625).Str() + reader.At(225, 1625).Str());
  polls = polled({"shown", "nested", "own", "inner", "deep"});
  Check(polls == "shown=10 nested=10 own=10 inner=10 deep=10 ", "shown items are polled", polls);

  backend.containers[70].cursor = 0;
  drew = host.Frame(now += 16);
  Check(drew && Near(reader.At(25, 1725), 0, 0, 255, 255),
        "an item laid out by Qt.callLater() shows in the same frame", reader.At(25, 1725).Str());
  backend.containers[70].cursor = -1;
  host.Frame(now += 16);
  polls = polled({"item"});
  Check(Near(reader.At(25, 1725), 0, 0, 0, 0) && polls == "item=0 ",
        "a pooled item is not polled while hidden", polls);
  backend.containers[70].cursor = 1;
  drew = host.Frame(now += 16);
  Check(drew && Near(reader.At(25, 1725), 0, 255, 0, 255),
        "a reused item shows its new item in the frame that shows it", reader.At(25, 1725).Str());

  backend.itemGenerations[1] = 5;
  host.Frame(now += 16);
  backend.labels["item1"] = "changed";
  polls = polled({"item", "timed"});
  Check(polls == "item=0 timed=1 " || polls == "item=0 timed=2 ",
        "an item label is evaluated again only when its item changes or infoUpdate passes", polls);
  backend.itemGenerations[1] = 6;
  drew = host.Frame(now += 16);
  Check(drew && Near(reader.At(25, 1725), 255, 0, 0, 255),
        "a changed item updates its labels in that frame", reader.At(25, 1725).Str());

  backend.bools["shown"] = false;
  backend.labels["inner"] = "later";
  CountDraws(host, now, 2);
  backend.bools["shown"] = true;
  drew = host.Frame(now += 16);
  Check(drew && Near(reader.At(125, 1625), 255, 0, 0, 255),
        "an item shown again catches up in that frame", reader.At(125, 1625).Str());

  host.DestroyAllWindows();
  Settle(host, now);
}

// \return the skin directory of its windows
std::string KodiChecks(CQtUiHost& host, CTestBackend& backend, CReader& reader, int64_t& now)
{
  char dirTemplate[] = "/tmp/qtui-probe-XXXXXX";
  const std::string dir = mkdtemp(dirTemplate);
  WriteFile(dir + "/Types.qml", TYPES_QML);
  WriteFile(dir + "/Textures.qml", TEXTURES_QML);
  WriteFile(dir + "/WinA.qml", WIN_A_QML);
  WriteFile(dir + "/WinB.qml", WIN_B_QML);
  WriteFile(dir + "/WinScaled.qml", WIN_SCALED_QML);
  WriteFile(dir + "/Broken.qml", BROKEN_QML);
  WriteFile(dir + "/Visibility.qml", VISIBILITY_QML);
  host.SetSkinDir(dir);

  Check(host.HasWindow("Types") && !host.HasWindow("Nope"), "HasWindow finds the QML files");
  Check(!host.OpenWindow(1, "Nope") && !host.GetError().empty(),
        "a missing window fails to open", host.GetError());
  Check(!host.OpenWindow(2, "Broken") && host.GetError().find("Broken.qml:5") != std::string::npos,
        "a QML error names file and line", host.GetError());

  // Types and polling
  backend.labels["name"] = "alpha";
  backend.controls[9000] = ControlState{.exists = true, .visible = true, .focused = false};
  backend.containers[50] = ContainerState{.exists = true, .itemCount = 5, .cursor = 1};
  backend.groups[60] = {{1, "button"}, {2, "button"}, {3, "label"}};
  Check(host.OpenWindow(10000, "Types"), "a window opens", host.GetError());
  Settle(host, now);

  Check(backend.boolWindows["flag"] == 10000, "objects know their window",
        std::to_string(backend.boolWindows["flag"]));
  Check(Near(reader.At(25, 1025), 0, 0, 255, 255), "InfoBool false", reader.At(25, 1025).Str());
  Check(Near(reader.At(125, 1025), 0, 255, 0, 255), "an empty InfoBool is true");
  Check(Near(reader.At(225, 1025), 0, 255, 0, 255), "InfoLabel resolves through the backend");
  Check(Near(reader.At(325, 1025), 0, 255, 0, 255), "plain text and fallback");
  Check(backend.labelRegistrations == 302, "a label without $ never asks the backend",
        std::to_string(backend.labelRegistrations) + " registrations");
  Check(Near(reader.At(425, 1025), 0, 0, 255, 255), "ControlState exists, not focused");
  Check(Near(reader.At(525, 1025), 0, 255, 0, 255), "a control not in the backend does not exist");
  Check(Near(reader.At(625, 1025), 0, 255, 0, 255), "Kodi.color by name");
  Check(Near(reader.At(725, 1025), 128, 0, 0, 128), "Kodi.color of AARRGGBB",
        reader.At(725, 1025).Str());
  Check(Near(reader.At(725, 1125), 0, 255, 0, 255), "ContainerState cursor");
  Check(Near(reader.At(25, 1225), 0, 255, 0, 255) && Near(reader.At(225, 1225), 0, 0, 255, 255) &&
            Near(reader.At(325, 1225), 0, 0, 0, 0),
        "GroupState children");

  int64_t calls = backend.getCalls;
  int draws = CountDraws(host, now, 100);
  // 300 + 300 in the repeater, flag, name and withFallback
  Check(draws == 0 && backend.getCalls - calls == 100 * 603,
        "unchanged state is polled every frame and draws nothing",
        std::to_string(draws) + " draws, " + std::to_string(backend.getCalls - calls) + " polls");
  auto t0 = std::chrono::steady_clock::now();
  for (int i = 0; i < 1000; ++i)
    host.Frame(now += 16);
  std::printf("time: idle frame with 603 polled objects %.4f ms\n",
              Ms(std::chrono::steady_clock::now() - t0) / 1000);

  backend.bools["flag"] = true;
  draws = CountDraws(host, now, 100);
  Check(draws == 1 && Near(reader.At(25, 1025), 0, 255, 0, 255),
        "an InfoBool change draws once", std::to_string(draws) + " draws in 100 frames");
  backend.labels["name"] = "beta";
  draws = CountDraws(host, now, 100);
  Check(draws == 1 && Near(reader.At(225, 1025), 0, 0, 255, 255),
        "an InfoLabel change draws once", std::to_string(draws) + " draws in 100 frames");
  backend.controls[9000].focused = true;
  draws = CountDraws(host, now, 100);
  Check(draws == 1 && Near(reader.At(425, 1025), 0, 255, 0, 255),
        "a ControlState change draws once", std::to_string(draws) + " draws in 100 frames");
  backend.containers[50].cursor = 0;
  draws = CountDraws(host, now, 100);
  Check(draws == 1 && Near(reader.At(625, 1125), 0, 255, 0, 255) &&
            Near(reader.At(725, 1125), 0, 0, 0, 0),
        "a ContainerState change draws once", std::to_string(draws) + " draws in 100 frames");
  backend.groups[60].pop_back();
  draws = CountDraws(host, now, 100);
  Check(draws == 1 && Near(reader.At(225, 1225), 0, 0, 0, 0), "a GroupState change draws once",
        std::to_string(draws) + " draws in 100 frames");

  // Textures
  backend.labels["fadesource"] = "red";
  Check(host.OpenWindow(10001, "Textures"), "the texture window opens", host.GetError());
  Settle(host, now);
  Snapshot(reader, "textures");
  Check(!backend.loadedOnMainThread, "textures load on worker threads");
  Check(Near(reader.At(50, 50), 255, 0, 0, 255), "a texture is drawn", reader.At(50, 50).Str());
  Check(Near(reader.At(150, 50), 128, 0, 0, 128), "diffuse multiplies, premultiplied",
        reader.At(150, 50).Str());
  Check(Near(reader.At(250, 50), 128, 128, 128, 128), "straight alpha is premultiplied",
        reader.At(250, 50).Str());

  const bool nine = Near(reader.At(5, 205), 0, 0, 255, 255) &&
                    Near(reader.At(150, 205), 0, 255, 0, 255) &&
                    Near(reader.At(5, 300), 0, 255, 0, 255) &&
                    Near(reader.At(150, 300), 255, 0, 0, 255) &&
                    Near(reader.At(294, 394), 0, 0, 255, 255) &&
                    Near(reader.At(295, 300), 0, 255, 0, 255) &&
                    Near(reader.At(270, 300), 255, 0, 0, 255);
  Check(nine, "nine-patch keeps its borders",
        reader.At(5, 205).Str() + reader.At(150, 205).Str() + reader.At(5, 300).Str() +
            reader.At(150, 300).Str() + reader.At(294, 394).Str() + reader.At(295, 300).Str() + reader.At(270, 300).Str());
  Check(!Near(reader.At(50, 445), 0, 0, 0, 0) && !Near(reader.At(50, 459), 0, 0, 0, 0) &&
            Near(reader.At(50, 442), 0, 0, 0, 0) && Near(reader.At(50, 462), 0, 0, 0, 0),
        "borders keep their size in an item smaller than them, overlapping",
        reader.At(50, 442).Str() + reader.At(50, 445).Str() + reader.At(50, 459).Str() +
            reader.At(50, 462).Str());
  Check(Near(reader.At(450, 215), 0, 0, 0, 0) && Near(reader.At(425, 250), 255, 0, 0, 255) &&
            Near(reader.At(475, 250), 0, 0, 255, 255) && Near(reader.At(450, 285), 0, 0, 0, 0),
        "Keep fits and centres");
  Check(Near(reader.At(625, 240), 255, 0, 0, 255) && Near(reader.At(625, 260), 0, 0, 0, 0),
        "Keep with alignY -1 sits at the top");
  Check(Near(reader.At(825, 250), 255, 0, 0, 255) && Near(reader.At(875, 250), 0, 0, 255, 255),
        "Scale fills and crops the middle", reader.At(825, 250).Str() + reader.At(875, 250).Str());
  Check(Near(reader.At(1075, 250), 255, 0, 0, 255), "Scale with alignX -1 crops from the left",
        reader.At(1075, 250).Str());
  Check(Near(reader.At(1250, 250), 0, 255, 0, 255) && Near(reader.At(1235, 250), 0, 0, 0, 0) &&
            Near(reader.At(1265, 250), 0, 0, 0, 0),
        "Center keeps the texture's size");
  Check(Near(reader.At(1425, 250), 0, 0, 255, 255) && Near(reader.At(1475, 250), 255, 0, 0, 255),
        "flipX mirrors");
  Check(Near(reader.At(1650, 250), 0, 0, 0, 0) && Near(reader.At(1850, 250), 0, 0, 0, 0),
        "empty and missing sources draw nothing");
  Check(Near(reader.At(1810, 410), 0, 255, 0, 255), "a missing texture reports Error");
  const auto loads = backend.Loads();
  Check(loads.at("blue") == 1 && Near(reader.At(2197, 2), 0, 0, 255, 255),
        "50 items of one texture load it once", std::to_string(loads.at("blue")) + " loads");
  const auto big = backend.Request("big");
  Check(big.first > 0 && big.first <= 128 && big.second > 0 && big.second <= 128,
        "a large texture is decoded at the drawn size",
        std::to_string(big.first) + "x" + std::to_string(big.second));
  Check(CountDraws(host, now, 100) == 0, "the texture window is idle");
  Check(backend.Loads().count("hidden") == 0, "a hidden texture is not loaded");
  backend.bools["showhidden"] = true;
  Settle(host, now);
  Check(backend.Loads().count("hidden") == 1 && Near(reader.At(650, 650), 255, 0, 0, 255),
        "it loads when shown", reader.At(650, 650).Str());

  backend.labels["fadesource"] = "blue";
  host.Frame(now += 16);
  int64_t fadeStart = now;
  while (now < fadeStart + 100)
    host.Frame(now += 4);
  Pixel mid = reader.At(250, 650);
  Check(mid.r > 40 && mid.r < 100 && mid.b > 100 && mid.b < 160 && host.IsAnimating(),
        "fadeTime crossfades the old texture into the new", mid.Str());
  while (now < fadeStart + 250)
    host.Frame(now += 16);
  Check(Near(reader.At(250, 650), 0, 0, 255, 255) && Settle(host, now) == 0,
        "the crossfade ends on the new texture and idles", reader.At(250, 650).Str());

  backend.labels["slowsource"] = "slow";
  double worst = 0;
  int frames = 0;
  while (frames < 200 && !Near(reader.At(450, 650), 255, 0, 0, 255))
  {
    t0 = std::chrono::steady_clock::now();
    host.Frame(now += 16);
    worst = std::max(worst, Ms(std::chrono::steady_clock::now() - t0));
    ++frames;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  Check(frames > 5 && frames < 200 && worst < 50,
        "a slow texture does not block frames",
        std::to_string(frames) + " frames, slowest " + std::to_string(worst) + " ms");
  Settle(host, now);

  // Windows
  Check(host.OpenWindow(20, "WinA") && host.OpenWindow(21, "WinB"), "two more windows open");
  host.SetWindowOrder({10000, 10001, 20, 21});
  Settle(host, now);
  Check(Near(reader.At(150, 1450), 0, 0, 255, 255), "the last window in the order is on top");
  host.SetWindowOrder({10000, 10001, 21, 20});
  Settle(host, now);
  Check(Near(reader.At(150, 1450), 255, 0, 0, 255), "SetWindowOrder restacks",
        reader.At(150, 1450).Str());

  host.CloseWindow(21);
  host.Frame(now += 16);
  Check(host.IsAnimating(), "closing starts the close animation");
  Settle(host, now);
  Check(Near(reader.At(250, 1450), 0, 0, 0, 0), "the closed window faded out (open = false)");
  Check(host.OpenWindow(21, "WinB"), "a closing window reopens");
  Settle(host, now);
  Check(Near(reader.At(250, 1450), 0, 0, 255, 255), "the reopened window is back");
  host.DestroyWindow(20);
  Check(Settle(host, now) >= 1 && Near(reader.At(50, 1450), 0, 0, 0, 0) &&
            Near(reader.At(250, 1450), 0, 0, 255, 255),
        "DestroyWindow removes only that window");

  Check(host.OpenWindow(30, "WinScaled"), "a 1920x1080 window opens");
  Settle(host, now);
  Check(Near(reader.At(1930, 1110), 0, 255, 0, 255) && Near(reader.At(1945, 1090), 0, 0, 0, 0) &&
            Near(reader.At(1930, 1125), 0, 0, 0, 0) && Near(reader.At(1915, 1090), 0, 0, 0, 0),
        "a 1920x1080 window is scaled to 3840x2160");

  host.DestroyAllWindows();
  Settle(host, now);
  Check(Near(reader.At(50, 50), 0, 0, 0, 0) && Near(reader.At(25, 1025), 0, 0, 0, 0) &&
            Near(reader.At(1930, 1110), 0, 0, 0, 0),
        "DestroyAllWindows clears the scene");
  calls = backend.getCalls;
  CountDraws(host, now, 10);
  Check(backend.getCalls == calls, "destroyed windows are no longer polled");
  Check(Settle(host, now) == 0, "the empty scene is idle");
  Check(host.OpenWindow(10000, "Types"), "a window opens again from the cached component");
  Settle(host, now);
  Check(Near(reader.At(25, 1025), 0, 255, 0, 255), "the reopened window has the current state");
  host.DestroyAllWindows();
  Settle(host, now);

  VisibilityChecks(host, backend, reader, now);
  return dir;
}

const char* TEXT_QML = R"(
import QtQuick

Item {
    Rectangle { width: 1920; height: 2160; color: "#203040" }
    Column {
        x: 40; y: 40; spacing: 8
        Repeater {
            model: [11, 13, 16, 20, 24, 32, 48, 72, 110, 160]
            Text {
                required property int modelData
                text: "Sphinx of black quartz, judge my vow 0123456789 " + modelData
                color: "white"; font.pixelSize: modelData
            }
        }
        Text { text: "Native rendering 22"; renderType: Text.NativeRendering
               color: "#ffe080"; font.pixelSize: 22 }
        Text { text: "Bold italic outline"; font { bold: true; italic: true; pixelSize: 90 }
               color: "white"; style: Text.Outline; styleColor: "#ff2060" }
        Text { text: "Rotated"; rotation: 7; color: "white"; font.pixelSize: 80 }
        Text { text: "Translucent"; color: "#80ffffff"; font.pixelSize: 80 }
    }
)" R"(
    Text { x: 2000; y: 200; width: 1700; wrapMode: Text.WordWrap; color: "#c0ffffff"
           font.pixelSize: 36
           text: "Text over nothing: glyph edges over a transparent background, " +
                 "premultiplied, must come out the same in both renderers." }
    Text { x: 2000; y: 600; text: "Large over nothing"; color: "#ffffff"; font.pixelSize: 200 }
    Text { x: 2000; y: 900; text: "Scaled"; color: "#ff8040"; font.pixelSize: 40; scale: 3.5
           transformOrigin: Item.TopLeft }
}
)";

// Hidden changes: a hidden group (A) that shrinks and changes colour, a hidden rectangle that a
// visible ShaderEffectSource shows, a layer while the whole window is hidden.
const char* HIDDEN_QML = R"(
import QtQuick

Item {
    id: root
    property bool hideAll: false
    property bool cyan: false
    visible: !hideAll
    property bool showA: false
    property bool shrink: false
    property bool yellow: false
    property bool magenta: false
    Rectangle { width: 1000; height: 1000; color: "black" }
    Item {
        visible: root.showA
        Rectangle { width: 100; height: 100; color: root.yellow ? "yellow" : "red" }
        Repeater {
            model: root.shrink ? 5 : 20
            Rectangle {
                required property int index
                x: 200 + index * 10; width: 8; height: 8; color: "white"
            }
        }
    }
    Rectangle { id: fed; visible: false; width: 100; height: 100
                color: root.magenta ? "magenta" : "blue" }
    ShaderEffectSource { x: 300; y: 300; width: 100; height: 100; sourceItem: fed; live: true }
    Item { x: 500; width: 100; height: 100; layer.enabled: true
           Rectangle { anchors.fill: parent; color: root.cyan ? "cyan" : "green" } }
}
)";

void HiddenChecks(KODI::QTUI::CQtUiHost& host, const CReader& reader, int64_t& now)
{
  host.LoadData(HIDDEN_QML, "hidden.qml");
  Settle(host, now);
  const Pixel fedBefore = reader.At(350, 350);
  const uint64_t synced = host.GetPresentInfo().syncedWithoutPage;
  host.SetRootProperty("shrink", true);
  host.SetRootProperty("yellow", true);
  const bool drew = host.Frame(now += 16);
  Check(!drew && host.GetPresentInfo().syncedWithoutPage > synced &&
            reader.At(350, 350).Near(0, 0, 255, 255),
        "a frame whose changes are all hidden is synchronised without a page",
        std::string(drew ? "drawn" : "not drawn") + ", " + fedBefore.Str());
  host.SetRootProperty("magenta", true);
  Settle(host, now);
  const Pixel fed = reader.At(350, 350);
  Check(fed.Near(255, 0, 255, 255), "a hidden item a visible effect shows is drawn", fed.Str());
  host.SetRootProperty("showA", true);
  Settle(host, now);
  const Pixel a = reader.At(50, 50), kept = reader.At(244, 4), gone = reader.At(254, 4);
  Check(a.Near(255, 255, 0, 255) && kept.Near(255, 255, 255, 255) && gone.Near(0, 0, 0, 255),
        "the first page after frames without one has their changes",
        a.Str() + " " + kept.Str() + " " + gone.Str());

  host.SetRootProperty("hideAll", true);
  Settle(host, now);
  host.SetRootProperty("cyan", true);
  const bool layerDrew = host.Frame(now += 16);
  host.SetRootProperty("hideAll", false);
  Settle(host, now);
  const Pixel layer = reader.At(550, 50);
  Check(!layerDrew && layer.Near(0, 255, 255, 255),
        "a layer in a hidden window changes with no page, and shows its change when shown",
        std::string(layerDrew ? "drawn, " : "not drawn, ") + layer.Str());
}

// For the Vulkan checks: one square in four colours.
const char* VK_SCENE = R"(
import QtQuick

Item {
    id: root
    property bool a: false
    property bool b: false
    Rectangle {
        width: 400; height: 400
        color: root.a ? (root.b ? "#ff0000" : "#00ff00") : (root.b ? "#0000ff" : "#ffffff")
    }
}
)";

void Show(CQtUiHost& host, int colour)
{
  host.SetRootProperty("a", colour & 1);
  host.SetRootProperty("b", colour & 2);
}

bool Shows(const Pixel& p, int colour)
{
  static const Pixel COLOURS[4] = {
      {255, 255, 255, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}, {255, 0, 0, 255}};
  const Pixel& c = COLOURS[colour];
  return p.Near(c.r, c.g, c.b, c.a);
}

std::string Join(const std::vector<uint64_t>& values)
{
  std::string s;
  for (const uint64_t v : values)
    s += (s.empty() ? "" : " ") + std::to_string(v);
  return s;
}

bool Signalled(int fence)
{
  pollfd p{fence, POLLIN, 0};
  return fence < 0 || poll(&p, 1, 0) == 1;
}

// A GL reader slow enough to be still reading when the host draws: draws a texture over a
// 3840x2160 target of its own many times, flushed and not waited for.
class CSlowReader
{
public:
  explicit CSlowReader(int targets)
  {
    const char* vs = "#version 300 es\n"
                     "out vec2 uv;\n"
                     "void main() {\n"
                     "  uv = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1));\n"
                     "  gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);\n"
                     "}\n";
    const char* fs = "#version 300 es\n"
                     "precision mediump float;\n"
                     "uniform sampler2D tex;\n"
                     "in vec2 uv;\n"
                     "out vec4 colour;\n"
                     "void main() { colour = texture(tex, uv); }\n";
    m_program = glCreateProgram();
    for (const auto& [type, source] : {std::pair{GL_VERTEX_SHADER, vs}, {GL_FRAGMENT_SHADER, fs}})
    {
      const GLuint shader = glCreateShader(type);
      glShaderSource(shader, 1, &source, nullptr);
      glCompileShader(shader);
      glAttachShader(m_program, shader);
      glDeleteShader(shader);
    }
    glLinkProgram(m_program);
    m_textures.resize(targets);
    m_fbos.resize(targets);
    glGenTextures(targets, m_textures.data());
    glGenFramebuffers(targets, m_fbos.data());
    for (int i = 0; i < targets; ++i)
    {
      glBindTexture(GL_TEXTURE_2D, m_textures[i]);
      glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, WIDTH, HEIGHT);
      glBindFramebuffer(GL_FRAMEBUFFER, m_fbos[i]);
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_textures[i], 0);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
  }
  ~CSlowReader()
  {
    glDeleteFramebuffers(static_cast<GLsizei>(m_fbos.size()), m_fbos.data());
    glDeleteTextures(static_cast<GLsizei>(m_textures.size()), m_textures.data());
    glDeleteProgram(m_program);
  }
  void Read(int target, GLuint texture, int quads)
  {
    glBindFramebuffer(GL_FRAMEBUFFER, m_fbos[target]);
    glViewport(0, 0, WIDTH, HEIGHT);
    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glUseProgram(m_program);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    for (int i = 0; i < quads; ++i)
      glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glFlush();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
  }
  //! Row 0 of the target is row 0 of what was read.
  Pixel At(int target, int x, int y)
  {
    Pixel p{};
    glBindFramebuffer(GL_FRAMEBUFFER, m_fbos[target]);
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &p);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return p;
  }

private:
  GLuint m_program{0};
  std::vector<GLuint> m_textures;
  std::vector<GLuint> m_fbos;
};

void DeviceLossCheck(CQtUiHost& host,
                     CTestBackend& backend,
                     CReader& reader,
                     int64_t& now,
                     uint64_t& maxId,
                     const char* what)
{
  const std::vector<unsigned char> before = reader.Picture(WIDTH, HEIGHT);
  int loadsBefore = 0;
  for (const auto& [url, count] : backend.Loads())
    loadsBefore += count;
  const uint64_t losses = host.GetVulkanInfo().deviceLosses;
  host.SimulateDeviceLoss();
  const bool drew = host.Frame(now += 16);
  Check(!drew && host.GetVulkanInfo().deviceLosses == losses + 1 && !host.GetError().empty(),
        (std::string("a lost device is reported: ") + what).c_str(), host.GetError());
  Settle(host, now);
  int loadsAfter = 0;
  for (const auto& [url, count] : backend.Loads())
    loadsAfter += count;
  const CQtUiBuffer after = host.AcquireBuffer();
  const SDiff d = Compare(before, reader.Picture(WIDTH, HEIGHT), WIDTH);
  Check(after && after.Info().id > maxId && d.max <= SAME_TOLERANCE,
        "after it the host draws the same picture into new buffers",
        d.Str() + ", buffer " + std::to_string(after.Info().id) + " after " +
            std::to_string(maxId) + ", images loaded again: " +
            std::to_string(loadsAfter - loadsBefore));
  maxId = after.Info().id;
}

//! Buffers drawn by Vulkan or, threaded, by OpenGL ES; \p vulkan for device losses.
void VulkanChecks(CQtUiHost& host,
                  CTestBackend& backend,
                  CReader& reader,
                  CQtUiGlImport& import,
                  int64_t& now,
                  const std::string& kodiDir,
                  bool vulkan)
{
  Check(host.LoadData(VK_SCENE, "vulkan.qml"), "the Vulkan check scene loads", host.GetError());
  Show(host, 0);
  Settle(host, now);
  const int count = host.GetVulkanInfo().bufferCount;

  // Round the buffers, each keeping its id.
  std::vector<uint64_t> ids;
  uint64_t serial = 0;
  bool drew = true;
  bool rising = true;
  bool shows = true;
  for (int i = 0; i < 2 * count; ++i)
  {
    Show(host, 1 + i % 3);
    drew = host.Frame(now += 16) && drew;
    const CQtUiBuffer b = host.AcquireBuffer();
    ids.push_back(b.Info().id);
    rising = rising && b.Serial() > serial;
    serial = b.Serial();
    shows = shows && Shows(reader.At(b, 200, 200), 1 + i % 3);
  }
  bool rotates = std::set<uint64_t>(ids.begin(), ids.end()).size() == static_cast<size_t>(count);
  for (int i = 1; i < 2 * count; ++i)
    rotates = rotates && ids[i] != ids[i - 1] && (i < count || ids[i] == ids[i - count]);
  Check(drew && rotates && rising && shows, "frames go round the buffers, which keep their ids",
        Join(ids));
  uint64_t maxId = *std::max_element(ids.begin(), ids.end());

  Settle(host, now);
  const uint64_t drawn = host.GetVulkanInfo().drawn;
  serial = host.AcquireBuffer().Serial();
  const int idleDraws = CountDraws(host, now, 100);
  Check(idleDraws == 0 && host.GetVulkanInfo().drawn == drawn &&
            host.AcquireBuffer().Serial() == serial,
        "an idle scene draws into no buffer");

  // Holding.
  Show(host, 0);
  host.Frame(now += 16);
  std::vector<CQtUiBuffer> held{host.AcquireBuffer()};
  std::vector<int> heldColours{0};
  std::vector<uint64_t> others;
  drew = true;
  for (int i = 0; i < 6; ++i)
  {
    Show(host, 1 + i % 3);
    drew = host.Frame(now += 16) && drew;
    others.push_back(host.AcquireBuffer().Info().id);
  }
  Check(drew && Shows(reader.At(held[0], 200, 200), 0) &&
            std::find(others.begin(), others.end(), held[0].Info().id) == others.end(),
        "a held buffer is not drawn into",
        std::to_string(held[0].Info().id) + " held; drawn: " + Join(others));
  while (static_cast<int>(held.size()) < count)
  {
    const int colour = 1 + static_cast<int>(held.size()) % 2;
    Show(host, colour);
    host.Frame(now += 16);
    held.push_back(host.AcquireBuffer());
    heldColours.push_back(colour);
  }
  const uint64_t starved = host.GetVulkanInfo().starved;
  Show(host, 3);
  drew = host.Frame(now += 16);
  bool kept = true;
  for (size_t i = 0; i < held.size(); ++i)
    kept = kept && Shows(reader.At(held[i], 200, 200), heldColours[i]);
  Check(!drew && host.GetVulkanInfo().starved == starved + 1 && kept,
        "with every buffer held nothing is drawn over");
  held.pop_back();
  drew = host.Frame(now += 16);
  Check(drew && Shows(reader.At(200, 200), 3), "the frame is drawn once a buffer is released",
        reader.At(200, 200).Str());
  held.clear();

  // Readers: a buffer still being read is avoided while another is free, waited for on the GPU
  // when none is, and never drawn over before its reads are done.
  CSlowReader slow(count);
  int quads = 300;
  {
    const CQtUiBuffer b = host.AcquireBuffer();
    glFinish();
    const auto t0 = std::chrono::steady_clock::now();
    slow.Read(0, import.Texture(b), quads);
    glFinish();
    const double ms = Ms(std::chrono::steady_clock::now() - t0);
    quads = std::clamp(static_cast<int>(quads * 250 / std::max(ms, 1.0)), 300, 20000);
    std::printf("slow reader: %d quads, about 250 ms of GPU time\n", quads);
  }
  Show(host, 0);
  host.Frame(now += 16);
  uint64_t read = 0;
  {
    const CQtUiBuffer b = host.AcquireBuffer();
    read = b.Info().id;
    slow.Read(0, import.Texture(b), quads);
  }
  uint64_t waits = host.GetVulkanInfo().readerWaits;
  std::vector<uint64_t> next;
  for (const int colour : {1, 2})
  {
    Show(host, colour);
    host.Frame(now += 16);
    next.push_back(host.AcquireBuffer().Info().id);
  }
  Check(next[0] != read && host.GetVulkanInfo().readerWaits == waits,
        "a buffer still being read is not drawn into while another is free",
        std::to_string(read) + " read; drawn: " + Join(next));
  Check(Shows(slow.At(0, 200, 200), 0), "the reader read the picture it was given",
        slow.At(0, 200, 200).Str());

  // Every buffer drawn and held, then all read at once.
  glFinish();
  std::vector<uint64_t> reads;
  for (int k = 0; k < count; ++k)
  {
    Show(host, k);
    host.Frame(now += 16);
    held.push_back(host.AcquireBuffer());
    reads.push_back(held.back().Info().id);
  }
  for (int k = 0; k < count; ++k)
    slow.Read(k, import.Texture(held[k]), quads);
  held.clear();
  waits = host.GetVulkanInfo().readerWaits;
  // a colour none of the held pages has
  const int fresh = count % 4;
  Show(host, fresh);
  const auto t0 = std::chrono::steady_clock::now();
  drew = host.Frame(now += 16);
  const double blocked = Ms(std::chrono::steady_clock::now() - t0);
  Check(drew && host.GetVulkanInfo().readerWaits == waits + 1 &&
            std::set<uint64_t>(reads.begin(), reads.end()).size() == static_cast<size_t>(count),
        "with every buffer being read the frame waits for its readers on the GPU",
        "read: " + Join(reads) + "; Frame() took " + std::to_string(blocked) + " ms");
  bool readersSaw = Shows(reader.At(200, 200), fresh);
  std::string saw;
  for (int k = 0; k < count; ++k)
  {
    readersSaw = readersSaw && Shows(slow.At(k, 200, 200), k);
    saw += slow.At(k, 200, 200).Str();
  }
  Check(readersSaw, "each reader saw its picture and the frame after them is complete", saw);

  {
    const CQtUiBuffer b = host.AcquireBuffer();
    const int fence = b.DupFence();
    dma_buf_export_sync_file writers{DMA_BUF_SYNC_READ, -1};
    const bool exported =
        ioctl(b.Info().planes[0].fd, DMA_BUF_IOCTL_EXPORT_SYNC_FILE, &writers) == 0;
    // OpenGL ES, and Vulkan with QT_VULKAN_ASYNC_OFFSCREEN, publish the frame with its fence
    // pending; -1 is one that has signalled.
    pollfd p[2] = {{fence, POLLIN, 0}, {writers.fd, POLLIN, 0}};
    const bool signals = (fence < 0 || poll(&p[0], 1, 1000) == 1) && exported &&
                         poll(&p[1], 1, 1000) == 1;
    Check(signals, "a frame's fence, also the dma-buf's write fence, signals");
    if (fence >= 0)
      close(fence);
    if (writers.fd >= 0)
      close(writers.fd);
  }

  // Device loss with images, then with native windows and their shaders after a skin reload.
  host.SetRootProperty("visible", false);
  host.SetSkinDir(kodiDir);
  Check(host.OpenWindow(10001, "Textures"), "the texture window opens again", host.GetError());
  Settle(host, now);
  if (vulkan)
    DeviceLossCheck(host, backend, reader, now, maxId, "texture window");
  host.DestroyAllWindows();
  Settle(host, now);

  const char* skin = std::getenv("QTUI_NATIVE_SKIN");
  if (!skin)
  {
    std::printf("SKIP the native Home on Vulkan (QTUI_NATIVE_SKIN is not set)\n");
    return;
  }
  host.SetSkinDir(skin);
  host.SetDevicePixelRatio(2.0);
  Check(host.OpenWindow(10000, "Home"), "the native Home opens after a skin reload",
        host.GetError());
  Settle(host, now);
  Snapshot(reader, "home");
  if (vulkan)
    DeviceLossCheck(host, backend, reader, now, maxId, "native Home");
  host.DestroyAllWindows();
  Settle(host, now);
  host.SetDevicePixelRatio(1.0);
}

const char* PRESENT_QML = R"(
import QtQuick

Item {
    id: root
    property bool moving: false
    property bool shown: true
    property int slowMs: 0
    property int frames: 0
    Rectangle {
        y: 1000; width: 8; height: 40; color: "white"; visible: root.shown
        NumberAnimation on x { running: root.moving; from: 0; to: 36000; duration: 36000 }
        // every fourth frame takes longer than a refresh
        onXChanged: {
            if (root.slowMs > 0 && ++root.frames % 4 == 0) {
                const end = Date.now() + root.slowMs;
                while (Date.now() < end) {}
            }
        }
    }
}
)";

// A list activated by an animation, an item's details asked for and the list closed by timers: all
// on the Qt thread outside the driver's calls.
const char* LATER_QML = R"(
import QtQuick
import Kodi

Item {
    id: root
    property bool go: false
    property bool due: false
    property bool hold: false
    property var held: null
    onHoldChanged: held = dir.itemAt(0)
    property bool ask: false
    property bool leave: false
    property bool gone: false
    DirectoryModel { id: dir; path: "test://later"; active: root.due && !root.gone }
    NumberAnimation on opacity {
        running: root.go; from: 1; to: 0.99; duration: 50
        onFinished: root.due = true
    }
    Timer { running: root.ask; interval: 50; onTriggered: root.held.loadDetails() }
    Timer { running: root.leave; interval: 50; onTriggered: root.gone = true }

    // A condition made and a label asked for between calls, and what each said then.
    property bool make: false
    property bool made: false
    property bool label: false
    property bool asking: false
    property var madeValue
    property string askedPlot: "unset"
    readonly property string plot: root.asking && dir.infoRevision >= 0 ? dir.infoLater(0, "ListItem.Plot") : ""
    Instantiator {
        id: made
        active: root.made
        model: 1
        delegate: InfoBool { expression: "Probe.Later"; provisional: true }
    }
    Timer {
        running: root.make; interval: 50
        onTriggered: { root.made = true; root.madeValue = made.object ? made.object.value : null }
    }
    Timer {
        running: root.label; interval: 50
        onTriggered: { root.asking = true; root.askedPlot = root.plot }
    }
    // TV calls between rendezvous
    TvModel { id: tv }
    property bool tvAsk: false
    Timer {
        running: root.tvAsk; interval: 50
        onTriggered: { tv.want(0, 0, 0, 1000); tv.act(0, 0, "switch"); tv.group = 9 }
    }
    // A window's list a timer activates
    property bool itemsAsk: false
    property bool itemsActive: false
    WindowItems { control: 50; active: root.itemsActive }
    Timer { running: root.itemsAsk; interval: 50; onTriggered: root.itemsActive = true }
    // An add-on's status a timer asks for, and what it said then
    property bool addonAsk: false
    property var addon: null
    property var addonAtOnce
    Timer {
        running: root.addonAsk; interval: 50
        onTriggered: { root.addon = Kodi.addons.status("script.probe"); root.addonAtOnce = root.addon.enabled }
    }
    property bool addonReport: false
    onAddonReportChanged: Kodi.execute("addon " + root.addonAtOnce + " " + root.addon.enabled)
    property bool report: false
    onReportChanged: Kodi.execute("report " + root.madeValue + " " + (made.object ? made.object.value : null)
                                  + " [" + root.askedPlot + "] [" + root.plot + "]")
}
)";

// A move that reaches Kodi: declined while answered early, done when Kodi delivers it.
const char* EARLY_QML = R"(
import QtQuick
import Kodi

Item {
    id: root
    focus: true
    Keys.onPressed: event => {
        if (event.key !== Qt.Key_Right)
            return
        if (Kodi.answeringEarly) {
            event.accepted = false
            return
        }
        Kodi.execute("probe activated")
        event.accepted = true
    }
}
)";

// Playback time as a position, 10 ms a pixel, and a seek an animation asks for.
const char* PLAYBACK_QML = R"(
import QtQuick
import Kodi

Item {
    id: root
    property bool go: false
    Rectangle { y: 1000; width: 8; height: 40; color: "white"; x: Kodi.player.position / 10 }
    SequentialAnimation {
        running: root.go
        PauseAnimation { duration: 200 }
        ScriptAction { script: Kodi.player.seekTo(4000) }
    }
}
)";

// Timers and a pause timed by the wall clock; none changes what is drawn. With \c moving, they
// start with an animation that ends before the later Timer.
const char* TIMER_QML = R"(
import QtQuick
import Kodi

Item {
    id: root
    property bool go: false
    property bool moving: false
    property bool report: false
    property double startedAt: 0
    property double timerAt: 0
    property double pauseAt: 0
    property double laterAt: 0
    function since(at) { return at > 0 ? at - startedAt : -1 }
    onGoChanged: if (go) startedAt = Date.now()
    onReportChanged: Kodi.execute("timer " + since(timerAt) + " " + since(pauseAt) + " "
                                  + since(laterAt))
    Rectangle {
        width: 100; height: 100; color: "white"
        NumberAnimation on x { running: root.go && root.moving; from: 0; to: 300; duration: 300 }
    }
    Timer { running: root.go; interval: 200; onTriggered: root.timerAt = Date.now() }
    Timer { running: root.go; interval: 600; onTriggered: root.laterAt = Date.now() }
    SequentialAnimation {
        running: root.go
        PauseAnimation { duration: 200 }
        ScriptAction { script: root.pauseAt = Date.now() }
    }
}
)";

constexpr int64_t PERIOD_NS = 1000000000 / 60;

int64_t SteadyNs()
{
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

/*!
 * \brief Shows pages at 60 Hz as a display would: at each refresh it takes the next page queued
 * for it, dropping one it is late for when the next is due, waits for its fence and keeps it on
 * screen until the next one replaces it. With gpuCostNs set, the pages published meanwhile are
 * drawn by a GPU that takes that long for each, in order: a page is shown at the first refresh
 * after it is drawn, as a display waits for its fence.
 */
class CFakePresenter : public IPagePresenter
{
public:
  struct SPage
  {
    uint64_t serial;
    uint64_t id;
    int64_t targetNs;
    int64_t publishedNs;
    bool empty;
    int64_t shownNs{0};
    int64_t startNs{0};
    int64_t drawnNs{0}; //!< with gpuCostNs: when the GPU is done with it
  };

  explicit CFakePresenter(CQtUiHost& host) : m_host(host), m_start(SteadyNs())
  {
    m_thread = std::thread([this] { Run(); });
  }
  ~CFakePresenter()
  {
    m_stop = true;
    m_thread.join();
  }

  void NextPresentation(int64_t& timeNs, int64_t& periodNs) override
  {
    periodNs = PERIOD_NS;
    timeNs = m_start + ((SteadyNs() - m_start) / PERIOD_NS + 1) * PERIOD_NS;
  }

  //! The refresh after \p ns.
  int64_t NextRefresh(int64_t ns) const
  {
    return m_start + ((ns - m_start) / PERIOD_NS + 1) * PERIOD_NS;
  }

  void Publish(CQtUiBuffer page, int64_t timeNs, int64_t startNs, bool empty) override
  {
    std::lock_guard lock(m_mutex);
    const uint64_t id = page.Info().id;
    bool held = m_shown && m_shown.Info().id == id;
    for (const SQueued& queued : m_queue)
      held = held || queued.page.Info().id == id;
    if (held)
      ++drawnOverHeld;
    int64_t drawnNs = 0;
    if (const int64_t costNs = gpuCostNs; costNs > 0)
      drawnNs = m_lastDrawnNs = std::max(startNs, m_lastDrawnNs) + costNs;
    pages.push_back({page.Serial(), id, timeNs, SteadyNs(), empty, 0, startNs, drawnNs});
    m_queue.push_back({std::move(page), timeNs, pages.size() - 1});
    maxQueued = std::max(maxQueued.load(), static_cast<int>(m_queue.size()));
  }

  std::vector<SPage> Pages()
  {
    std::lock_guard lock(m_mutex);
    return pages;
  }

  int64_t DrawnAtNs(int fence, int64_t startNs, int64_t publishedNs) override
  {
    {
      std::lock_guard lock(m_mutex);
      for (auto page = pages.rbegin(); page != pages.rend(); ++page)
      {
        if (page->startNs == startNs && page->drawnNs)
          return SteadyNs() >= page->drawnNs ? page->drawnNs : 0;
      }
    }
    return IPagePresenter::DrawnAtNs(fence, startNs, publishedNs);
  }

  //! Let go of the pages held, as a presenter the host stops presenting to does.
  void Forget()
  {
    std::lock_guard lock(m_mutex);
    m_shown.Reset();
    m_queue.clear();
  }

  std::atomic<int64_t> gpuCostNs{0};
  std::atomic<int> drawnOverHeld{0};
  std::atomic<int> fenceTimeouts{0};
  std::atomic<int> maxQueued{0};

private:
  struct SQueued
  {
    CQtUiBuffer page;
    int64_t targetNs;
    size_t index;
  };

  void Run()
  {
    for (int64_t k = 1; !m_stop; ++k)
    {
      const int64_t vblank = m_start + k * PERIOD_NS;
      std::this_thread::sleep_for(std::chrono::nanoseconds(vblank - SteadyNs()));
      SQueued next;
      int late = 0;
      {
        std::lock_guard lock(m_mutex);
        const auto due = [&](const SQueued& queued)
        { return queued.targetNs <= vblank + PERIOD_NS / 2; };
        const auto drawn = [&](const SQueued& queued) { return pages[queued.index].drawnNs <= vblank; };
        while (m_queue.size() > 1 && due(m_queue[1]) && drawn(m_queue[1]))
        {
          m_queue.pop_front();
          ++late;
        }
        if (m_queue.empty() || !due(m_queue.front()) || !drawn(m_queue.front()))
          next.page.Reset();
        else
        {
          next = std::move(m_queue.front());
          m_queue.pop_front();
        }
      }
      for (; late > 0; --late)
      {
        m_host.PageTaken();
        m_host.PageShown(false);
      }
      if (!next.page)
        continue;
      m_host.PageTaken();
      const int fence = next.page.DupFence();
      pollfd p{fence, POLLIN, 0};
      if (fence >= 0 && poll(&p, 1, 1000) != 1)
        ++fenceTimeouts;
      if (fence >= 0)
        close(fence);
      {
        std::lock_guard lock(m_mutex);
        m_shown = std::move(next.page);
        pages[next.index].shownNs = vblank;
      }
      m_host.PageShown(true, vblank - next.targetNs > PERIOD_NS / 2);
    }
  }

  CQtUiHost& m_host;
  const int64_t m_start;
  std::atomic<bool> m_stop{false};
  std::mutex m_mutex;
  CQtUiBuffer m_shown;
  int64_t m_lastDrawnNs{0};
  std::deque<SQueued> m_queue;
  std::vector<SPage> pages;
  std::thread m_thread;
};

//! Context switches of the host's Qt thread so far; -1 if there is none.
long QtThreadSwitches()
{
  for (const auto& task : std::filesystem::directory_iterator("/proc/self/task"))
  {
    std::ifstream comm(task.path() / "comm");
    std::string name;
    std::getline(comm, name);
    if (name != "qtui")
      continue;
    std::ifstream status(task.path() / "status");
    long switches = 0;
    for (std::string line; std::getline(status, line);)
    {
      if (line.rfind("voluntary_ctxt_switches:", 0) == 0 ||
          line.rfind("nonvoluntary_ctxt_switches:", 0) == 0)
        switches += std::stol(line.substr(line.find(':') + 1));
    }
    return switches;
  }
  return -1;
}

/*!
 * Timers and a PauseAnimation end on time by the wall clock, and draw no page when they change
 * nothing. \p pages: presenting, with no Frame() call meanwhile; else Frame() is called every
 * 16 ms with the wall clock's time, as Kodi's main loop does.
 */
void TimerChecks(CQtUiHost& host, CTestBackend& backend, int64_t& now,
                 const std::function<size_t()>& pages, const std::string& mode)
{
  for (const bool moving : {false, true})
  {
    const std::string what =
        moving ? "Timers and a PauseAnimation started with an animation end on time " + mode
               : "Timers and a PauseAnimation on a still scene end on time, drawing nothing, " +
                     mode;
    TimedCheck(what.c_str(), [&]
    {
      Check(host.LoadData(TIMER_QML, "timer.qml"), "the timer scene loads", host.GetError());
      host.SetRootProperty("moving", moving);
      Settle(host, now);
      // a still scene, long enough for a page drawn on loading to be old
      for (int i = 0; i < 30; ++i)
      {
        host.Frame(now += 16);
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
      }
      const size_t published = pages ? pages() : 0;
      size_t drawn = 0;
      const CCpuWait waited;
      host.SetRootProperty("go", true);
      const auto start = std::chrono::steady_clock::now();
      const int64_t startNow = now;
      while (std::chrono::steady_clock::now() < start + std::chrono::milliseconds(700))
      {
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
        if (pages)
          continue;
        now = startNow + std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - start)
                             .count();
        drawn += host.Frame(now) ? 1 : 0;
      }
      if (pages)
        drawn = pages() - published;
      host.SetRootProperty("report", true);
      const std::string report =
          backend.native.builtins.empty() ? std::string() : backend.native.builtins.back().second;
      double timerMs = -1;
      double pauseMs = -1;
      double laterMs = -1;
      std::sscanf(report.c_str(), "timer %lf %lf %lf", &timerMs, &pauseMs, &laterMs);
      // Pages carry their presentation's time, drawn up to three refreshes before it.
      const double lead = moving && pages ? 3 * PERIOD_NS / 1e6 : 0;
      const auto onTime = [lead](double ms, double due)
      { return ms >= due - lead && ms <= due + 60; };
      host.SetRootProperty("go", false);
      return STimedResult{onTime(timerMs, 200) && onTime(pauseMs, 200) && onTime(laterMs, 600) &&
                              (moving || drawn == 0),
                          "Timers " + std::to_string(timerMs) + " and " + std::to_string(laterMs) +
                              " ms, PauseAnimation " + std::to_string(pauseMs) + " ms, " +
                              std::to_string(drawn) + " pages",
                          waited.Ms()};
    });
  }
  Settle(host, now);
}

// A scene that leaves garbage on the JS heap, after a full collection on loading, while it
// animates or not.
const char* GARBAGE_QML = R"(
import QtQuick

Item {
    id: root
    property bool moving: false
    property bool litter: false
    Component.onCompleted: gc()
    onLitterChanged: { var a = []; for (var i = 0; i < 2000; ++i) a.push({ n: i, s: [i, i + 1] }) }
    Rectangle {
        width: 100; height: 100; color: "white"
        NumberAnimation on x {
            running: root.moving; loops: Animation.Infinite; from: 0; to: 300; duration: 300
        }
    }
}
)";

/*!
 * The host collects the JS heap's garbage once the scene is still, not while it animates.
 * \p presenting: no Frame() call meanwhile; else Frame() is called every 16 ms.
 */
void GarbageChecks(CQtUiHost& host, int64_t& now, bool presenting, const std::string& mode)
{
  TimedCheck(("The JS heap's garbage is collected when the scene is still, not while it "
              "animates, " + mode).c_str(), [&]
  {
    Check(host.LoadData(GARBAGE_QML, "garbage.qml"), "the garbage scene loads", host.GetError());
    Settle(host, now);
    const auto run = [&](int ms)
    {
      for (const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
           std::chrono::steady_clock::now() < end;)
      {
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
        if (!presenting)
          host.Frame(now += 16);
      }
    };
    run(800);
    const CCpuWait waited;
    const int before = host.CollectionsStarted();
    host.SetRootProperty("moving", true);
    host.SetRootProperty("litter", true);
    run(1500);
    const int moving = host.CollectionsStarted() - before;
    host.SetRootProperty("moving", false);
    run(300);
    const int soon = host.CollectionsStarted() - before;
    run(700);
    const int still = host.CollectionsStarted() - before;
    return STimedResult{moving == 0 && soon == 0 && still == 1,
                        std::to_string(moving) + " while animating, " + std::to_string(soon) +
                            " in 300 ms, " + std::to_string(still) + " in 1 s still",
                        waited.Ms()};
  });
  Settle(host, now);
}

// Waits up to 2 s for \p done, which the Qt thread brings about while the probe sleeps.
bool WaitFor(const std::function<bool()>& done)
{
  const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (!done())
  {
    if (std::chrono::steady_clock::now() > end)
      return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(4));
  }
  return true;
}

void ThreadedChecks(CQtUiHost& host, CTestBackend& backend, CReader& reader, int64_t& now)
{
  // Idle lockstep frames: each is a call on the Qt thread.
  host.DestroyAllWindows();
  Check(host.LoadData(PRESENT_QML, "present.qml"), "the presentation scene loads",
        host.GetError());
  Settle(host, now);
  long switches = QtThreadSwitches();
  for (int i = 0; i < 100; ++i)
    host.Frame(now += 16);
  std::printf("Qt thread: %ld context switches in 100 idle lockstep frames\n",
              QtThreadSwitches() - switches);

  CFakePresenter presenter(host);
  Check(host.StartPresenting(&presenter), "presenting starts", host.GetError());
  host.SetRootProperty("moving", true);
  int64_t sinceNs = 0;
  for (int i = 0; i < 12; ++i)
  {
    host.Frame(now += 16);
    sinceNs = SteadyNs();
    std::this_thread::sleep_for(std::chrono::milliseconds(16));
  }
  // 16 ms is shorter than a refresh: the last wait can hold no publish
  WaitFor(
      [&]
      {
        const std::vector<CFakePresenter::SPage> pages = presenter.Pages();
        return !pages.empty() && pages.back().publishedNs > sinceNs;
      });
  const bool reported = host.Frame(now += 16);
  const int64_t untilNs = SteadyNs();
  const auto ms = [](int64_t ns)
  {
    char text[32];
    std::snprintf(text, sizeof(text), "%.1f", ns / 1e6);
    return std::string(text);
  };
  std::string publishedAt;
  for (const CFakePresenter::SPage& page : presenter.Pages())
  {
    if (page.publishedNs > sinceNs - 2 * PERIOD_NS)
      publishedAt += " " + ms(page.publishedNs - sinceNs);
  }
  Check(reported, "Frame() reports the pages published since the last call",
        "between calls " + ms(untilNs - sinceNs) + " ms; pages published at" + publishedAt +
            " ms from the last call");

  // The driver stalls; the Qt thread goes on publishing a page per refresh.
  const auto PageX = [&](uint64_t& serial) {
    const CQtUiBuffer page = host.AcquireBuffer();
    serial = page.Serial();
    return reader.FirstCovered(page, 1020);
  };
  int x0 = 0;
  int x1 = 0;
  int64_t t0 = 0;
  int64_t t1 = 0;
  TimedCheck("with the driver stalled 500 ms a page is published for every refresh", [&]
  {
    uint64_t before = 0;
    x0 = PageX(before);
    const CCpuWait waited;
    const int64_t stallStart = SteadyNs();
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    const int64_t stallEnd = SteadyNs();
    uint64_t after = 0;
    x1 = PageX(after);
    const std::vector<CFakePresenter::SPage> pages = presenter.Pages();
    int inStall = 0;
    bool steady = true;
    t0 = 0;
    t1 = 0;
    for (size_t i = 0; i < pages.size(); ++i)
    {
      const auto& page = pages[i];
      if (page.serial == before)
        t0 = page.targetNs;
      if (page.serial == after)
        t1 = page.targetNs;
      if (page.publishedNs < stallStart || page.publishedNs > stallEnd)
        continue;
      ++inStall;
      if (i > 0 && pages[i - 1].publishedNs >= stallStart)
        steady = steady && page.targetNs - pages[i - 1].targetNs == PERIOD_NS;
    }
    const int refreshes = static_cast<int>((stallEnd - stallStart) / PERIOD_NS);
    return STimedResult{inStall >= refreshes - 1 && steady,
                        std::to_string(inStall) + " pages in " + std::to_string(refreshes) +
                            " refreshes",
                        waited.Ms()};
  });
  const double expected = (t1 - t0) / 1e6;
  Check(t0 != 0 && t1 != 0 && std::abs(x1 - x0 - expected) <= 2,
        "the animation advances by the presentation times",
        "moved " + std::to_string(x1 - x0) + " px in " + std::to_string(expected) + " ms");

  // Drawn ahead, a frame longer than a refresh is made up for by the shorter ones around it.
  TimedCheck("with every fourth frame taking 25 ms, a page is shown at every refresh, each at "
             "the one it was drawn for", [&]
  {
    uint64_t before = 0;
    x1 = PageX(before);
    for (const auto& page : presenter.Pages())
    {
      if (page.serial == before)
        t1 = page.targetNs;
    }
    const CCpuWait waited;
    host.SetRootProperty("slowMs", 25);
    const int64_t slowStart = SteadyNs();
    std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    const int64_t slowEnd = SteadyNs();
    host.SetRootProperty("slowMs", 0);
    int slowShown = 0;
    int slowLate = 0;
    for (const auto& page : presenter.Pages())
    {
      if (page.shownNs < slowStart || page.shownNs > slowEnd)
        continue;
      ++slowShown;
      if (page.shownNs - page.targetNs > PERIOD_NS / 2)
        ++slowLate;
    }
    const int slowRefreshes = static_cast<int>((slowEnd - slowStart) / PERIOD_NS);
    return STimedResult{slowShown >= slowRefreshes - 1 && slowLate == 0,
                        std::to_string(slowShown) + " pages in " + std::to_string(slowRefreshes) +
                            " refreshes, " + std::to_string(slowLate) + " late; up to " +
                            std::to_string(presenter.maxQueued.load()) + " queued",
                        waited.Ms()};
  });
  uint64_t slowSerial = 0;
  int x2 = 0;
  {
    // Let go of at once: with the presenter's, a page held may leave the host no buffer to draw
    // the next one into.
    const CQtUiBuffer slowPage = host.AcquireBuffer();
    slowSerial = slowPage.Serial();
    x2 = reader.FirstCovered(slowPage, 1020);
  }
  int64_t t2 = 0;
  for (const auto& page : presenter.Pages())
  {
    if (page.serial == slowSerial)
      t2 = page.targetNs;
  }
  const double expectedSlow = (t2 - t1) / 1e6;
  Check(t2 != 0 && std::abs(x2 - x1 - expectedSlow) <= 2,
        "with slow frames too the animation advances by the presentation times",
        "moved " + std::to_string(x2 - x1) + " px in " + std::to_string(expectedSlow) + " ms");

  // A method while presenting runs between pages.
  host.SetRootProperty("moving", false);
  host.Frame(now += 16);
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  const bool drawnNotEmpty = !presenter.Pages().back().empty;
  host.SetRootProperty("shown", false);
  host.Frame(now += 16);
  Check(drawnNotEmpty && WaitFor([&] { return presenter.Pages().back().empty; }),
        "a page is empty when no visible item has contents, and only then");
  host.SetRootProperty("shown", true);
  host.Frame(now += 16);
  WaitFor([&] { return !presenter.Pages().back().empty; });
  Check(host.Resize(WIDTH / 2, HEIGHT / 2), "a resize while presenting");
  int smallWidth = 0;
  const bool resized = WaitFor([&]
  {
    const CQtUiBuffer small = host.AcquireBuffer();
    smallWidth = small.Info().width;
    return smallWidth == WIDTH / 2 && presenter.Pages().back().serial == small.Serial();
  });
  Check(resized, "the next page has the new size", std::to_string(smallWidth));
  host.Resize(WIDTH, HEIGHT);
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  host.Frame(now += 16);

  // Idle: no pages, and the Qt thread sleeps.
  size_t published = presenter.Pages().size();
  switches = QtThreadSwitches();
  std::this_thread::sleep_for(std::chrono::milliseconds(1000));
  const long idleSwitches = QtThreadSwitches() - switches;
  Check(presenter.Pages().size() == published && idleSwitches <= 1,
        "an idle scene publishes nothing and its thread is not woken",
        std::to_string(idleSwitches) + " context switches in 1 s");
  switches = QtThreadSwitches();
  int drawn = 0;
  for (int i = 0; i < 60; ++i)
  {
    drawn += host.Frame(now += 16);
    std::this_thread::sleep_for(std::chrono::milliseconds(16));
  }
  std::printf("Qt thread: %ld context switches in 60 idle Frame() calls while presenting\n",
              QtThreadSwitches() - switches);
  Check(drawn == 0 && presenter.Pages().size() == published,
        "idle Frame() calls while presenting publish nothing");

  // First pages after a still scene, aimed by the GPU times of recent ones. Each check presents
  // to a presenter of its own, which starts the host's estimate again. A change is timed for
  // its page to be begun wantNs before a refresh, by the delay from a change to its page so far.
  int64_t delayNs = 500000;
  bool shownNow = true;
  size_t aimPages = 0; //!< published to those presenters
  const auto firstPage = [&](CFakePresenter& to, int64_t wantNs)
  {
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    int64_t at = to.NextRefresh(SteadyNs() + 2 * PERIOD_NS) - wantNs - delayNs;
    std::this_thread::sleep_for(std::chrono::nanoseconds(at - SteadyNs()));
    at = SteadyNs();
    const size_t before = to.Pages().size();
    host.SetRootProperty("shown", shownNow = !shownNow);
    if (!WaitFor([&] { return to.Pages().size() > before; }))
      return CFakePresenter::SPage{};
    delayNs = (delayNs + to.Pages()[before].startNs - at) / 2;
    WaitFor([&] { return to.Pages()[before].shownNs != 0; });
    return to.Pages()[before];
  };
  // A page after a first one: a scene change \p wantNs before a refresh, with no still scene before.
  const auto afterPage = [&](CFakePresenter& to, int64_t wantNs)
  {
    // pages still queued would aim it after them
    WaitFor(
        [&]
        {
          const std::vector<CFakePresenter::SPage> pages = to.Pages();
          return !pages.empty() && pages.back().shownNs != 0;
        });
    int64_t at = to.NextRefresh(SteadyNs() + PERIOD_NS) - wantNs - delayNs;
    std::this_thread::sleep_for(std::chrono::nanoseconds(at - SteadyNs()));
    const size_t before = to.Pages().size();
    host.SetRootProperty("shown", shownNow = !shownNow);
    if (!WaitFor([&] { return to.Pages().size() > before; }))
      return CFakePresenter::SPage{};
    WaitFor([&] { return to.Pages()[before].shownNs != 0; });
    return to.Pages()[before];
  };
  // Presenting moves from one presenter to the other, which takes the next page.
  const auto present = [&](CFakePresenter& to, CFakePresenter& from)
  {
    host.SetRootProperty("shown", shownNow = true);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    host.StartPresenting(&to);
    from.Forget();
    if (&from != &presenter)
      aimPages += from.Pages().size();
    host.Frame(now += 16);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  };
  TimedCheck("a fast GPU's first pages after a still scene are drawn for the next refresh when "
             "begun past the measured GPU time, under 9 ms ahead too", [&]
  {
    const CCpuWait waited;
    CFakePresenter fast(host);
    fast.gpuCostNs = 2000000;
    present(fast, presenter);
    for (int i = 0; i < 3; ++i)
      firstPage(fast, 12000000);
    const int64_t estimateNs = host.GetPresentInfo().firstLeadNs;
    int next = 0;
    int wrong = 0;
    int under9 = 0;
    for (int i = 0; i < 12; ++i)
    {
      const CFakePresenter::SPage page = firstPage(fast, estimateNs + 1500000 + i * 500000);
      const int64_t refreshNs = fast.NextRefresh(page.startNs);
      const int64_t leadNs = refreshNs - page.startNs;
      if (!page.startNs || leadNs > PERIOD_NS - 1000000 || leadNs < estimateNs + 1000000)
        continue;
      ++(page.targetNs == refreshNs ? next : wrong);
      under9 += page.targetNs == refreshNs && leadNs < 9000000;
    }
    present(presenter, fast);
    return STimedResult{estimateNs > 0 && next >= 6 && wrong == 0 && under9 >= 3,
                        "estimate " + ms(estimateNs) + " ms; " + std::to_string(next) +
                            " for the next refresh (" + std::to_string(under9) +
                            " under 9 ms ahead), " + std::to_string(wrong) + " not",
                        waited.Ms()};
  });

  TimedCheck("a page after a first one, begun closer to its refresh than a first page costs, is "
             "drawn for the refresh after it; one begun in time is not moved", [&]
  {
    const CCpuWait waited;
    CFakePresenter fast(host);
    fast.gpuCostNs = 8000000;
    present(fast, presenter);
    for (int i = 0; i < 3; ++i)
      firstPage(fast, 14000000);
    const int64_t estimateNs = host.GetPresentInfo().firstLeadNs;
    int moved = 0;
    int kept = 0;
    int wrong = 0;
    std::string misses;
    for (int i = 0; i < 8; ++i)
    {
      fast.gpuCostNs = 8000000;
      firstPage(fast, 14000000);
      // cheap pages after it: the measured cost of the pages after a first one is theirs
      fast.gpuCostNs = 1000000;
      host.SetRootProperty("moving", true);
      std::this_thread::sleep_for(std::chrono::milliseconds(60));
      host.SetRootProperty("moving", false);
      const CFakePresenter::SPage page =
          afterPage(fast, i % 2 ? estimateNs + 3000000 : estimateNs - 4000000);
      const int64_t refreshNs = fast.NextRefresh(page.startNs);
      const int64_t leadNs = refreshNs - page.startNs;
      const bool early = leadNs < estimateNs - 1000000;
      const bool inTime = leadNs > estimateNs + 1000000 && leadNs < PERIOD_NS - 1000000;
      if (page.startNs && early && page.targetNs == refreshNs + PERIOD_NS)
        ++moved;
      else if (page.startNs && inTime && page.targetNs == refreshNs)
        ++kept;
      else if (!page.startNs || early || inTime)
      {
        ++wrong;
        misses += " " + ms(leadNs) + " ahead for refresh " +
                  std::to_string((page.targetNs - refreshNs) / PERIOD_NS) + ";";
      }
    }
    present(presenter, fast);
    return STimedResult{estimateNs > 0 && moved >= 3 && kept >= 3 && wrong == 0,
                        "estimate " + ms(estimateNs) + " ms; " + std::to_string(moved) +
                            " begun too late moved a refresh, " + std::to_string(kept) +
                            " begun in time kept, " + std::to_string(wrong) + " not" + misses,
                        waited.Ms()};
  });

  TimedCheck("a GPU taking 25 ms a page: first pages after a still scene are drawn for a "
             "refresh 25 ms or more ahead and shown then, and an animation's pages 25 ms apart "
             "or more on average, none late", [&]
  {
    const CCpuWait waited;
    CFakePresenter slow(host);
    slow.gpuCostNs = 25000000;
    present(slow, presenter);
    for (int i = 0; i < 3; ++i)
      firstPage(slow, 12000000);
    const int64_t estimateNs = host.GetPresentInfo().firstLeadNs;
    int onTime = 0;
    int wrong = 0;
    for (int i = 0; i < 6; ++i)
    {
      const CFakePresenter::SPage page = firstPage(slow, 2000000 + i * 2500000);
      const int64_t aheadNs = page.targetNs - page.startNs;
      ++(page.startNs && aheadNs >= 25000000 && aheadNs < 27000000 + PERIOD_NS &&
                 page.shownNs == page.targetNs
             ? onTime
             : wrong);
    }
    host.SetRootProperty("shown", shownNow = true);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    const size_t before = slow.Pages().size();
    host.SetRootProperty("moving", true);
    std::this_thread::sleep_for(std::chrono::milliseconds(600));
    host.SetRootProperty("moving", false);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    const std::vector<CFakePresenter::SPage> pages = slow.Pages();
    int moving = 0;
    int late = 0;
    for (size_t i = before + 1; i < pages.size(); ++i)
    {
      ++moving;
      late += pages[i].shownNs - pages[i].targetNs > PERIOD_NS / 2;
    }
    const int64_t apartNs =
        moving > 1 ? (pages.back().targetNs - pages[before + 1].targetNs) / (moving - 1) : 0;
    present(presenter, slow);
    return STimedResult{estimateNs >= 25000000 && onTime == 6 && moving >= 10 && late == 0 &&
                            apartNs >= 24000000,
                        "estimate " + ms(estimateNs) + " ms; first pages " +
                            std::to_string(onTime) + " on time, " + std::to_string(wrong) +
                            " not; animating " + std::to_string(moving) + " pages, " +
                            std::to_string(late) + " late, " + ms(apartNs) +
                            " ms apart on average",
                        waited.Ms()};
  });

  TimedCheck("one slow first page does not move a fast GPU's aim", [&]
  {
    const CCpuWait waited;
    CFakePresenter fast(host);
    fast.gpuCostNs = 2000000;
    present(fast, presenter);
    for (int i = 0; i < 4; ++i)
      firstPage(fast, 12000000);
    const int64_t beforeNs = host.GetPresentInfo().firstLeadNs;
    fast.gpuCostNs = 30000000;
    firstPage(fast, 12000000);
    fast.gpuCostNs = 2000000;
    int next = 0;
    int wrong = 0;
    for (int i = 0; i < 6; ++i)
    {
      const CFakePresenter::SPage page = firstPage(fast, beforeNs + 2000000 + i * 500000);
      const int64_t refreshNs = fast.NextRefresh(page.startNs);
      const int64_t leadNs = refreshNs - page.startNs;
      if (!page.startNs || leadNs > PERIOD_NS - 1000000 || leadNs < beforeNs + 1000000)
        continue;
      ++(page.targetNs == refreshNs ? next : wrong);
    }
    const int64_t afterNs = host.GetPresentInfo().firstLeadNs;
    present(presenter, fast);
    return STimedResult{beforeNs > 0 && afterNs <= beforeNs + 1000000 && next >= 3 &&
                            wrong == 0,
                        "estimate " + ms(beforeNs) + " ms before it, " + ms(afterNs) +
                            " ms after; " + std::to_string(next) + " for the next refresh, " +
                            std::to_string(wrong) + " not",
                        waited.Ms()};
  });
  host.Frame(now += 16);

  TimerChecks(host, backend, now, [&] { return presenter.Pages().size(); },
              "while presenting, with no frame asked for");
  GarbageChecks(host, now, true, "while presenting");

  ItemData laterMovie;
  laterMovie.title = "Movie";
  laterMovie.mediaType = "movie";
  laterMovie.dbId = 5;
  laterMovie.key = "db:movie:5";
  auto& laterList = backend.native.lists["test://later"];
  laterList.items = {laterMovie};
  laterList.generation = 1;
  backend.native.details["db:movie:5"] = ItemDetails{};
  backend.native.tv.channels = {TvChannel{1, "1", "One"}};
  Check(host.LoadData(LATER_QML, "later.qml"), "the list scene loads", host.GetError());
  host.Frame(now += 16);
  const uint64_t unscheduled = host.GetPresentInfo().unscheduled;
  const int opened = backend.native.opened;
  host.SetRootProperty("go", true);
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  const int openedBefore = backend.native.opened - opened;
  host.Frame(now += 16);
  const uint64_t waits = host.GetPresentInfo().unscheduled - unscheduled;
  Check(openedBefore == 0 && backend.native.opened == opened + 1 && waits == 0,
        "a list an animation activates opens at the driver's next call, the Qt thread not "
        "waiting for it",
        std::to_string(openedBefore) + " opened before it, " +
            std::to_string(backend.native.opened - opened) + " after; " +
            std::to_string(waits) + " calls waited");

  // the timers ask between calls; the driver's next call takes each
  const auto between = [&](const char* property, const auto& count)
  {
    for (int i = 0; i < 5; ++i)
    {
      host.Frame(now += 16);
      std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
    const uint64_t before = host.GetPresentInfo().unscheduled;
    const int at = count();
    host.SetRootProperty(property, true);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    const int early = count() - at;
    host.Frame(now += 16);
    return std::tuple{early, count() - at, host.GetPresentInfo().unscheduled - before};
  };
  host.SetRootProperty("hold", true);
  const auto [askedEarly, asked, askWaits] =
      between("ask", [&] { return backend.native.detailRequests; });
  Check(askedEarly == 0 && asked == 1 && askWaits == 0,
        "details a timer asks for are requested at the driver's next call, the Qt thread not "
        "waiting for it",
        std::to_string(askedEarly) + " requested before it, " + std::to_string(asked) +
            " after; " + std::to_string(askWaits) + " calls waited");
  backend.bools["Probe.Later"] = false;
  laterList.labels["0:ListItem.Plot"] = "A plot";
  const auto [registeredEarly, registered, makeWaits] =
      between("make", [&] { return static_cast<int>(backend.boolWindows.count("Probe.Later")); });
  const auto [labelEarly, labelAt, labelWaits] = between("label", [] { return 0; });
  host.SetRootProperty("report", true);
  const std::string report =
      backend.native.builtins.empty() ? std::string() : backend.native.builtins.back().second;
  Check(registeredEarly == 0 && registered == 1 && makeWaits == 0 &&
            report.starts_with("report true false "),
        "a condition made between calls has its provisional value at once and Kodi's after the "
        "driver's next call, the Qt thread not waiting for it",
        std::to_string(makeWaits) + " calls waited; " + report);
  Check(labelWaits == 0 && report.ends_with(" [] [A plot]"),
        "a label asked for later between calls is empty at once and Kodi's after the driver's "
        "next call, the Qt thread not waiting for it",
        std::to_string(labelWaits) + " calls waited; " + report);

  const auto tvCalls = [&]
  {
    return static_cast<int>(backend.native.tvWants.size() + backend.native.tvActions.size() +
                            backend.native.tvGroups.size());
  };
  const auto [tvEarly, tvAsked, tvWaits] = between("tvAsk", tvCalls);
  Check(tvEarly == 0 && tvAsked == 3 && tvWaits == 0,
        "the guide, a channel action and a group a timer asks for reach Kodi at the driver's "
        "next call, the Qt thread not waiting for it",
        std::to_string(tvEarly) + " before it, " + std::to_string(tvAsked) + " after; " +
            std::to_string(tvWaits) + " calls waited");

  backend.native.lists["window://50"].items = {laterMovie};
  const auto [itemsEarly, itemsOpened, itemsWaits] =
      between("itemsAsk", [&] { return backend.native.opened; });
  Check(itemsEarly == 0 && itemsOpened == 1 && itemsWaits == 0,
        "a window's list a timer activates opens at the driver's next call, the Qt thread not "
        "waiting for it",
        std::to_string(itemsEarly) + " opened before it, " + std::to_string(itemsOpened) +
            " after; " + std::to_string(itemsWaits) + " calls waited");

  backend.native.state.Set("addon.enabled.script.probe", "true", now);
  const auto [watchedEarly, watched, addonWaits] =
      between("addonAsk", [&] { return static_cast<int>(backend.native.state.Watched()); });
  host.SetRootProperty("addonReport", true);
  const std::string addonReport =
      backend.native.builtins.empty() ? std::string() : backend.native.builtins.back().second;
  Check(watchedEarly == 0 && watched == 1 && addonWaits == 0 && addonReport == "addon false true",
        "an add-on's status asked for between calls is not enabled at once and Kodi's after the "
        "driver's next call, the Qt thread not waiting for it",
        std::to_string(watchedEarly) + " watched before it, " + std::to_string(watched) +
            " after; " + std::to_string(addonWaits) + " calls waited; " + addonReport);

  const auto [closedEarly, closed, closeWaits] =
      between("leave", [&] { return backend.native.closed; });
  Check(closedEarly == 0 && closed == 1 && closeWaits == 0,
        "a list a timer deactivates closes at the driver's next call, the Qt thread not waiting "
        "for it",
        std::to_string(closedEarly) + " closed before it, " + std::to_string(closed) +
            " after; " + std::to_string(closeWaits) + " calls waited");

  // A key answered early runs on the Qt thread outside the driver's calls, as CEarlyKeys does.
  Check(host.LoadData(EARLY_QML, "early.qml"), "the early key scene loads", host.GetError());
  host.Frame(now += 16);
  const auto activations = [&]
  {
    return std::ranges::count(backend.native.builtins, std::string("probe activated"),
                              &std::pair<int, std::string>::second);
  };
  const uint64_t earlyBefore = host.GetPresentInfo().unscheduled;
  std::atomic<int> earlyAnswer{-1};
  host.SetEarlyWork(
      [&]
      {
        if (earlyAnswer < 0)
          earlyAnswer = host.SendAction(NavKey::Right, 2, "right", false, 0, {}, true);
      });
  WaitFor([&] { return earlyAnswer >= 0; });
  host.SetEarlyWork({});
  const long activatedEarly = activations();
  const bool delivered = host.SendAction(NavKey::Right, 2, "right");
  Check(earlyAnswer == 0 && activatedEarly == 0 && delivered && activations() == 1 &&
            host.GetPresentInfo().unscheduled == earlyBefore,
        "a move that reaches Kodi declines when answered early and is done once when "
        "delivered, the Qt thread not waiting for Kodi",
        "early answer " + std::to_string(earlyAnswer.load()) + ", " +
            std::to_string(activatedEarly) + " done early, delivered " +
            std::to_string(delivered) + ", " + std::to_string(activations()) + " done; " +
            std::to_string(host.GetPresentInfo().unscheduled - earlyBefore) + " calls waited");

  // Playback time moves on the pages drawn while the driver stalls, and a seek asked for then
  // reaches the backend without waiting for it.
  Check(host.LoadData(PLAYBACK_QML, "playback.qml"), "the playback scene loads", host.GetError());
  CStateStore& store = backend.native.state;
  store.Set("player.active", "true", now);
  store.Set("player.canSeek", "true", now);
  store.Set("playback.total", "600000", now);
  store.Set("playback.time", "1000", now);
  store.Set("playback.rate", "1", now);
  for (int i = 0; i < 6; ++i)
  {
    host.Frame(now += 16);
    std::this_thread::sleep_for(std::chrono::milliseconds(16));
  }
  uint64_t playBefore = 0;
  const int p0 = PageX(playBefore);
  const auto targetOf = [&](uint64_t serial)
  {
    for (const auto& page : presenter.Pages())
    {
      if (page.serial == serial)
        return page.targetNs;
    }
    return int64_t{0};
  };
  const int64_t pt0 = targetOf(playBefore);
  WaitFor([&] { return presenter.Pages().back().targetNs >= pt0 + 450000000; });
  uint64_t playAfter = 0;
  const int p1 = PageX(playAfter);
  const int64_t pt1 = targetOf(playAfter);
  const double playExpected = (pt1 - pt0) / 1e7;
  Check(pt0 != 0 && pt1 != 0 && pt1 - pt0 > 400000000 && std::abs(p1 - p0 - playExpected) <= 2,
        "with the driver stalled 500 ms, playback time moves on every page",
        "moved " + std::to_string(p1 - p0) + " px, expected " + std::to_string(playExpected));
  const size_t commandsBefore = backend.native.PlayerCommands().size();
  host.SetRootProperty("go", true);
  int p2 = 0;
  WaitFor([&]
  {
    uint64_t seekPage = 0;
    p2 = PageX(seekPage);
    return backend.native.PlayerCommands().size() > commandsBefore && p2 == 400;
  });
  const std::vector<PlayerCommand> stalledCommands = backend.native.PlayerCommands();
  Check(stalledCommands.size() == commandsBefore + 1 &&
            stalledCommands.back().kind == PlayerCommandKind::SeekTo &&
            stalledCommands.back().value == 4000 && p2 == 400,
        "a seek QML asks for while the driver stalls reaches the backend then, and its target "
        "shows",
        std::to_string(stalledCommands.size() - commandsBefore) + " commands, playhead at " +
            std::to_string(p2));
  store.state.player = {};
  store.state.playback = {};
  store.Touch(STATE_PLAYER | STATE_PLAYBACK_CLOCK);
  host.Frame(now += 16);

  // A video area a timer moves while the driver stalls is given to Kodi from the Qt thread,
  // after the polish of the page that shows it moved.
  store.Set("player.hasVideo", "true", now);
  host.SetSkinDir(NATIVE_PROBE::VideoAreaSkin());
  host.DestroyAllWindows();
  Check(host.OpenWindow(602, "VideoMoves"), "a window whose video area a timer moves opens",
        host.GetError());
  const auto areasOf602 = [&]
  {
    std::vector<NATIVE_PROBE::CNativeBackend::VideoArea> out;
    for (const auto& area : backend.native.VideoAreas())
    {
      if (area.windowId == 602)
        out.push_back(area);
    }
    return out;
  };
  for (int i = 0; i < 6 && areasOf602().empty(); ++i)
  {
    host.Frame(now += 16);
    std::this_thread::sleep_for(std::chrono::milliseconds(16));
  }
  const uint64_t areaUnscheduled = host.GetPresentInfo().unscheduled;
  const size_t areaPages = presenter.Pages().size();
  WaitFor([&] { return areasOf602().size() >= 2; });
  const auto moved = areasOf602();
  WaitFor([&] { return presenter.Pages().size() > areaPages; });
  // 100 of the window's 1080 lines
  const bool movedRight =
      moved.size() == 2 && std::abs(moved[1].x - moved[0].x - 100 * moved[0].width / 960) < 0.01;
  Check(movedRight && presenter.Pages().size() > areaPages &&
            host.GetPresentInfo().unscheduled == areaUnscheduled,
        "with the driver stalled, a video area a timer moves is given to Kodi as the page that "
        "shows it is drawn, no call waiting for Kodi",
        std::to_string(moved.size()) + " given" +
            (moved.size() == 2 ? ", moved " + std::to_string(moved[1].x - moved[0].x) + " of " +
                                     std::to_string(moved[0].width) + " wide"
                               : "") +
            "; " + std::to_string(presenter.Pages().size() - areaPages) + " pages; " +
            std::to_string(host.GetPresentInfo().unscheduled - areaUnscheduled) +
            " calls waited");
  host.DestroyAllWindows();
  store.Set("player.hasVideo", "false", now);
  host.Frame(now += 16);

  host.StopPresenting();
  const PresentInfo info = host.GetPresentInfo();
  Check(presenter.drawnOverHeld == 0 && presenter.fenceTimeouts == 0,
        "no page is drawn into a buffer the presenter holds, and every page's fence signals");
  std::printf(
      "pages: %llu published, %llu shown (%llu late), %llu dropped; %llu unscheduled calls\n",
      static_cast<unsigned long long>(info.published), static_cast<unsigned long long>(info.shown),
      static_cast<unsigned long long>(info.late), static_cast<unsigned long long>(info.dropped),
      static_cast<unsigned long long>(info.unscheduled));
  Check(info.published == presenter.Pages().size() + aimPages &&
            info.shown + info.dropped + info.refused <= info.published,
        "the host counts the pages and their fates");
  Check(backend.offThread == 0, "every backend call came on the driver thread",
        std::to_string(backend.offThread) + " did not");
  host.LoadData(SCENE, "probe.qml");
  Settle(host, now);
}

const char* SUBS_VIDEO_QML = R"(
import QtQuick
Item {
    property bool open: false
    property int skinWidth: 1920
    property int skinHeight: 1080
    Rectangle { x: 1000; y: 800; width: 200; height: 100; color: "#0000ff" }
}
)";

/*!
 * Subtitles in the full-screen video window, on a 1920x1080 screen drawn at twice the size: an
 * image at 100,800 and again under the window's rectangle at 1000,800, both 200x100, and text of
 * two glyphs whose frame pixel is 25x12.5, opaque at 600,800 and half covered at 800,800.
 */
void SubtitleChecks(CQtUiHost& host, CTestBackend& backend, CReader& reader, int64_t& now,
                    bool threaded)
{
  struct SPixels
  {
    std::vector<uint32_t> argb = std::vector<uint32_t>(16, 0xFFFF0000u);
    std::vector<uint8_t> alpha = std::vector<uint8_t>(64, 255);
  };
  const auto pixels = std::make_shared<const SPixels>();
  auto image = std::make_shared<SubtitleLook>();
  image->owner = pixels;
  image->width = 4;
  image->height = 4;
  image->argb = pixels->argb.data();
  auto text = std::make_shared<SubtitleLook>();
  text->owner = pixels;
  text->atlases.push_back({8, 8, pixels->alpha.data(),
                           {{0, 0, 0, 0, 8, 8, 0, 255, 0, 255}, {0, 0, 8, 0, 8, 8, 0, 255, 0, 128}}});

  SubtitleState shown;
  shown.drawn = true;
  shown.screenWidth = 1920;
  shown.screenHeight = 1080;
  shown.items = {{image, 100, 800, 200, 100}, {image, 1000, 800, 200, 100}, {text, 600, 800, 25, 12.5f}};
  const auto Send = [&](const SubtitleState& state)
  {
    backend.native.subtitles = state;
    backend.native.subtitlesChanged = true;
  };

  char dirTemplate[] = "/tmp/qtui-subs-XXXXXX";
  const std::string dir = mkdtemp(dirTemplate);
  WriteFile(dir + "/SubsVideo.qml", SUBS_VIDEO_QML);
  host.SetSkinDir(dir);
  host.DestroyAllWindows();
  host.LoadData("import QtQuick\nItem {}\n", "subs.qml");
  Check(host.OpenWindow(12005, "SubsVideo"), "the full-screen video window opens",
        host.GetError());
  Settle(host, now);

  const auto Drawn = [&]
  {
    return Near(reader.At(400, 1700), 255, 0, 0, 255) &&
           Near(reader.At(1400, 1700), 0, 255, 0, 255) &&
           Near(reader.At(1800, 1700), 0, 128, 0, 128) &&
           Near(reader.At(2200, 1700), 0, 0, 255, 255);
  };
  const auto Gone = [&]
  {
    return Near(reader.At(400, 1700), 0, 0, 0, 0) && Near(reader.At(1400, 1700), 0, 0, 0, 0) &&
           Near(reader.At(2200, 1700), 0, 0, 255, 255);
  };
  const auto Pixels = [&]
  {
    return reader.At(400, 1700).Str() + " " + reader.At(1400, 1700).Str() + " " +
           reader.At(1800, 1700).Str() + " " + reader.At(2200, 1700).Str();
  };

  // Lockstep: a frame for each change of the subtitles alone, none while they stay.
  Send(shown);
  bool drew = host.Frame(now += 16);
  Check(drew && Drawn(),
        "subtitles are drawn, an image and tinted text, below the window's contents", Pixels());
  Check(CountDraws(host, now, 60) == 0, "a subtitle that stays draws no frame");
  SubtitleState moved = shown;
  moved.items[0].x = 120;
  Send(moved);
  drew = host.Frame(now += 16);
  Check(drew && Near(reader.At(210, 1700), 0, 0, 0, 0) &&
            Near(reader.At(250, 1700), 255, 0, 0, 255),
        "a frame is drawn when only a subtitle moves", reader.At(210, 1700).Str());
  SubtitleState hidden = shown;
  hidden.drawn = false;
  Send(hidden);
  drew = host.Frame(now += 16);
  Check(drew && Gone(), "subtitles the application draws are not drawn", Pixels());
  Send(shown);
  host.Frame(now += 16);
  Send(SubtitleState{true, 1920, 1080, {}});
  drew = host.Frame(now += 16);
  Check(drew && Gone(), "a subtitle that ends is taken away", Pixels());

  if (threaded)
  {
    CFakePresenter presenter(host);
    Check(host.StartPresenting(&presenter), "presenting starts", host.GetError());
    host.Frame(now += 16);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    host.Frame(now += 16);
    size_t published = presenter.Pages().size();
    Send(shown);
    host.Frame(now += 16);
    Check(WaitFor([&] { return presenter.Pages().size() > published && Drawn(); }),
          "presenting, a page is published when only a subtitle appears", Pixels());
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    published = presenter.Pages().size();
    for (int i = 0; i < 300; ++i)
    {
      host.Frame(now += 16);
      std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
    Check(presenter.Pages().size() == published,
          "presenting, a subtitle that stays up for 5 s publishes no page",
          std::to_string(presenter.Pages().size() - published) + " pages");
    Send(SubtitleState{true, 1920, 1080, {}});
    host.Frame(now += 16);
    Check(WaitFor([&] { return presenter.Pages().size() > published && Gone(); }),
          "presenting, a page is published when only a subtitle ends", Pixels());
    host.StopPresenting();
  }

  Send({});
  host.DestroyAllWindows();
  host.LoadData(SCENE, "probe.qml");
  Settle(host, now);
}

// Runs this probe in OpenGL ES mode in a child process that writes its pictures to a new
// directory. \return the directory
std::string RunGlReference(const char* node)
{
  char dirTemplate[] = "/tmp/qtui-probe-gl-XXXXXX";
  const std::string dir = mkdtemp(dirTemplate);
  std::fflush(stdout);
  const pid_t pid = fork();
  if (pid == 0)
  {
    const int log = open((dir + "/gl.log").c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    dup2(log, STDOUT_FILENO);
    dup2(log, STDERR_FILENO);
    execl("/proc/self/exe", "qtui-probe", "--gl-reference", dir.c_str(), node, nullptr);
    _exit(127);
  }
  int status = -1;
  waitpid(pid, &status, 0);
  std::string last;
  int checks = 0;
  std::string timing;
  if (FILE* f = std::fopen((dir + "/gl.log").c_str(), "r"))
  {
    char line[512];
    while (std::fgets(line, sizeof(line), f))
    {
      std::string l(line);
      if (!l.empty() && l.back() == '\n')
        l.pop_back();
      checks += l.rfind("PASS", 0) == 0 || l.rfind("FAIL", 0) == 0;
      if (l.rfind("transient picture difference:", 0) == 0)
      {
        std::printf("GL reference: %s\n", l.c_str());
        ++g_transients;
      }
      if (l.rfind("starved retry:", 0) == 0)
      {
        std::printf("GL reference: %s\n", l.c_str());
        ++g_starvedRetries;
      }
      if (l.rfind("time at", 0) == 0)
        timing = l;
      last = l;
    }
    std::fclose(f);
  }
  std::printf("GL reference: %s\n", timing.c_str());
  Check(WIFEXITED(status) && WEXITSTATUS(status) == 0, "the GL reference run passes",
        std::to_string(checks) + " checks, " + last);
  return dir;
}

} // namespace

void Usage()
{
  std::fprintf(stderr,
               "usage: qtui-probe [--threaded] [--vulkan] [--no-compare] [--max-planes N]\n"
               "                  [--buffers N] [--modifiers M,M...] [--scanout] [--validation]\n"
               "                  [node]\n");
}

int main(int argc, char** argv)
{
  const char* node = "/dev/dri/renderD128";
  bool vulkan = false;
  bool threaded = false;
  bool compare = true;
  VulkanOptions options;
  bool buffersGiven = false;
  for (int i = 1; i < argc; ++i)
  {
    const std::string arg = argv[i];
    const bool value = i + 1 < argc;
    if (arg == "--vulkan")
      vulkan = true;
    else if (arg == "--threaded")
      threaded = true;
    else if (arg == "--no-compare")
      compare = false;
    else if (arg == "--gl-reference" && value)
      g_dumpDir = argv[++i];
    else if (arg == "--max-planes" && value)
      options.maxPlanes = std::atoi(argv[++i]);
    else if (arg == "--buffers" && value)
    {
      options.bufferCount = std::atoi(argv[++i]);
      buffersGiven = true;
    }
    else if (arg == "--modifiers" && value)
    {
      for (char* m = std::strtok(argv[++i], ","); m; m = std::strtok(nullptr, ","))
        options.modifiers.push_back(std::strtoull(m, nullptr, 0));
    }
    else if (arg == "--scanout")
      options.requireScanout = true;
    else if (arg == "--validation")
      options.validation = true;
    else if (arg.rfind("--", 0) == 0)
    {
      Usage();
      return 2;
    }
    else
      node = argv[i];
  }
  // The host draws into buffers, which the probe reads through EGL imports.
  const bool buffers = vulkan || threaded;
  if (buffers && compare)
    g_refDir = RunGlReference(node);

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

  CTestBackend backend;
  KODI::QTUI::CQtUiHost host;
  options.drmFd = fd;
  options.eglDisplay = display;
  host.SetThreaded(threaded);
  if (threaded && !vulkan)
  {
    // without --buffers, the four a threaded host has by default
    if (!buffersGiven)
      options.bufferCount = 4;
    host.SetBufferOptions(options);
  }
  const bool initialized = vulkan ? host.InitializeVulkan(options, WIDTH, HEIGHT, &backend)
                                  : host.Initialize(display, context, WIDTH, HEIGHT, &backend);
  if (!initialized || !host.LoadData(SCENE, "probe.qml"))
  {
    std::fprintf(stderr, "host: %s\n", host.GetError().c_str());
    return 1;
  }
  if (buffers)
  {
    const VulkanInfo info = host.GetVulkanInfo();
    std::printf("buffers: %s; %d buffers %s, %u plane(s), %sscanout%s%s\n",
                info.device.c_str(), info.bufferCount, info.modifierName.c_str(),
                info.planeCount, info.scanout ? "" : "no ", info.layoutWhy.empty() ? "" : "; ",
                info.layoutWhy.c_str());
  }
  if (buffers)
  {
    const VulkanInfo info = host.GetVulkanInfo();
    const bool listed = options.modifiers.empty() ||
                        std::find(options.modifiers.begin(), options.modifiers.end(),
                                  info.modifier) != options.modifiers.end();
    Check(info.bufferCount == options.bufferCount &&
              info.planeCount <= static_cast<uint32_t>(options.maxPlanes) && listed &&
              (info.scanout || !options.requireScanout),
          "the buffers are what was asked for");
  }
  Check(std::strcmp(std::setlocale(LC_NUMERIC, nullptr), "C") == 0,
        "the host's locale is untouched");

  int64_t now = 1000;
  Check(host.Frame(now), "the first frame draws");
  Check(HostState::Get() == before, "host context, surface and GL state are untouched");
  {
    // The thread's CPU time, the kernel's work for it included: a loaded host's preemption and
    // other clients' GPU work lengthen the wall time only.
    const auto cpuMs = []
    {
      timespec t{};
      clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
      return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
    };
    const double cpuStart = cpuMs();
    const auto start = std::chrono::steady_clock::now();
    FreeDriverBuffer();
    glFinish();
    const double wall =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    const double cpu = cpuMs() - cpuStart;
    char detail[64];
    std::snprintf(detail, sizeof(detail), "%.3f ms, %.3f ms wall", cpu, wall);
    Check(cpu < 5 && HostState::Get() == before,
          "freeing a driver buffer takes under 5 ms of the thread's CPU time and leaves the GL "
          "state as it was",
          detail);
  }

  // The readback changes host state on purpose from here on.
  glDisable(GL_SCISSOR_TEST);
  CReader reader;
  CQtUiGlImport import(display);
  if (buffers)
    reader.Attach(host, import);
  else
    reader.Attach(host.GetTexture());
  // at the same frame time, so that nothing animated moves
  g_redraw = [&host, &now, &reader, buffers]
  {
    host.Resize(WIDTH / 2, HEIGHT / 2);
    host.Frame(now);
    host.Resize(WIDTH, HEIGHT);
    host.Frame(now);
    while (host.IsLoading())
    {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      host.Frame(now);
    }
    if (!buffers)
      reader.Attach(host.GetTexture());
  };

  Pixel p = reader.At(100, 50);
  Check(p.Near(255, 0, 0, 255),
        buffers ? "opaque red at the top left (rows are top first)"
               : "opaque red at the top left (rows are bottom first)",
        p.Str());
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
  Snapshot(reader, "scene");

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
  Snapshot(reader, "osd");

  host.SetRootProperty("busy", false);
  host.SetRootProperty("visible", false);
  const std::string kodiDir = KodiChecks(host, backend, reader, now);

  NATIVE_PROBE::SProbe probe{
      .host = host,
      .backend = backend.native,
      .check = [](bool ok, const char* what, const std::string& detail)
      { Check(ok, what, detail); },
      .pixel = [&reader](int x, int y) {
        const Pixel p = reader.At(x, y);
        return NATIVE_PROBE::SRgba{p.r, p.g, p.b, p.a};
      },
      .region = [&reader](int x, int y, int w, int h) {
        std::vector<NATIVE_PROBE::SRgba> out;
        for (const Pixel& p : reader.Region(x, y, w, h))
          out.push_back({p.r, p.g, p.b, p.a});
        return out;
      },
      .settle = [&host, &now] { return Settle(host, now); },
      .countDraws = [&host, &now](int frames) { return CountDraws(host, now, frames); },
      .advance = [&host, &now](int64_t ms) {
        for (const int64_t end = now + ms; now < end;)
          host.Frame(now += 16);
      },
      .imageRequest = [&backend](const std::string& url) { return backend.Request(url); },
      .loadedOnMainThread = [&backend] { return backend.loadedOnMainThread; },
      .setBool = [&backend](const std::string& condition, bool value) {
        backend.bools[condition] = value;
      },
      .setLabel = [&backend](const std::string& name, const std::string& value) {
        backend.labels[name] = value;
      },
      .setControl = [&backend](int id, const ControlState& control) {
        backend.controls[id] = control;
      },
      .setContainer = [&backend](int id, const ContainerState& container) {
        backend.containers[id] = container;
      },
      .now = [&now] { return static_cast<int64_t>(now); },
      .backendCalls = [&backend] { return backend.getCalls; },
      .polls = [&backend](const std::string& name) { return backend.Polls(name); },
      .width = WIDTH,
      .height = HEIGHT,
      .snapshot = [&reader](const std::string& name) { Snapshot(reader, name); }};
  NATIVE_PROBE::Run(probe);
  NATIVE_PROBE::RunHomeReads(probe);
  NATIVE_PROBE::RunState(probe);
  NATIVE_PROBE::RunItems(probe);
  NATIVE_PROBE::RunDialogs(probe);
  NATIVE_PROBE::RunTv(probe);
  NATIVE_PROBE::RunVideoArea(probe);
  NATIVE_PROBE::RunControls(probe);

  if (Snapshots())
  {
    host.DestroyAllWindows();
    host.LoadData(TEXT_QML, "text.qml");
    Settle(host, now);
    // The edges of glyphs magnified from a distance field differ a little more: the two APIs
    // filter its 8-bit texture differently, and magnification steepens the edge.
    Snapshot(reader, "text", 6);
  }
  if (buffers)
    VulkanChecks(host, backend, reader, import, now, kodiDir, vulkan);
  HiddenChecks(host, reader, now);
  TimerChecks(host, backend, now, {}, "with a frame every 16 ms");
  GarbageChecks(host, now, false, "with a frame every 16 ms");
  host.LoadData(SCENE, "probe.qml");
  Settle(host, now);
  if (threaded)
    ThreadedChecks(host, backend, reader, now);
  SubtitleChecks(host, backend, reader, now, threaded);

  while (glGetError() != GL_NO_ERROR)
    ;
  if (buffers)
  {
    host.SetRootProperty("visible", true);
    host.Frame(now += 16);
    const CQtUiBuffer old = host.AcquireBuffer();
    const Pixel before = reader.At(old, 20, 20);
    const bool resized = host.Resize(WIDTH / 2, HEIGHT / 2);
    const bool drew = host.Frame(now += 16);
    const CQtUiBuffer b = host.AcquireBuffer();
    Check(resized && drew && b.Info().width == WIDTH / 2 && b.Info().height == HEIGHT / 2 &&
              b.Info().id > old.Info().id && !host.Resize(WIDTH / 2, HEIGHT / 2),
          "a resize renders into a new target");
    const Pixel after = reader.At(old, 20, 20);
    Check(old.Info().width == WIDTH && before.a == 255 &&
              std::memcmp(&before, &after, sizeof(Pixel)) == 0 &&
              glGetError() == GL_NO_ERROR,
          "a buffer held over a resize stays readable", after.Str());
  }
  else
  {
    const GLuint target = host.GetTexture();
    const bool resized = host.Resize(WIDTH / 2, HEIGHT / 2);
    Check(resized && host.Frame(now += 16) && host.GetTexture() != target &&
              glGetError() == GL_NO_ERROR && !host.Resize(WIDTH / 2, HEIGHT / 2),
          "a resize renders into a new target");
  }

  Check(eglGetCurrentContext() == context && eglGetCurrentSurface(EGL_DRAW) == surface,
        "the host context is current at the end");
  if (!g_refDir.empty())
    std::filesystem::remove_all(g_refDir);
  std::printf("%s; transient picture differences: %d; starved retries: %d\n",
              g_failures == 0 ? "ALL PASS" : "FAILURES", g_transients, g_starvedRetries);
  return g_failures == 0 ? 0 : 1;
}

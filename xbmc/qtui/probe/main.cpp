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
#include "QtUiHost.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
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


// The Kodi QML types, textures and windows, against a backend the checks change.

using namespace KODI::QTUI;

class CTestBackend : public IBackend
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

  int RegisterBool(int windowId, const std::string& expression) override
  {
    boolWindows[expression] = windowId;
    return Handle(m_boolNames, expression);
  }
  bool GetBool(int handle, const ItemRef&) override
  {
    ++getCalls;
    ++m_boolPolls[handle];
    auto it = bools.find(m_boolNames[handle]);
    return it != bools.end() && it->second;
  }
  int RegisterLabel(int, const std::string& label, const std::string& fallback) override
  {
    ++labelRegistrations;
    const int handle = Handle(m_labelNames, label);
    m_fallbacks[handle] = fallback;
    return handle;
  }
  std::string GetLabel(int handle, const ItemRef& item) override
  {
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
    if (item.index >= 0)
    {
      const uint64_t generation = itemGenerations[item.index];
      if (generation != 0 && generation == stamp)
        return false;
      stamp = generation;
    }
    return IBackend::UpdateLabel(handle, item, label, stamp);
  }
  ControlState GetControl(int, int id) override
  {
    auto it = controls.find(id);
    return it != controls.end() ? it->second : ControlState{};
  }
  ContainerState GetContainer(int, int id) override
  {
    auto it = containers.find(id);
    return it != containers.end() ? it->second : ContainerState{};
  }
  std::vector<ChildInfo> GetChildren(int, int id) override
  {
    auto it = groups.find(id);
    return it != groups.end() ? it->second : std::vector<ChildInfo>{};
  }
  uint32_t GetColor(const std::string& name) override { return name == "probegreen" ? 0xff00ff00 : 0; }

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
    return native.OpenList(windowId, spec);
  }
  void CloseList(int handle) override { native.CloseList(handle); }
  void SubscribeState(uint32_t domains) override { native.state.Subscribe(domains); }
  StateValue WatchState(const StateKey& key) override { return native.state.Watch(key); }
  bool TakeStateChanges(StateBatch& batch) override { return native.TakeStateChanges(batch); }
  std::vector<ListItem> GetListItems(int handle) override { return native.GetListItems(handle); }
  std::string GetListItemLabel(int handle, int row, const std::string& label) override
  {
    return native.GetListItemLabel(handle, row, label);
  }
  bool DoListItemAction(int handle, int row, ItemAction action) override
  {
    return native.DoListItemAction(handle, row, action);
  }
  bool ExecuteBuiltin(int windowId, const std::string& builtin) override
  {
    return native.ExecuteBuiltin(windowId, builtin);
  }
  std::string Localize(int id) override { return native.Localize(id); }

private:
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

void KodiChecks(CQtUiHost& host, CTestBackend& backend, CReader& reader, int64_t& now)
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
  Check(frames > 5 && frames < 200 && worst < 20,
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
}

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

  CTestBackend backend;
  KODI::QTUI::CQtUiHost host;
  if (!host.Initialize(display, context, WIDTH, HEIGHT, &backend) || !host.LoadData(SCENE, "probe.qml"))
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

  host.SetRootProperty("busy", false);
  host.SetRootProperty("visible", false);
  KodiChecks(host, backend, reader, now);

  NATIVE_PROBE::SProbe probe{
      .host = host,
      .backend = backend.native,
      .check = [](bool ok, const char* what, const std::string& detail)
      { Check(ok, what, detail); },
      .pixel = [&reader](int x, int y) {
        const Pixel p = reader.At(x, y);
        return NATIVE_PROBE::SRgba{p.r, p.g, p.b, p.a};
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
      .now = [&now] { return static_cast<int64_t>(now); },
      .backendCalls = [&backend] { return backend.getCalls; },
      .polls = [&backend](const std::string& name) { return backend.Polls(name); },
      .width = WIDTH,
      .height = HEIGHT};
  NATIVE_PROBE::Run(probe);
  NATIVE_PROBE::RunState(probe);

  while (glGetError() != GL_NO_ERROR)
    ;
  const GLuint target = host.GetTexture();
  const bool resized = host.Resize(WIDTH / 2, HEIGHT / 2);
  Check(resized && host.Frame(now += 16) && host.GetTexture() != target &&
            glGetError() == GL_NO_ERROR && !host.Resize(WIDTH / 2, HEIGHT / 2),
        "a resize renders into a new target");

  Check(eglGetCurrentContext() == context && eglGetCurrentSurface(EGL_DRAW) == surface,
        "the host context is current at the end");
  std::printf("%s\n", g_failures == 0 ? "ALL PASS" : "FAILURES");
  return g_failures == 0 ? 0 : 1;
}

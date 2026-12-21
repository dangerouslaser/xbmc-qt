/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "NativeChecks.h"

#include "QtUiHost.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include <sys/stat.h>

#include <QtCore/QCoreApplication>
#include <QtCore/QThread>
#include <QtCore/private/qhooks_p.h>

using namespace KODI::QTUI;

namespace NATIVE_PROBE
{

int CNativeBackend::OpenList(int, const ListSpec& spec)
{
  if (spec.path.rfind("test://", 0) != 0 && !lists.contains(spec.path))
    return -1;
  ++opened;
  m_handles[m_next] = spec.path;
  return m_next++;
}

int CNativeBackend::OpenWindowItems(int, int controlId)
{
  const std::string path = "window://" + std::to_string(controlId);
  if (!lists.contains(path))
    return -1;
  ++opened;
  m_handles[m_next] = path;
  return m_next++;
}

void CNativeBackend::CloseList(int handle)
{
  closed += m_handles.erase(handle);
  m_sent.erase(handle);
  m_media.erase(handle);
  m_mediaSent.erase(handle);
}

int CNativeBackend::OpenMediaWindow(int windowId)
{
  if (!mediaWindows.contains(windowId))
    return -1;
  ++opened;
  m_handles[m_next] = "media://" + std::to_string(windowId);
  m_media[m_next] = windowId;
  return m_next++;
}

void CNativeBackend::SelectMediaItem(int handle, int row)
{
  if (const auto it = m_media.find(handle); it != m_media.end())
    mediaSelects.emplace_back(it->second, row);
}

void CNativeBackend::CancelMediaLoad(int handle)
{
  if (const auto it = m_media.find(handle); it != m_media.end())
    mediaCancels.push_back(it->second);
}

void CNativeBackend::SendMediaAction(int handle, int action, const std::string& text)
{
  if (const auto it = m_media.find(handle); it != m_media.end())
    mediaActions.emplace_back(it->second, action, text);
}

void CNativeBackend::SendMediaCommand(int handle,
                                      MediaCommand command,
                                      int value,
                                      const std::string& text)
{
  if (const auto it = m_media.find(handle); it != m_media.end())
    mediaCommands.emplace_back(it->second, command, value, text);
}

int CNativeBackend::OpenTv(bool radio)
{
  ++tvOpened;
  m_tvs[m_next] = {};
  return m_next++;
}

void CNativeBackend::CloseTv(int handle)
{
  ++tvClosed;
  m_tvs.erase(handle);
}

void CNativeBackend::WantTvGuide(int handle,
                                 const std::vector<int64_t>& channels,
                                 int64_t from,
                                 int64_t to)
{
  tvWants.push_back({channels, from, to});
  if (const auto it = m_tvs.find(handle); it != m_tvs.end())
  {
    it->second.want = tvWants.back();
    it->second.guideSent.clear();
  }
}

bool CNativeBackend::TakeStateChanges(StateBatch& batch)
{
  bool changed = state.Take(batch);
  // as Kodi's: the state when it changed, and the programmes asked for when they changed
  for (auto& [handle, open] : m_tvs)
  {
    if (open.all || tv != open.sent)
    {
      open.sent = tv;
      open.all = false;
      batch.tv.emplace_back(handle, tv);
    }
    for (const int64_t channel : open.want.channels)
    {
      TvGuide guide{channel, {}};
      for (const TvProgramme& programme : programmes[channel])
        if (programme.end > open.want.from && programme.start < open.want.to)
          guide.programmes.push_back(programme);
      const auto sent = open.guideSent.find(channel);
      if (sent != open.guideSent.end() && sent->second == guide.programmes)
        continue;
      open.guideSent[channel] = guide.programmes;
      batch.guides.emplace_back(handle, std::move(guide));
    }
  }
  if (!batch.tv.empty() || !batch.guides.empty())
  {
    batch.changed |= STATE_TV;
    changed = true;
  }
  if (!rowUpdates.empty() || !m_answers.empty())
  {
    batch.rows = std::move(rowUpdates);
    rowUpdates.clear();
    batch.details = std::move(m_answers);
    m_answers.clear();
    batch.changed |= STATE_ITEMS;
    changed = true;
  }
  for (const auto& [handle, windowId] : m_media)
  {
    MediaWindowState now = mediaWindows[windowId];
    const List& list = lists[m_handles[handle]];
    now.list = {list.generation, list.updating};
    if (now == m_mediaSent[handle])
      continue;
    m_mediaSent[handle] = now;
    batch.mediaWindows.emplace_back(handle, std::move(now));
    batch.changed |= STATE_MEDIA_WINDOW;
    changed = true;
  }
  for (const auto& [handle, path] : m_handles)
  {
    if (m_media.contains(handle))
      continue;
    // A list erased while still open stays gone.
    const auto list = lists.find(path);
    if (list == lists.end())
      continue;
    const ListState now{list->second.generation, list->second.updating};
    if (now == m_sent[handle])
      continue;
    m_sent[handle] = now;
    batch.lists.emplace_back(handle, now);
    batch.changed |= STATE_LISTS;
    changed = true;
  }
  if (subtitlesChanged)
  {
    batch.subtitles = subtitles;
    batch.changed |= STATE_SUBTITLES;
    subtitlesChanged = false;
    changed = true;
  }
  return changed;
}

int CNativeBackend::HandleOf(const std::string& path) const
{
  for (const auto& [handle, p] : m_handles)
  {
    if (p == path)
      return handle;
  }
  return -1;
}

std::vector<ItemRow> CNativeBackend::GetListItems(int handle)
{
  listReads.push_back(m_handles[handle]);
  const List& list = lists[m_handles[handle]];
  return {list.items.begin(), list.items.end()};
}

bool CNativeBackend::GetListItem(int handle, int row, ItemData& item)
{
  const List& list = lists[m_handles[handle]];
  if (row < 0 || row >= static_cast<int>(list.items.size()))
    return false;
  item = list.items[row];
  return true;
}

std::string CNativeBackend::GetListItemLabel(int handle, int row, const std::string& label)
{
  const List& list = lists[m_handles[handle]];
  auto it = list.labels.find(std::to_string(row) + ":" + label);
  return it != list.labels.end() ? it->second : std::string();
}

bool CNativeBackend::DoListItemAction(int handle, int row, int action)
{
  actions.emplace_back(m_handles[handle], row, action);
  return true;
}

int CNativeBackend::TranslateAction(const std::string& name)
{
  static const std::map<std::string, int> ids{
      {"left", 1},   {"right", 2},   {"up", 3},           {"down", 4},  {"select", 7},
      {"info", 11},  {"queue", 34},  {"play", 79},        {"contextmenu", 117}};
  const auto it = ids.find(name);
  return it != ids.end() ? it->second : 0;
}

int CNativeBackend::RequestItemDetails(const std::string& mediaType, int dbId)
{
  const auto it = details.find("db:" + mediaType + ":" + std::to_string(dbId));
  if (it == details.end())
    return 0;
  m_answers.emplace_back(++detailRequests, it->second);
  return detailRequests;
}

bool CNativeBackend::ExecuteBuiltin(int windowId, const std::string& builtin)
{
  builtins.emplace_back(windowId, builtin);
  return true;
}

std::string CNativeBackend::Localize(int id)
{
  localized.push_back(id);
  return id == 42 ? "forty-two" : std::string();
}

std::vector<std::pair<int, std::string>> CNativeBackend::GetStrings()
{
  return {{42, "forty-two"}};
}

std::string CNativeBackend::ExpandCondition(const std::string& condition)
{
  std::string expanded = condition;
  for (const auto& [name, value] : expressions)
  {
    const std::string reference = "$EXP[" + name + "]";
    for (size_t at = expanded.find(reference); at != std::string::npos;
         at = expanded.find(reference, at))
      expanded.replace(at, reference.size(), "[" + value + "]");
  }
  return expanded;
}

bool CNativeBackend::SetSetting(const std::string& id, const std::string& value)
{
  settings.emplace_back(id, value);
  return true;
}

namespace
{

// Indicators are 20x20 squares in a row at the top: green when what they show holds.
const char* NATIVE_QML = R"QML(
import QtQuick
import Kodi

FocusScope {
    id: root
    property bool open
    property bool busy
    property color keyColor: "#ff0000"
    property int toggles
    property int resets
    property bool executed

    onOpenChanged: if (!open) { busy = true; closing.start() }
    NumberAnimation {
        id: closing
        target: root; property: "opacity"; to: 0; duration: 300
        onFinished: root.busy = false
    }

    component Indicator: Rectangle {
        property int slot
        property bool ok
        x: slot * 30; y: 0; width: 20; height: 20
        color: ok ? "#00ff00" : "#ff0000"
    }

    DirectoryModel {
        id: items
        path: "test://list"
        onModelReset: root.resets++
    }

    ListView {
        id: list
        y: 100; width: 600; height: 50
        orientation: ListView.Horizontal
        model: items
        focus: true
        // The default highlight's SmoothedAnimations stop on a wall-clock timer.
        highlightFollowsCurrentItem: false
        delegate: Rectangle {
            required property string label
            required property string label2
            width: 50; height: 50
            color: "#0000ff"
        }
        Keys.onPressed: event => {
            switch (event.key) {
            case Qt.Key_Left: root.keyColor = "#00ff00"; break
            case Qt.Key_Return: items.activate(currentIndex); break
            case Qt.Key_Menu: items.contextMenu(currentIndex); break
            case Qt.Key_Info: items.showInfo(currentIndex); break
            case Qt.Key_MediaPlay: items.play(currentIndex); break
            case Qt.Key_Home: root.executed = Kodi.execute("ActivateWindow(Videos)"); break
            default: return
            }
            event.accepted = true
        }
    }

    Connections {
        target: Kodi
        function onActionTriggered(action) {
            if (action.name === "togglewatched") {
                root.toggles++
                action.accepted = true
            }
        }
    }

    Indicator { slot: 0; ok: list.activeFocus }
    Rectangle { x: 30; width: 20; height: 20; color: root.keyColor }
    Indicator { slot: 2; ok: items.status === DirectoryModel.Loading && items.count === 0 }
    Indicator {
        slot: 3
        ok: {
            if (items.status !== DirectoryModel.Ready || items.count !== 3 || list.count !== 3)
                return false
            const a = items.get(0), b = items.get(1), c = items.get(2)
            return a.label === "a" && a.isFolder === true && a.mediaType === "movie"
                && b.label2 === "B" && b.year === 2001 && b.rating === 7.5 && b.title === "Title b"
                && b.plot === undefined && items.itemAt(1).plot === "Plot b"
                && b.duration === 5400 && b.playCount === 2
                && b.art.poster === "big" && b.art.fanart === "red"
                && c.resumePercent === 50 && c.season === 1 && c.episode === 2
                && c.tvShowTitle === "Show" && c.path === "test://c" && c.key === "test://c"
                && items.info(1, "ListItem.Studio") === "Studio b"
                && list.itemAtIndex(1) !== null && list.itemAtIndex(1).label2 === "B"
        }
    }
    Indicator {
        slot: 4
        ok: list.count === 4 && list.currentItem !== null && list.currentItem.label === "c"
            && items.get(2).label2 === "B2" && root.resets === 0
    }
    Indicator { slot: 5; ok: list.count === 2 && list.currentIndex === 1 && root.resets === 0 }
    Indicator { slot: 6; ok: root.toggles === 1 }
    Indicator { slot: 7; ok: Kodi.localize(42) === "forty-two" && Kodi.localize(43) === "" && root.executed }
    Indicator { slot: 8; ok: image.status === Image.Ready }
    function cover(url) { return (Kodi.imageTone(url, Qt.rect(0, 0, 1, 1)) || { cover: -1 }).cover }
    Indicator {
        slot: 9
        ok: opaque.status === Image.Ready && half.status === Image.Ready && cover("red") > 0.99 &&
            Math.abs(cover("half") - 128 / 255) < 0.01
    }

    Image {
        id: image
        x: 0; y: 40; width: 50; height: 30
        sourceSize: Qt.size(50, 30)
        source: Kodi.image("big")
    }
    Image { id: opaque; x: 60; y: 40; width: 4; height: 4; source: Kodi.image("red") }
    Image { id: half; x: 70; y: 40; width: 4; height: 4; source: Kodi.image("half") }
}
)QML";

// Converted windows: laid out in the skin's coordinates and scaled to the output.
const char* CONVERTED_QML = R"QML(
import QtQuick
Item {
    property bool open
    property int skinWidth: 1920
    property int skinHeight: 1080
    Rectangle { x: 100; y: 100; width: 10; height: 10; color: "#00ff00" }
    Text { x: 200; y: 100; text: "Kodi"; font.pixelSize: 40; color: "white" }
}
)QML";

const char* SHADOWED_QML = R"QML(
import QtQuick
Item {
    property bool open
    property int skinWidth: 1920
    property int skinHeight: 1080
    Rectangle { width: 20; height: 20; color: "#ff00ff" }
}
)QML";

// A native window with a video area in a frame, active while a video plays: Left moves both 100
// to the right, Up hides their parent, Down makes a second area active, Right starts or stops an
// animation elsewhere. With "moves", a timer moves them once, 300 ms after the window opens.
const char* VIDEO_QML = R"QML(
import QtQuick
import Kodi

FocusScope {
    id: root
    property bool open
    property bool keepAlive: true
    property bool moves: false
    property real areaX: 100
    property bool shown: true
    property bool second: false
    property bool spinning: false
    focus: true

    onOpenChanged: if (!open) closing.start()
    NumberAnimation { id: closing; target: root; property: "opacity"; to: 0; duration: 300 }

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Left)
            root.areaX += 100
        else if (event.key === Qt.Key_Up)
            root.shown = !root.shown
        else if (event.key === Qt.Key_Down)
            root.second = !root.second
        else if (event.key === Qt.Key_Right)
            root.spinning = !root.spinning
        else
            return
        event.accepted = true
    }

    Item {
        visible: root.shown
        VideoArea { x: root.areaX; y: 108; width: 960; height: 540; active: Kodi.player.hasVideo }
        Rectangle {
            x: root.areaX - 4; y: 104; width: 968; height: 548
            color: "transparent"; border.color: "white"; border.width: 4
        }
        VideoArea { width: 100; height: 100; active: root.second }
    }
    Rectangle {
        y: 900; width: 20; height: 20; color: "white"
        NumberAnimation on x {
            running: root.spinning; from: 0; to: 400; duration: 400; loops: Animation.Infinite
        }
    }
    Timer { running: root.moves && root.open; interval: 300; onTriggered: root.areaX += 100 }
}
)QML";

// A native window operating four controls: Return toggles radio 10, Right and Left step spin 12,
// Info opens edit 9's input, Menu clicks button 26 by action id. Squares along the top turn green
// with radio 10 selected, spin 12 at "2" and edit 9 holding "typed".
const char* CONTROLS_QML = R"QML(
import QtQuick
import Kodi

FocusScope {
    property bool open
    focus: true

    ControlState { id: radio; controlId: 10 }
    ControlState { id: spin; controlId: 12 }
    ControlState { id: edit; controlId: 9 }
    ControlState { id: button; controlId: 26 }

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Return)
            radio.act("select")
        else if (event.key === Qt.Key_Right)
            spin.act("right")
        else if (event.key === Qt.Key_Left)
            spin.act("left")
        else if (event.key === Qt.Key_Info)
            edit.act("select")
        else if (event.key === Qt.Key_Menu)
            button.act(7)
        else
            return
        event.accepted = true
    }
    Connections {
        target: Kodi
        function onActionTriggered(action) {
            if (action.id === 0xFFFE) {
                button.act(action.id, action.text)
                action.accepted = true
            }
        }
    }

    Repeater {
        model: [radio.selected, spin.label2 === "2", edit.label2 === "typed"]
        Rectangle { x: index * 60; width: 40; height: 40; color: modelData ? "#00ff00" : "#ff0000" }
    }
}
)QML";

bool Write(const std::string& path, const char* text)
{
  FILE* f = std::fopen(path.c_str(), "w");
  if (!f)
    return false;
  std::fputs(text, f);
  std::fclose(f);
  return true;
}

ItemData Item(const std::string& label)
{
  ItemData item;
  item.label = label;
  item.path = "test://" + label;
  item.key = item.path;
  return item;
}

std::string Str(const SRgba& p)
{
  char buf[40];
  std::snprintf(buf, sizeof(buf), "(%d,%d,%d,%d)", p.r, p.g, p.b, p.a);
  return buf;
}

bool Green(const SRgba& p)
{
  return p.r < 30 && p.g > 225 && p.b < 30 && p.a > 225;
}

//! While it lives, the QObjects made on the Qt thread are counted, and each takes \p cost of it:
//! a slow host, on which the incubator's share of a frame holds only a few objects.
class CSlowObjects
{
public:
  explicit CSlowObjects(std::chrono::microseconds cost)
  {
    s_cost = cost;
    s_previous = std::exchange(qtHookData[QHooks::AddQObject], reinterpret_cast<quintptr>(&Made));
  }
  ~CSlowObjects() { qtHookData[QHooks::AddQObject] = s_previous; }
  int Count() const { return s_count; }

private:
  static void Made(QObject* object)
  {
    if (s_previous)
      reinterpret_cast<void (*)(QObject*)>(s_previous)(object);
    if (QThread::currentThread() != QCoreApplication::instance()->thread())
      return;
    ++s_count;
    for (const auto end = std::chrono::steady_clock::now() + s_cost;
         std::chrono::steady_clock::now() < end;)
    {
    }
  }

  static inline quintptr s_previous{0};
  static inline std::chrono::microseconds s_cost{0};
  static inline std::atomic<int> s_count{0};
};

} // namespace

void Run(SProbe& probe)
{
  CQtUiHost& host = probe.host;
  CNativeBackend& backend = probe.backend;
  const auto check = probe.check;

  char dirTemplate[] = "/tmp/qtui-native-XXXXXX";
  const std::string dir = mkdtemp(dirTemplate);
  mkdir((dir + "/native").c_str(), 0755);
  Write(dir + "/native/Native.qml", NATIVE_QML);
  Write(dir + "/Native.qml", SHADOWED_QML);
  Write(dir + "/Converted.qml", CONVERTED_QML);
  host.SetSkinDir(dir);

  check(host.IsNativeWindow("Native") && host.HasWindow("Native") &&
            !host.IsNativeWindow("Converted") && host.HasWindow("Converted"),
        "native/<name>.qml is a native window", "");

  // The scene's pixels are output pixels: indicator i is at (60 i + 20, 20) with ratio 2.
  host.SetDevicePixelRatio(2.0);
  auto indicator = [&probe](int slot) { return probe.pixel(slot * 60 + 20, 20); };

  backend.lists["test://list"].updating = true;
  check(host.OpenWindow(500, "Native"), "a native window opens", host.GetError());
  probe.settle();
  const SRgba corner = probe.pixel(10, 10);
  check(!(corner.r > 200 && corner.b > 200), "the native file wins over the converted one",
        Str(corner));
  check(Green(indicator(0)), "the native root's focus scope has active focus",
        Str(indicator(0)));
  check(Green(indicator(2)), "a list being fetched is Loading and empty", Str(indicator(2)));
  check(backend.opened == 1, "the model opens its list once",
        std::to_string(backend.opened));

  // Rows and their roles
  ItemData a = Item("a");
  a.isFolder = true;
  a.mediaType = "movie";
  ItemData b = Item("b");
  b.label2 = "B";
  b.title = "Title b";
  b.plot = "Plot b";
  b.year = 2001;
  b.rating = 7.5;
  b.duration = 5400;
  b.playCount = 2;
  b.art = {{"poster", "big"}, {"fanart", "red"}};
  ItemData c = Item("c");
  c.resumePercent = 50;
  c.season = 1;
  c.episode = 2;
  c.tvShowTitle = "Show";
  auto& list = backend.lists["test://list"];
  list.items = {a, b, c};
  list.labels["1:ListItem.Studio"] = "Studio b";
  list.updating = false;
  list.generation = 1;
  probe.settle();
  check(Green(indicator(3)), "the model's rows, roles, get() and info()", Str(indicator(3)));
  check(Green(indicator(8)), "Kodi.image() loads through the backend", Str(indicator(8)));
  check(Green(indicator(9)), "Kodi.imageTone() tells an opaque image from a translucent one",
        Str(indicator(9)));
  const auto request = probe.imageRequest("big");
  check(request.first == 100 && request.second == 60,
        "an image is decoded at sourceSize times the device pixel ratio",
        std::to_string(request.first) + "x" + std::to_string(request.second));
  check(!probe.loadedOnMainThread(), "images load on worker threads", "");

  // Keys
  check(host.SendAction(NavKey::Left, 1, "left"), "a handled key is accepted", "");
  probe.settle();
  check(Green(indicator(1)), "the key reached the focused item as Qt::Key_Left",
        Str(indicator(1)));
  check(!host.SendAction(NavKey::PageDown, 6, "pagedown"), "an unhandled key is not accepted",
        "");
  check(host.SendAction(NavKey::None, 300, "togglewatched") &&
            !host.SendAction(NavKey::None, 301, "other"),
        "other actions go to Kodi.actionTriggered, accepted by a handler only", "");
  probe.settle();
  check(Green(indicator(6)), "the action handler ran once", Str(indicator(6)));

  // Updates keep the current item and are not resets.
  host.SendAction(NavKey::Right, 2, "right");
  host.SendAction(NavKey::Right, 2, "right");
  ItemData x = Item("x");
  ItemData b2 = b;
  b2.label2 = "B2";
  list.items = {x, a, b2, c};
  list.generation = 2;
  probe.settle();
  check(Green(indicator(4)),
        "an insertion and a change are applied in place; the current item stays",
        Str(indicator(4)));
  list.items = {x, c};
  list.generation = 3;
  probe.settle();
  check(Green(indicator(5)), "removals keep the current item", Str(indicator(5)));

  // Item actions on the current row (c, row 1)
  backend.actions.clear();
  const bool handled = host.SendAction(NavKey::Select, 7, "select") &&
                       host.SendAction(NavKey::ContextMenu, 117, "contextmenu") &&
                       host.SendAction(NavKey::Info, 11, "info") &&
                       host.SendAction(NavKey::Play, 79, "play");
  const bool actionsOk =
      backend.actions.size() == 4 &&
      backend.actions[0] == std::make_tuple(std::string("test://list"), 1, 7) &&
      std::get<2>(backend.actions[1]) == 117 && std::get<2>(backend.actions[2]) == 11 &&
      std::get<2>(backend.actions[3]) == 79;
  check(handled && actionsOk, "item actions reach the backend for the current row",
        std::to_string(backend.actions.size()) + " actions");

  backend.builtins.clear();
  host.SendAction(NavKey::Home, 159, "firstpage");
  probe.settle();
  check(backend.builtins.size() == 1 && backend.builtins[0].first == 500 &&
            backend.builtins[0].second == "ActivateWindow(Videos)" && Green(indicator(7)) &&
            backend.localized.empty(),
        "Kodi.execute() goes to the backend for the input window, Kodi.localize() answers from "
        "the strings taken with the skin",
        std::to_string(backend.localized.size()) + " strings asked one by one");

  check(probe.countDraws(100) == 0 && !host.IsAnimating(), "an idle native window draws nothing",
        "");

  // Closing: the root keeps the window busy until its transition ends.
  host.CloseWindow(500);
  probe.countDraws(1);
  check(host.IsWindowBusy(500) && host.IsAnimating(), "a closing native window is busy", "");
  probe.advance(400);
  check(!host.IsWindowBusy(500), "it is no longer busy once its transition ended", "");
  host.DestroyWindow(500);
  probe.countDraws(2);
  check(backend.closed == backend.opened, "destroying the window closes its lists",
        std::to_string(backend.closed) + " of " + std::to_string(backend.opened));

  // Converted windows look the same at any ratio: (100, 100) in a 1920x1080 skin is
  // (200, 200) in a 3840x2160 output.
  std::vector<SRgba> pixels[2];
  for (const double ratio : {1.0, 2.0})
  {
    host.SetDevicePixelRatio(ratio);
    host.OpenWindow(501, "Converted");
    probe.settle();
    auto& out = pixels[ratio == 2.0 ? 1 : 0];
    for (const auto& [px, py] : std::vector<std::pair<int, int>>{
             {205, 205}, {195, 205}, {225, 205}, {420, 240}, {460, 250}, {500, 230}})
      out.push_back(probe.pixel(px, py));
    host.DestroyWindow(501);
    probe.settle();
  }
  bool same = Green(pixels[0][0]) && !Green(pixels[0][1]);
  for (size_t i = 0; i < pixels[0].size(); ++i)
    same = same && std::abs(pixels[0][i].r - pixels[1][i].r) <= 8 &&
           std::abs(pixels[0][i].a - pixels[1][i].a) <= 8;
  check(same, "a converted window renders the same at ratios 1 and 2",
        Str(pixels[0][0]) + " " + Str(pixels[1][0]));

  // The native Home, idle: deployed by the caller with its shaders baked.
  const char* skin = std::getenv("QTUI_NATIVE_SKIN");
  if (!skin)
  {
    std::printf("SKIP the native Home (QTUI_NATIVE_SKIN is not set)\n");
    host.SetDevicePixelRatio(1.0);
    return;
  }
  for (const char* condition :
       {"!Skin.HasSetting(HomeMenuNoMovieButton)", "!Skin.HasSetting(HomeMenuNoTVShowButton)"})
    probe.setBool(condition, true);
  // as Estuary defines it
  backend.expressions["setup_lg"] =
      "Skin.HasSetting(setup_tv_lg) + System.AddonIsEnabled(service.webostv)";
  host.SetSkinDir(skin);
  host.SetDevicePixelRatio(2.0);
  check(host.IsNativeWindow("Home") && host.OpenWindow(10000, "Home"), "the native Home opens",
        host.GetError());
  probe.settle();
  if (probe.snapshot)
    probe.snapshot("home");
  const int64_t calls = probe.backendCalls();
  const auto t0 = std::chrono::steady_clock::now();
  const int draws = probe.countDraws(300);
  const double idleMs =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() /
      300;
  check(draws == 0 && !host.IsAnimating(), "the idle native Home draws nothing",
        std::to_string(draws) + " draws in 300 frames, " + std::to_string(idleMs) +
            " ms per idle frame");
  const int64_t asked = probe.backendCalls() - calls;
  check(asked == 0, "the idle native Home polls no condition or label",
        std::to_string(asked) + " asked for in 300 frames");
  check(host.SendAction(NavKey::Down, 4, "down") && host.SendAction(NavKey::Up, 3, "up") &&
            !host.SendAction(NavKey::Back, 92, "back") && !host.SendAction(NavKey::Left, 1, "left"),
        "Home takes navigation and leaves Back and Left at its menu to Kodi", "");
  probe.settle();
  check(probe.countDraws(100) == 0 && !host.IsAnimating(), "and is idle again after moving", "");

  // Two rows of the movies section, arriving in the opposite order to theirs.
  const std::string inProgress = "special://skin/playlists/inprogress_movies.xsp";
  const std::string recent = "special://skin/playlists/recent_unwatched_movies.xsp";
  for (const char* setting : {"movies_inprogress", "movies_recentlyadded"})
    probe.setBool(std::string("Library.HasContent(movies) + !Skin.HasSetting(home_no_") +
                      setting + "_widget)",
                  true);
  backend.state.Set("library.hasMovies", "true", probe.now());
  const auto fill = [&backend](const std::string& path, std::vector<std::string> labels,
                               uint32_t generation) {
    auto& list = backend.lists[path];
    list.items.clear();
    for (const std::string& label : labels)
    {
      list.items.push_back(Item(label));
      list.items.back().mediaType = "movie";
    }
    list.generation = generation;
  };
  const auto arrive = [&](uint32_t generation) {
    fill(recent, {"r0", "r1", "r2"}, generation);
    probe.advance(200);
    fill(inProgress, {"p0", "p1"}, generation);
    probe.settle();
  };
  const auto activated = [&backend](const std::string& path, int row) {
    return !backend.actions.empty() &&
           backend.actions.back() == std::make_tuple(path, row, 7);
  };
  fill(inProgress, {}, 0);
  fill(recent, {}, 0);
  host.CloseWindow(10000);
  probe.advance(600);
  host.DestroyWindow(10000);
  host.OpenWindow(10000, "Home");
  probe.advance(200);
  arrive(1);
  check(host.SendAction(NavKey::Right, 2, "right") &&
            host.SendAction(NavKey::Select, 7, "select") && activated(inProgress, 0),
        "Home's first row stays first whatever order the rows arrive in", "");
  // Back from playing: the libraries refresh under focus, the first row last.
  fill(inProgress, {}, 2);
  probe.settle();
  fill(recent, {"r0", "r1", "r2"}, 2);
  probe.advance(200);
  fill(inProgress, {"p0", "p1"}, 3);
  probe.settle();
  check(host.SendAction(NavKey::Select, 7, "select") && activated(inProgress, 0),
        "and when the rows refresh under focus", "");

  // Where focus was comes back when Home opens again, once the lists have.
  host.SendAction(NavKey::Down, 4, "down");
  host.SendAction(NavKey::Right, 2, "right");
  probe.settle();
  host.CloseWindow(10000);
  probe.advance(600);
  host.DestroyWindow(10000);
  fill(inProgress, {}, 0);
  fill(recent, {}, 0);
  host.OpenWindow(10000, "Home");
  probe.advance(200);
  arrive(2);
  check(host.SendAction(NavKey::Select, 7, "select") && activated(recent, 1),
        "Home opens again on the row and item focus was on", "");

  // The section empties under focus and fills again.
  fill(inProgress, {}, 3);
  fill(recent, {}, 3);
  probe.settle();
  arrive(4);
  check(host.SendAction(NavKey::Select, 7, "select") && activated(recent, 1),
        "focus returns to the rows when an emptied section fills again", "");

  // Playback starts: a card shows what is playing, taking neither focus nor room.
  const auto play = [&](const char* name, const char* value)
  { backend.state.Set(name, value, probe.now()); };
  play("player.active", "true");
  play("player.hasvideo", "true");
  play("item.title", "Playing");
  play("playback.total", "7200000");
  play("playback.time", "60000");
  play("playback.rate", "1");
  probe.settle();
  check(host.SendAction(NavKey::Select, 7, "select") && activated(recent, 1),
        "playback starting leaves focus where it was", "");
  const int playingDraws = probe.countDraws(600);
  check(playingDraws <= 2, "while playing, Home draws only when the progress bar has grown",
        std::to_string(playingDraws) + " draws in 600 frames");
  const size_t builtins = backend.builtins.size();
  check(host.SendAction(NavKey::Up, 3, "up") && host.SendAction(NavKey::Up, 3, "up") &&
            host.SendAction(NavKey::Select, 7, "select") &&
            backend.builtins.size() == builtins + 1 &&
            backend.builtins.back().second == "ActivateWindow(fullscreenvideo)",
        "Up from the top row reaches it, and Select returns to playback", "");
  check(host.SendAction(NavKey::Down, 4, "down") && host.SendAction(NavKey::Down, 4, "down") &&
            host.SendAction(NavKey::Select, 7, "select") && activated(recent, 1),
        "Down returns to the rows", "");
  // Playback stops, and its state is as before it started.
  backend.state.state.player = {};
  backend.state.state.playback = {};
  backend.state.state.playingItem = {};
  backend.state.Touch(STATE_PLAYER | STATE_PLAYBACK_CLOCK | STATE_PLAYING_ITEM);
  probe.settle();
  check(probe.countDraws(100) == 0 && !host.IsAnimating(),
        "and Home is idle again once playback stops", "");

  check(host.SendAction(NavKey::Back, 92, "back") && host.SendAction(NavKey::Back, 92, "back") &&
            !host.SendAction(NavKey::Back, 92, "back"),
        "Back goes to the row's start, then the menu, then to Kodi", "");
  probe.settle();

  host.CloseWindow(10000);
  probe.countDraws(1);
  check(host.IsWindowBusy(10000), "Home is busy while it closes", "");
  probe.advance(600);
  check(!host.IsWindowBusy(10000), "and done after its transition", "");

  // Kept hidden, Home lets go of its rows 4 s later, a step at a time, each step 100 ms after
  // the last, none for 500 ms after a key, and draws no page for it. Its Timers run on the wall
  // clock, so frames come 16 ms apart, as from Kodi's main loop, and each part is judged against
  // the time that passed: a starved probe sleeps longer than it asks.
  using Clock = std::chrono::steady_clock;
  std::vector<Clock::time_point> pages;
  const auto frame = [&probe, &pages]
  {
    std::this_thread::sleep_for(std::chrono::milliseconds(16));
    if (probe.countDraws(1) > 0)
      pages.push_back(Clock::now());
  };
  const auto framesFor = [&frame](Clock::time_point start, std::chrono::milliseconds duration)
  {
    while (Clock::now() < start + duration)
      frame();
  };
  const auto lists = [&]
  { return backend.HandleOf(inProgress) >= 0 || backend.HandleOf(recent) >= 0; };
  const auto hidden = Clock::now();
  host.DestroyWindow(10000);
  framesFor(hidden, std::chrono::milliseconds(3800));
  const bool kept = backend.HandleOf(inProgress) >= 0 && backend.HandleOf(recent) >= 0;
  const auto keptMs = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - hidden);
  framesFor(Clock::now(), std::chrono::milliseconds(320));
  pages.clear();
  const auto key = Clock::now();
  host.KeyArrived(); // as for a key to another window
  framesFor(key, std::chrono::milliseconds(450));
  const size_t held = pages.size();
  const bool keptOver = lists();
  const auto stepping = Clock::now();
  const uint64_t synced = host.GetPresentInfo().syncedWithoutPage;
  pages.clear();
  while (lists() && Clock::now() < stepping + std::chrono::seconds(10))
    frame();
  const uint64_t syncedSteps = host.GetPresentInfo().syncedWithoutPage - synced;
  const auto steppedMs =
      std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - stepping);
  check((kept || keptMs.count() >= 4000) && !lists() && pages.empty() && syncedSteps > 0,
        "a hidden Home lets go of its lists after a while, a step at a time, with no page",
        std::string(kept ? "" : "let go after " + std::to_string(keptMs.count()) + " ms; ") +
            std::to_string(steppedMs.count()) + " ms, " + std::to_string(pages.size()) +
            " pages, " + std::to_string(syncedSteps) + " frames synced without one");
  check(keptOver && held == 0, "a key holds the steps for a while",
        std::to_string(held) + " pages in 450 ms after a key");
  host.OpenWindow(10000, "Home");
  probe.settle();
  check(backend.HandleOf(inProgress) >= 0 && backend.HandleOf(recent) >= 0,
        "and opens them again when shown", "");
  host.CloseWindow(10000);
  probe.advance(600);
  host.DestroyWindow(10000);
  backend.lists.erase(inProgress);
  backend.lists.erase(recent);
  probe.settle();
  host.SetDevicePixelRatio(1.0);
}


// Home's rows read again: those on screen or next to it, and the in-progress row, in the update
// they changed; the others an update each after, in the order they would come into view.
void RunHomeReads(SProbe& probe)
{
  CQtUiHost& host = probe.host;
  CNativeBackend& backend = probe.backend;
  const auto check = probe.check;
  const char* skin = std::getenv("QTUI_NATIVE_SKIN");
  if (!skin)
  {
    std::printf("SKIP Home's rows read again (QTUI_NATIVE_SKIN is not set)\n");
    return;
  }
  host.SetSkinDir(skin);

  // The movies section's rows (HomeData.js), with their height (Style.rowHeight).
  struct SRow
  {
    std::string path;
    std::string setting;
    int height;
  };
  const std::vector<SRow> rows{
      {"library://video/movies/", "movies_categories", 254},
      {"special://skin/playlists/inprogress_movies.xsp", "movies_inprogress", 396},
      {"special://skin/playlists/recent_unwatched_movies.xsp", "movies_recentlyadded", 396},
      {"special://skin/playlists/unwatched_movies.xsp", "movies_unwatched", 396},
      {"special://skin/playlists/random_movies.xsp", "movies_random", 396},
      {"videodb://movies/genres/", "movies_genres", 254},
      {"videodb://movies/sets/", "movies_sets", 396},
  };
  const int count = static_cast<int>(rows.size());
  constexpr int IN_PROGRESS = 1;
  constexpr int VIEW = 1080 - 588; // below Style.rowsTop
  const auto condition = [](const SRow& row)
  { return "Library.HasContent(movies) + !Skin.HasSetting(home_no_" + row.setting + "_widget)"; };
  for (const SRow& row : rows)
    probe.setBool(condition(row), true);
  backend.state.Set("library.hasMovies", "true", probe.now());

  uint32_t generation = 100;
  const auto changeAll = [&]
  {
    ++generation;
    for (const SRow& row : rows)
    {
      auto& list = backend.lists[row.path];
      list.items.clear();
      for (int i = 0; i < 3; ++i)
      {
        list.items.push_back(
            Item(row.setting + "-" + std::to_string(generation) + "-" + std::to_string(i)));
        list.items.back().mediaType = "movie";
      }
      list.generation = generation;
    }
    backend.listReads.clear();
  };
  // The rows read since asked last, by index, in index order; a row read twice comes twice.
  const auto taken = [&]
  {
    std::string read;
    for (int i = 0; i < count; ++i)
      read += std::string(static_cast<size_t>(std::ranges::count(backend.listReads, rows[i].path)),
                          static_cast<char>('0' + i));
    backend.listReads.clear();
    return read;
  };
  // What each of \p frames updates reads, joined by "|".
  const auto updates = [&](int frames)
  {
    std::string read;
    for (int frame = 0; frame < frames; ++frame)
    {
      probe.advance(16);
      read += (frame > 0 ? "|" : "") + taken();
    }
    return read;
  };
  // Whether \p row is in or next to the view with \p focus at its top.
  const auto near = [&](int focus, int row)
  {
    int last = focus;
    for (int bottom = 0; last < count; ++last)
    {
      bottom += rows[last].height;
      if (bottom >= VIEW)
        break;
    }
    return row >= focus - 1 && row <= last + 1;
  };
  const auto expected = [&](int focus, bool shown)
  {
    std::string read;
    std::vector<std::pair<int, int>> waiting;
    for (int i = 0; i < count; ++i)
    {
      if (shown && (i == IN_PROGRESS || near(focus, i)))
        read += static_cast<char>('0' + i);
      else
        waiting.emplace_back(i == IN_PROGRESS ? -1 : i >= focus ? i - focus : count + focus - i, i);
    }
    std::ranges::sort(waiting);
    for (const auto& [rank, i] : waiting)
      read += "|" + std::string(1, static_cast<char>('0' + i));
    return read;
  };
  const auto focused = [&]
  {
    host.SendAction(NavKey::Select, 7, "select");
    for (int i = 0; i < count && !backend.actions.empty(); ++i)
    {
      if (std::get<0>(backend.actions.back()) == rows[i].path)
        return i;
    }
    return -1;
  };
  const auto once = [](std::string read)
  {
    std::ranges::sort(read);
    return read == "0123456";
  };

  // Focus on a row that has the in-progress row above the view's neighbour.
  changeAll();
  const bool opened = host.OpenWindow(10000, "Home");
  probe.settle();
  host.SendAction(NavKey::Right, 2, "right");
  probe.settle();
  int focus = focused();
  for (int down = focus; down >= 0 && down < 3; ++down)
    host.SendAction(NavKey::Down, 4, "down");
  probe.settle();
  focus = focused();

  changeAll();
  const std::string wanted = expected(focus, true);
  std::string read = updates(static_cast<int>(std::ranges::count(wanted, '|')) + 2);
  probe.settle();
  std::string after = taken();
  check(opened && focus == 3 && read == wanted + "|" && after.empty(),
        "Home reads the rows on screen or next to it as they change, the others an update each",
        "focus " + std::to_string(focus) + ": " + read + " then " + after + ", wanted " +
            wanted);
  check(!near(focus, IN_PROGRESS) && read.substr(0, read.find('|')).find(static_cast<char>('0' + IN_PROGRESS)) !=
                                         std::string::npos,
        "and the in-progress row in the update it changed, wherever it is", read);

  // Down while rows wait: the row that comes next to the view is read in the key's update.
  changeAll();
  probe.advance(16);
  const std::string first = taken();
  host.SendAction(NavKey::Down, 4, "down");
  const std::string atKey = taken();
  std::string came;
  for (int i = 0; i < count; ++i)
  {
    if (i != IN_PROGRESS && near(focus + 1, i) && !near(focus, i))
      came += static_cast<char>('0' + i);
  }
  probe.settle();
  const std::string rest = taken();
  const int moved = focused();
  check(!came.empty() && atKey == came && once(first + atKey + rest) && moved == focus + 1,
        "a row that comes next to the view while it waits is read before it is drawn",
        "came " + came + ": " + first + " " + atKey + " " + rest);
  focus = moved;

  // Hidden, every row waits: one an update, the in-progress row first.
  host.CloseWindow(10000);
  probe.advance(600);
  host.DestroyWindow(10000);
  probe.settle();
  changeAll();
  read = updates(count + 1);
  host.OpenWindow(10000, "Home");
  probe.settle();
  after = taken();
  check(read == "|" + expected(focus, false).substr(1) && after.empty(),
        "a hidden Home reads one row an update, the in-progress row first, and none again as it shows",
        read + " then " + after + ", wanted |" + expected(focus, false).substr(1));

  // Focus as Run() left it: on the menu, with the recently added row remembered.
  for (; focus > 2; --focus)
    host.SendAction(NavKey::Up, 3, "up");
  probe.settle();
  for (int back = 0; back < 3 && host.SendAction(NavKey::Back, 92, "back"); ++back)
    probe.settle();
  host.CloseWindow(10000);
  probe.advance(600);
  host.DestroyWindow(10000);
  for (int i = 0; i < count; ++i)
  {
    // as Run() left them
    probe.setBool(condition(rows[i]), i == 1 || i == 2);
    backend.lists.erase(rows[i].path);
  }
  probe.settle();
}

void RunDialogs(SProbe& probe)
{
  CQtUiHost& host = probe.host;
  CNativeBackend& backend = probe.backend;
  const auto check = probe.check;
  const char* skin = std::getenv("QTUI_NATIVE_SKIN");
  if (!skin)
  {
    std::printf("SKIP the native dialogs (QTUI_NATIVE_SKIN is not set)\n");
    return;
  }
  host.SetSkinDir(skin);
  host.SetDevicePixelRatio(2.0);
  // Pixels in a scene rectangle (1920x1080 units) that pass \p test.
  auto count = [&probe](int x0, int y0, int x1, int y1, const std::function<bool(const SRgba&)>& test)
  {
    int n = 0;
    for (const SRgba& p : probe.region(2 * x0, 2 * y0, 2 * (x1 - x0), 2 * (y1 - y0)))
      n += test(p) ? 1 : 0;
    return n;
  };
  auto white = [](const SRgba& p) { return p.r > 200 && p.g > 200 && p.b > 200; };
  auto label = [](const std::string& text, bool focused = false)
  {
    return ControlState{.exists = true, .visible = true, .focused = focused, .type = "button",
                        .label = text};
  };

  // CGUIDialogOK: heading 1, text 9, OK 11
  probe.setControl(1, label("Heading of the dialog"));
  probe.setControl(9, label("The text Kodi gave the dialog, on a line of its own."));
  probe.setControl(11, label("OK", true));
  check(host.IsNativeWindow("DialogConfirm") && host.OpenWindow(12002, "DialogConfirm"),
        "the native OK dialog opens", host.GetError());
  probe.settle();
  const int withText = count(460, 250, 1460, 830, white);
  probe.setControl(9, label(""));
  probe.settle();
  const int withoutText = count(460, 250, 1460, 830, white);
  probe.setControl(1, label(""));
  probe.settle();
  const int withoutHeading = count(460, 250, 1460, 830, white);
  check(withText > withoutText && withoutText > withoutHeading && withoutHeading > 0,
        "the box dialog shows the heading and text Kodi gives its controls",
        std::to_string(withText) + " " + std::to_string(withoutText) + " " +
            std::to_string(withoutHeading) + " white pixels");
  check(host.SendAction(NavKey::Select, 7, "select") && !backend.clicks.empty() &&
            backend.clicks.back() == std::make_pair(12002, 11),
        "its button's click reaches Kodi", "");
  host.CloseWindow(12002);
  probe.advance(400);
  host.DestroyWindow(12002);
  for (const int id : {1, 9, 11})
    probe.setControl(id, {});

  // CGUIDialogSelect: heading 1, list 3, cancel 7, which Kodi focuses here
  CNativeBackend::List& rows = backend.lists["window://3"];
  for (const char* name : {"First", "Second", "Third"})
  {
    ItemData item;
    item.label = name;
    item.path = name;
    item.key = name;
    rows.items.push_back(item);
  }
  rows.generation = 1;
  probe.setControl(1, label("Choose"));
  probe.setControl(7, label("Cancel", true));
  check(host.IsNativeWindow("DialogSelect") && host.OpenWindow(12000, "DialogSelect"),
        "the native select dialog opens", host.GetError());
  probe.settle();
  // the list's right edge, where a chosen row has its mark (Style.dialog elsewhere): the
  // panel is 84 + 3 * 70 high, centred
  auto marked = [&]
  {
    return count(1200, 480, 1250, 684, [](const SRgba& p)
                 { return std::abs(p.r - 0x18) + std::abs(p.g - 0x22) + std::abs(p.b - 0x26) > 60; });
  };
  const int unmarked = marked();
  rows.items[1].isSelected = true;
  ++rows.generation;
  probe.settle();
  const int mark = marked();
  check(unmarked == 0 && mark > 200, "a row Kodi has selected carries its mark",
        std::to_string(unmarked) + " then " + std::to_string(mark) + " pixels");
  const size_t acted = backend.actions.size();
  check(host.SendAction(NavKey::Left, 1, "left") && host.SendAction(NavKey::Select, 7, "select") &&
            backend.actions.size() == acted + 1 &&
            backend.actions.back() == std::make_tuple(std::string("window://3"), 0, 7),
        "a row chosen is selected in Kodi's list", "");
  check(host.SendAction(NavKey::Right, 2, "right") && host.SendAction(NavKey::Select, 7, "select") &&
            !backend.clicks.empty() && backend.clicks.back() == std::make_pair(12000, 7),
        "and the cancel button's click reaches Kodi", "");
  host.CloseWindow(12000);
  probe.advance(400);
  host.DestroyWindow(12000);
  backend.lists.erase("window://3");
  for (const int id : {1, 7})
    probe.setControl(id, {});
  probe.settle();

  // CGUIDialogVideoInfo: its item in list 0, the cast in list 50, opened once the rest is made
  ItemData film = Item("A film");
  film.title = film.label;
  film.mediaType = "movie";
  backend.lists["window://0"].items = {film};
  backend.lists["window://0"].generation = 1;
  CNativeBackend::List& cast = backend.lists["window://50"];
  for (int i = 0; i < 12; ++i)
  {
    ItemData member = Item("Actor " + std::to_string(i));
    member.label2 = "Role";
    member.art = {{"thumb", member.path}};
    cast.items.push_back(member);
  }
  cast.generation = 1;
  check(host.IsNativeWindow("DialogVideoInfo") && host.OpenWindow(12003, "DialogVideoInfo"),
        "the native video info dialog opens", host.GetError());
  std::vector<int> made; // objects made per frame from the one that opens the cast
  {
    const CSlowObjects slow(std::chrono::microseconds(250));
    for (int i = 0; i < 60; ++i)
    {
      const int before = slow.Count();
      probe.advance(16);
      if (backend.HandleOf("window://50") >= 0)
        made.push_back(slow.Count() - before);
    }
  }
  std::string perFrame;
  int total = 0;
  int most = 0;
  for (const int n : made)
  {
    total += n;
    most = std::max(most, n);
    if (n > 0)
      perFrame += std::to_string(n) + " ";
  }
  check(total >= 44 && most <= 100,
        "the cast row is made over frames, a few objects a frame",
        perFrame + "objects a frame at 0.25 ms each");
  host.CloseWindow(12003);
  probe.advance(600);
  host.DestroyWindow(12003);
  backend.lists.erase("window://0");
  backend.lists.erase("window://50");
  probe.settle();

  // CGUIDialogFileBrowser: heading 411, list 450, OK 413, cancel 414
  CNativeBackend::List& files = backend.lists["window://450"];
  for (const char* name : {"Alpha", "Bravo", "Charlie", "Delta", "Echo", "Foxtrot"})
  {
    ItemData item;
    item.label = name;
    item.path = name;
    item.key = name;
    files.items.push_back(item);
  }
  files.generation = 1;
  probe.setControl(411, label("Browse for a folder"));
  probe.setControl(450, ControlState{.exists = true, .visible = true, .type = "list"});
  probe.setControl(413, label("OK"));
  probe.setControl(414, label("Cancel"));
  probe.setContainer(450, ContainerState{.exists = true, .itemCount = 6, .offset = 0, .cursor = 0});
  check(host.IsNativeWindow("FileBrowser") && host.OpenWindow(10126, "FileBrowser"),
        "the native file browser opens", host.GetError());
  probe.settle();
  // the row the lit one is, as Select gives it to Kodi's list
  const auto selected = [&]
  {
    host.SendAction(NavKey::Select, 7, "select");
    return backend.actions.empty() || std::get<0>(backend.actions.back()) != "window://450"
               ? -1
               : std::get<1>(backend.actions.back());
  };
  host.SendAction(NavKey::Down, 4, "down");
  probe.settle();
  const int moved = selected();
  host.SendAction(NavKey::Down, 4, "down");
  probe.settle();
  const size_t from = backend.controlActions.size();
  host.SendAction(NavKey::None, 0xFFFE, "", false, 0, "d");
  probe.settle();
  const bool handed = backend.controlActions.size() == from + 1 &&
                      backend.controlActions.back() == std::tuple{10126, 450, 0xFFFE} &&
                      backend.controlTexts.back() == "d";
  // Kodi's list jumps to Delta
  probe.setContainer(450, ContainerState{.exists = true, .itemCount = 6, .offset = 0, .cursor = 3});
  probe.settle();
  const int jumped = selected();
  check(moved == 1 && handed && jumped == 3,
        "a letter typed in the file browser is handed to Kodi's list, which the lit row follows",
        std::to_string(moved) + " " + std::to_string(handed) + " " + std::to_string(jumped));
  host.CloseWindow(10126);
  probe.advance(400);
  host.DestroyWindow(10126);
  backend.lists.erase("window://450");
  probe.setContainer(450, {});
  for (const int id : {411, 450, 413, 414})
    probe.setControl(id, {});
  probe.settle();

  // CGUIDialogPVRChannelsOSD: list 11
  CNativeBackend::List& channels = backend.lists["window://11"];
  for (const char* name : {"Atlas", "Harbour", "Kestrel", "Meridian", "Northfield", "Quarry"})
  {
    ItemData item;
    item.label = name;
    item.path = name;
    item.key = name;
    channels.items.push_back(item);
  }
  channels.generation = 1;
  probe.setControl(11, ControlState{.exists = true, .visible = true, .type = "fixedlist"});
  probe.setContainer(11, ContainerState{.exists = true, .itemCount = 6, .offset = 0, .cursor = 0});
  check(host.IsNativeWindow("DialogPVRChannelsOSD") &&
            host.OpenWindow(10608, "DialogPVRChannelsOSD"),
        "the native channels panel opens", host.GetError());
  probe.settle();
  const size_t typedFrom = backend.controlActions.size();
  host.SendAction(NavKey::None, 0xFFFE, "", false, 0, "k");
  probe.settle();
  const bool channelHanded = backend.controlActions.size() == typedFrom + 1 &&
                             backend.controlActions.back() == std::tuple{10608, 11, 0xFFFE} &&
                             backend.controlTexts.back() == "k";
  // Kodi's list jumps to Kestrel; the next move starts from it
  probe.setContainer(11, ContainerState{.exists = true, .itemCount = 6, .offset = 0, .cursor = 2});
  probe.settle();
  host.SendAction(NavKey::Down, 4, "down");
  probe.settle();
  const int movedFrom =
      backend.actions.empty() || std::get<0>(backend.actions.back()) != "window://11"
          ? -1
          : std::get<1>(backend.actions.back());
  check(channelHanded && movedFrom == 2,
        "a letter typed in the channels panel is handed to Kodi's list, which the panel follows",
        std::to_string(channelHanded) + " " + std::to_string(movedFrom));
  host.CloseWindow(10608);
  probe.advance(400);
  host.DestroyWindow(10608);
  backend.lists.erase("window://11");
  probe.setContainer(11, {});
  probe.setControl(11, {});
  probe.settle();
  host.SetDevicePixelRatio(1.0);
}

std::string VideoAreaSkin()
{
  char dirTemplate[] = "/tmp/qtui-video-XXXXXX";
  const std::string dir = mkdtemp(dirTemplate);
  mkdir((dir + "/native").c_str(), 0755);
  const std::string qml = VIDEO_QML;
  const auto variant = [&](const std::string& from, const std::string& to)
  { return std::string(qml).replace(qml.find(from), from.size(), to); };
  Write(dir + "/native/Video.qml", VIDEO_QML);
  Write(dir + "/native/VideoGone.qml",
        variant("keepAlive: true", "keepAlive: false").c_str());
  Write(dir + "/native/VideoMoves.qml", variant("moves: false", "moves: true").c_str());
  return dir;
}

void RunVideoArea(SProbe& probe)
{
  CQtUiHost& host = probe.host;
  CNativeBackend& backend = probe.backend;
  const auto check = probe.check;
  using Area = CNativeBackend::VideoArea;

  host.SetSkinDir(VideoAreaSkin());
  host.SetDevicePixelRatio(2.0);
  backend.state.Set("player.hasVideo", "true", probe.now());
  const uint64_t unscheduled = host.GetPresentInfo().unscheduled;
  // a native window's 1080 lines fill the output's
  const double scale = std::round(probe.height / 2.0) / 1080 * 2;
  const auto reports = [&](int windowId)
  {
    std::vector<Area> out;
    for (const Area& area : backend.VideoAreas())
    {
      if (area.windowId == windowId)
        out.push_back(area);
    }
    return out;
  };
  const auto at = [&](const Area& area, double x)
  {
    return std::abs(area.x - x * scale) < 0.01 && std::abs(area.y - 108 * scale) < 0.01 &&
           std::abs(area.width - 960 * scale) < 0.01 && std::abs(area.height - 540 * scale) < 0.01;
  };
  const auto none = [](const Area& area) { return area.width == 0 && area.height == 0; };
  const auto text = [](const std::vector<Area>& areas)
  {
    std::string out;
    for (const Area& area : areas)
    {
      char buf[80];
      std::snprintf(buf, sizeof(buf), " (%.1f,%.1f %.1fx%.1f)", area.x, area.y, area.width,
                    area.height);
      out += buf;
    }
    return std::to_string(areas.size()) + " given:" + out;
  };

  check(host.OpenWindow(600, "Video"), "a native window with a video area opens",
        host.GetError());
  probe.settle();
  std::vector<Area> given = reports(600);
  check(given.size() == 1 && at(given[0], 100),
        "a VideoArea is given to Kodi once, as a rectangle of output pixels", text(given));

  host.SendAction(NavKey::Right, 2, "right");
  const int spun = probe.countDraws(20);
  host.SendAction(NavKey::Right, 2, "right");
  probe.settle();
  given = reports(600);
  check(spun >= 10 && given.size() == 1,
        "pages drawn with the area where it was do not give it again",
        std::to_string(spun) + " pages; " + text(given));

  host.SendAction(NavKey::Left, 1, "left");
  const int drew = probe.countDraws(1);
  given = reports(600);
  check(drew == 1 && given.size() == 2 && at(given[1], 200),
        "a moved area is given to Kodi in the frame that draws it",
        std::to_string(drew) + " drawn; " + text(given));

  host.SendAction(NavKey::Down, 4, "down");
  probe.settle();
  given = reports(600);
  host.SendAction(NavKey::Down, 4, "down");
  probe.settle();
  check(given.size() == 2, "a second area in effect in a window is not given", text(given));

  backend.state.Set("player.hasVideo", "false", probe.now());
  probe.settle();
  given = reports(600);
  const bool inactive = given.size() == 3 && none(given[2]);
  backend.state.Set("player.hasVideo", "true", probe.now());
  probe.settle();
  given = reports(600);
  check(inactive && given.size() == 4 && at(given[3], 200),
        "an inactive area is taken back, and given again when active", text(given));

  host.SendAction(NavKey::Up, 3, "up");
  probe.settle();
  given = reports(600);
  const bool hidden = given.size() == 5 && none(given[4]);
  host.SendAction(NavKey::Up, 3, "up");
  probe.settle();
  given = reports(600);
  check(hidden && given.size() == 6 && at(given[5], 200),
        "an area whose parent is hidden is taken back, and given again when shown",
        text(given));

  host.CloseWindow(600);
  for (int i = 0; i < 10 && probe.countDraws(1) == 0; ++i)
    ;
  given = reports(600);
  const bool closing = given.size() == 7 && none(given[6]);
  probe.settle();
  host.DestroyWindow(600);
  probe.settle();
  given = reports(600);
  check(closing && given.size() == 7,
        "a closing window's area is taken back when its exit is first drawn", text(given));

  check(host.OpenWindow(600, "Video"), "the kept window opens again", host.GetError());
  probe.settle();
  given = reports(600);
  const bool reopened = given.size() == 8 && at(given[7], 200);
  host.DestroyWindow(600);
  probe.settle();
  given = reports(600);
  check(reopened && given.size() == 9 && none(given[8]),
        "a kept window's area is given when it opens again and taken back when it is kept",
        text(given));

  check(host.OpenWindow(601, "VideoGone"), "a window not kept alive opens", host.GetError());
  probe.settle();
  const size_t opened = reports(601).size();
  host.DestroyWindow(601);
  probe.settle();
  given = reports(601);
  check(opened == 1 && given.size() == 2 && none(given[1]),
        "a destroyed window's area is taken back", text(given));

  host.OpenWindow(600, "Video");
  host.OpenWindow(601, "VideoGone");
  probe.settle();
  const size_t before600 = reports(600).size();
  const size_t before601 = reports(601).size();
  host.DestroyAllWindows();
  probe.settle();
  const std::vector<Area> all600 = reports(600);
  const std::vector<Area> all601 = reports(601);
  check(all600.size() == before600 + 1 && none(all600.back()) &&
            all601.size() == before601 + 1 && none(all601.back()),
        "destroying all windows takes back each window's area",
        "600: " + text(all600) + "; 601: " + text(all601));

  check(host.GetPresentInfo().unscheduled == unscheduled,
        "no video area waits for Kodi: no call outside a rendezvous",
        std::to_string(host.GetPresentInfo().unscheduled - unscheduled));
  backend.state.Set("player.hasVideo", "false", probe.now());
  probe.settle();
  host.SetDevicePixelRatio(1.0);
}

void RunControls(SProbe& probe)
{
  CQtUiHost& host = probe.host;
  CNativeBackend& backend = probe.backend;
  const auto check = probe.check;
  using KODI::QTUI::ControlState;

  char dirTemplate[] = "/tmp/qtui-controls-XXXXXX";
  const std::string dir = mkdtemp(dirTemplate);
  mkdir((dir + "/native").c_str(), 0755);
  Write(dir + "/native/Controls.qml", CONTROLS_QML);
  host.SetSkinDir(dir);

  const auto control = [](const std::string& type, const std::string& label2 = "")
  {
    ControlState state;
    state.exists = true;
    state.visible = true;
    state.type = type;
    state.label2 = label2;
    return state;
  };
  probe.setControl(10, control("radiobutton"));
  probe.setControl(12, control("spincontrolex", "1"));
  probe.setControl(9, control("edit"));
  probe.setControl(26, control("button"));
  const uint64_t unscheduled = host.GetPresentInfo().unscheduled;
  // a native window's 1080 lines fill the output's
  const int scale = probe.height / 1080;
  const auto green = [&](int slot)
  { return Green(probe.pixel((slot * 60 + 20) * scale, 20 * scale)); };
  const auto acted = [&](size_t from)
  {
    std::string out;
    for (size_t i = from; i < backend.controlActions.size(); ++i)
    {
      const auto& [window, id, action] = backend.controlActions[i];
      out += " (" + std::to_string(window) + "," + std::to_string(id) + "," +
             std::to_string(action) + ")";
    }
    return out;
  };
  using Acted = std::vector<std::tuple<int, int, int>>;
  const auto since = [&](size_t from)
  { return Acted(backend.controlActions.begin() + from, backend.controlActions.end()); };

  check(host.OpenWindow(700, "Controls"), "a native window with controls opens",
        host.GetError());
  probe.settle();
  check(!green(0) && !green(1) && !green(2), "the controls' state shows as Kodi has it",
        Str(probe.pixel(20 * scale, 20 * scale)));

  size_t from = backend.controlActions.size();
  host.SendAction(NavKey::Select, 7, "select");
  probe.settle();
  check(since(from) == Acted{{700, 10, 7}} && green(0),
        "a radio button handed select is toggled, its selection read back", acted(from));

  from = backend.controlActions.size();
  host.SendAction(NavKey::Right, 2, "right");
  // so that Kodi can run a move inside the key that asked for it
  check(since(from) == Acted{{700, 12, 2}},
        "a control's action has reached Kodi's side when the key returns", acted(from));
  probe.settle();
  host.SendAction(NavKey::Right, 2, "right");
  probe.settle();
  const bool three = !green(1);
  host.SendAction(NavKey::Left, 1, "left");
  probe.settle();
  check(since(from) == Acted{{700, 12, 2}, {700, 12, 2}, {700, 12, 1}} && three && green(1),
        "a spin control handed right and left steps, its value read back", acted(from));

  from = backend.controlActions.size();
  host.SendAction(NavKey::Info, 11, "info");
  probe.settle();
  check(since(from) == Acted{{700, 9, 7}} && green(2),
        "an edit control handed select takes input, its text read back", acted(from));

  from = backend.controlActions.size();
  host.SendAction(NavKey::ContextMenu, 117, "contextmenu");
  probe.settle();
  check(since(from) == Acted{{700, 26, 7}}, "an action given by id reaches the control as it is",
        acted(from));

  from = backend.controlActions.size();
  host.SendAction(NavKey::None, 0xFFFE, "", false, 0, "d");
  probe.settle();
  check(since(from) == Acted{{700, 26, 0xFFFE}} && backend.controlTexts.back() == "d",
        "a typed character reaches the control with its text",
        acted(from) + " " + backend.controlTexts.back());

  ControlState disabled = control("radiobutton");
  disabled.selected = true;
  disabled.enabled = false;
  probe.setControl(10, disabled);
  probe.settle();
  from = backend.controlActions.size();
  host.SendAction(NavKey::Select, 7, "select");
  probe.settle();
  check(since(from).size() == 1 && green(0), "a disabled control is left as it is",
        acted(from));

  check(host.GetPresentInfo().unscheduled == unscheduled,
        "acting on a control waits for nothing from Kodi: no call outside a rendezvous",
        std::to_string(host.GetPresentInfo().unscheduled - unscheduled));

  host.DestroyWindow(700);
  probe.settle();
  for (int id : {10, 12, 9, 26})
    probe.setControl(id, {});
}

} // namespace NATIVE_PROBE

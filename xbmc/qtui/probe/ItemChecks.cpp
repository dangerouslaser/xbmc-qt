/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "ListRows.h"
#include "NativeChecks.h"
#include "QtUiHost.h"
#include "QtUiItem.h"
#include "QtUiModel.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <map>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <random>
#include <thread>
#include <sys/stat.h>

#include <QtCore/QPersistentModelIndex>
#include <QtCore/QString>
#include <QtCore/QtLogging>

using namespace KODI::QTUI;

namespace NATIVE_PROBE
{

namespace
{

const char* ITEMS_QML = R"QML(
import QtQuick
import Kodi

FocusScope {
    id: root
    property bool open
    property bool busy

    function log(name, value) { Kodi.execute("log " + name + "=" + value) }

    DirectoryModel {
        id: items
        path: "test://items"
        onModelReset: root.log("reset", 1)
        onRowsInserted: (parent, first, last) => root.log("inserted", first + "-" + last)
        onRowsRemoved: (parent, first, last) => root.log("removed", first + "-" + last)
        onRowsMoved: root.log("moved", 1)
        onDataChanged: (topLeft, bottomRight) => root.log("changed", topLeft.row + "-" + bottomRight.row)
    }

    ListView {
        id: list
        width: 600; height: 50
        orientation: ListView.Horizontal
        model: items
        focus: true
        highlightFollowsCurrentItem: false
        delegate: Item {
            required property int playCount
            required property string title
            width: 50; height: 50
        }
    }

    property var held: null
    readonly property string heldTitle: held ? held.title : ""
    onHeldTitleChanged: log("heldTitle", heldTitle)
    readonly property bool loaded: held ? held.detailsLoaded : false
    onLoadedChanged: if (loaded) log("details", [held.cast.length, held.cast[0].name,
                                                 held.cast[0].role, held.streams.video[0].width,
                                                 held.streams.audio[0].channels,
                                                 held.versions.join("+")].join("|"))
    readonly property string playing: [Kodi.player.item.title, Kodi.player.item.plot,
                                       Kodi.player.item.dbId, Kodi.player.item.key].join("|")
    onPlayingChanged: log("playing", playing)

    Connections {
        target: Kodi
        function onActionTriggered(action) {
            switch (action.name) {
            case "hold":
                root.held = items.itemAt(1)
                root.log("item", [root.held === items.itemAt(1), root.held.title, root.held.plot,
                                  root.held.genre, root.held.key,
                                  root.held.info("ListItem.Studio"),
                                  items.itemAt(-1) === null].join("|"))
                break
            case "details":
                root.held.loadDetails()
                break
            case "act":
                root.log("act", [items.act(0, "queue"), items.act(0, 251),
                                 items.act(0, "bogus")].join("|"))
                break
            case "delegate":
                root.log("delegate", list.itemAtIndex(0) ? list.itemAtIndex(0).playCount : -1)
                break
            default:
                return
            }
            action.accepted = true
        }
    }
}
)QML";

const char* LIBRARY_QML = R"QML(
import QtQuick
import Kodi

FocusScope {
    id: root
    property bool open
    property bool busy

    function log(name, value) { Kodi.execute("log " + name + "=" + value) }

    Component.onCompleted: log("kind", kodiNative ? "native" : "converted")

    MediaWindow {
        id: media
        onReadyChanged: root.log("ready", ready)
        onDirectoryChanged: root.log("directory", [path, label, content, art.fanart,
                                                   properties.showplot].join("|"))
        onViewChanged: root.log("view", [view.id, view.type, view.label, views.length].join("|"))
        onCurrentIndexChanged: root.log("current", currentIndex + ":" + current.title)
        onWindowSelected: root.log("windowSelected", currentIndex)
        onLoadingChanged: {
            root.log("loading", [loading, loadingPath, loadingNavigation].join("|"))
            root.log("loadingLevel", loadingLevel ? loadingLevel.path + "#" + loadingLevel.count : "")
        }
        onLevelChanged: root.log("level", level.path)
        onLettersChanged: root.log("letters", letters.map(l => l.letter + ":" + l.row).join(" "))
        onNavigating: navigation => root.log("navigating", [navigation, count, get(0).title].join("|"))
        onOptionsChanged: root.log("options", [sorts.join(","), sort, order, watched, filter].join("|"))
        onRearranging: root.log("rearranging", count + "|" + get(count - 1).title)
        onRearranged: root.log("rearranged", count + "|" + get(count - 1).title)
    }

    ImageAdmission {
        id: images
        limit: 2
    }
    Repeater {
        id: wanting
        model: 4
        delegate: Item {
            required property int index
            property bool admitted
            readonly property real priority: 4 - index
            readonly property string image: "poster" + index
        }
    }
    function admitted() {
        const list = []
        for (let i = 0; i < 4; ++i)
            list.push(wanting.itemAt(i).admitted)
        return list.join(",")
    }
    // Each level's rows, as a view of it sees them change.
    Repeater {
        id: levelViews
        model: media.levels
        delegate: Item {
            id: levelView
            required property var level
            Connections {
                target: levelView.level
                function onModelReset() { root.log("change", levelView.level.path + " reset") }
                function onRowsInserted(parent, first, last) {
                    root.log("change", levelView.level.path + " insert " + first + "-" + last)
                }
                function onRowsRemoved(parent, first, last) {
                    root.log("change", levelView.level.path + " remove " + first + "-" + last)
                }
                function onRowsMoved() { root.log("change", levelView.level.path + " move") }
                function onDataChanged(from, to) {
                    root.log("change", levelView.level.path + " data " + from.row + "-" + to.row)
                }
                function onLayoutChanged() { root.log("change", levelView.level.path + " layout") }
            }
            Component.onCompleted: root.log("levelView", "made")
            Component.onDestruction: root.log("levelView", "gone")
        }
    }
    function levels() {
        const list = []
        for (let i = 0; i < levelViews.count; ++i) {
            const level = levelViews.itemAt(i).level
            list.push(level.path + "@" + level.depth + (level.live ? "*" : "") + "#" + level.count
                      + ":" + level.currentIndex)
        }
        return list.join("|")
    }
    readonly property string currentTitle: media.current.title
    onCurrentTitleChanged: log("title", currentTitle)

    focus: true
    Keys.onPressed: event => {
        root.log("hold", Kodi.holdTime + "|" + event.isAutoRepeat)
        event.accepted = true
    }

    Connections {
        target: Kodi
        function onActionTriggered(action) {
            if (action.name === "select4")
                media.currentIndex = 4
            else if (action.name === "info")
                root.log("act", media.act(2, "info"))
            else if (action.name === "count")
                root.log("count", media.count + "|" + media.get(0).title)
            else if (action.name === "cancel")
                media.cancelLoad()
            else if (action.name === "sort1")
                media.setSort(1)
            else if (action.name === "order")
                media.toggleOrder()
            else if (action.name === "view500")
                media.setView(500)
            else if (action.name === "view999")
                media.setView(999)
            else if (action.name === "watched")
                media.nextWatched()
            else if (action.name === "filter")
                media.setFilter("ti")
            else if (action.name === "openfilter")
                media.openFilter()
            else if (action.name === "search")
                media.search()
            else if (action.name === "admit") {
                for (let i = 0; i < 4; ++i)
                    images.request(wanting.itemAt(i))
            } else if (action.name === "admitted")
                root.log("admitted", root.admitted() + "|" + images.waiting)
            else if (action.name === "levels")
                root.log("levels", root.levels())
            else if (action.name === "release3")
                images.release(wanting.itemAt(3))
            else if (action.name === "request3")
                images.request(wanting.itemAt(3))
            else if (action.id === 140 || action.id === 0xFFFE) {
                root.log("text", action.text + "|" + action.holdTime)
                media.sendAction(action.id, action.text)
            } else
                return
            action.accepted = true
        }
    }
}
)QML";

const char* KEPT_QML = R"QML(
import QtQuick
import Kodi

Item {
    property bool open
    property bool keepAlive: true
    onOpenChanged: Kodi.execute("log open=" + open + "|" + visible)
    Component.onCompleted: Kodi.execute("log created=1")
}
)QML";

// A window with something to draw, made in steps as a real one is.
const char* AHEAD_QML = R"QML(
import QtQuick
import Kodi

Item {
    property bool open
    anchors.fill: parent
    Component.onCompleted: Kodi.execute("log created=1")
    Rectangle {
        anchors.fill: parent
        color: "#203040"
        Column {
            Text { text: "Ahead"; color: "white"; font.pixelSize: 40 }
            Repeater {
                model: 40
                Row {
                    Repeater {
                        model: 10
                        Rectangle { width: 30; height: 20; color: "#405060" }
                    }
                }
            }
        }
    }
}
)QML";

const char* LIBRARY_CONVERTED_QML = R"QML(
import QtQuick
import Kodi

Item {
    property bool open
    Component.onCompleted: Kodi.execute("log kind=" + (kodiNative ? "native" : "converted"))
}
)QML";

// Views as Home's rows and sections: transitions on adds, removes and moves, scrolled by
// Glide, their models changed and their current item and scroll set between frames.
const char* VIEW_SCROLL_QML = R"QML(
import QtQuick
import Kodi
import "file://NATIVE_DIR"

Item {
    id: root
    property bool open
    property int seed: 11
    property int next: 0
    function rand(n) { seed = (seed * 1103515245 + 12345) % 2147483648; return Math.floor(seed / 65536) % n }

    ListModel { id: across }
    ListModel { id: down }
    Component.onCompleted: {
        for (let i = 0; i < 30; ++i) across.append({ key: next++ })
        for (let i = 0; i < 12; ++i) down.append({ key: next++ })
    }

    function change(model, view) {
        for (let k = 0, ops = 1 + rand(4); k < ops; ++k) {
            const n = model.count
            switch (rand(5)) {
            case 0: if (n > 2) { const at = rand(n); model.remove(at, Math.min(1 + rand(4), n - at)) } break
            case 1: { const at = rand(n + 1); for (let j = 0, c = 1 + rand(4); j < c; ++j) model.insert(at, { key: next++ }) } break
            case 2: if (n > 1) model.move(rand(n), rand(n), 1); break
            case 3: if (n > 0) view.currentIndex = rand(n); break
            case 4: if (n < 8) for (let j = 0; j < 10; ++j) model.append({ key: next++ }); break
            }
        }
    }

    Connections {
        target: Kodi
        function onActionTriggered(action) {
            if (action.name !== "change")
                return
            change(across, list)
            change(down, rows)
            glideAcross.instant = rand(3) > 0
            glideDown.instant = rand(3) > 0
            list.restoring = rand(2) > 0
            action.accepted = true
        }
    }

    ListView {
        id: list
        property bool restoring: true
        y: 60; width: 1200; height: 300
        orientation: ListView.Horizontal
        spacing: 20
        model: across
        reuseItems: true
        cacheBuffer: 440
        highlightRangeMode: ListView.NoHighlightRange
        highlightFollowsCurrentItem: false
        // a remembered item and scroll, given back as the list arrives
        onCountChanged: if (restoring && count > 0) Qt.callLater(restore)
        function restore() {
            if (count === 0)
                return
            currentIndex = root.rand(count)
            contentX = Math.max(originX, Math.min(root.rand(4000), originX + contentWidth - width))
            glideAcross.follow()
        }
        delegate: Rectangle { required property int key; width: 200; height: 300 }
        add: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 240 }
            NumberAnimation { property: "scale"; from: 0.85; to: 1; duration: 240; easing.type: Easing.OutBack }
        }
        remove: Transition {
            NumberAnimation { property: "opacity"; to: 0; duration: 160 }
            NumberAnimation { property: "scale"; to: 0.85; duration: 160 }
        }
        displaced: Transition {
            NumberAnimation { properties: "x"; duration: 240; easing.type: Easing.OutCubic }
            NumberAnimation { property: "opacity"; to: 1; duration: 160 }
            NumberAnimation { property: "scale"; to: 1; duration: 160 }
        }
    }
    Glide { id: glideAcross; view: list; after: 140; instant: true }

    ListView {
        id: rows
        y: 400; width: 800; height: 600
        model: down
        cacheBuffer: 1200
        interactive: false
        highlightRangeMode: ListView.NoHighlightRange
        highlightFollowsCurrentItem: false
        delegate: Rectangle {
            required property int key
            property real appear: 1
            width: 800; height: 180 + (key % 3) * 40; opacity: appear
        }
        add: Transition {
            NumberAnimation { property: "appear"; from: 0; to: 1; duration: 400 }
            NumberAnimation { property: "x"; from: 80; to: 0; duration: 400; easing.type: Easing.OutCubic }
        }
        remove: Transition { NumberAnimation { property: "appear"; to: 0; duration: 160 } }
        displaced: Transition {
            NumberAnimation { property: "y"; duration: 400; easing.type: Easing.OutCubic }
            NumberAnimation { property: "appear"; to: 1; duration: 160 }
            NumberAnimation { property: "x"; to: 0; duration: 160 }
        }
    }
    Glide { id: glideDown; view: rows; after: rows.height; instant: true }
}
)QML";

// A row of Home's, read again under focus: native/KeepPlace.qml puts focus and scroll back.
const char* KEEP_PLACE_QML = R"QML(
import QtQuick
import Kodi
import "file://NATIVE_DIR"

Item {
    id: root
    property bool open

    DirectoryModel { id: items; path: "test://keep" }

    ListView {
        id: list
        width: 1000; height: 100
        orientation: ListView.Horizontal
        spacing: 20
        model: items
        cacheBuffer: 240
        highlightRangeMode: ListView.NoHighlightRange
        highlightFollowsCurrentItem: false
        delegate: Item { width: 100; height: 100 }
        add: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 240 } }
        displaced: Transition { NumberAnimation { properties: "x"; duration: 240 } }
    }
    Glide { id: glide; view: list; after: 140; instant: true }
    KeepPlace { view: list; model: items; glide: glide; stride: 120 }

    Connections {
        target: Kodi
        function onActionTriggered(action) {
            if (action.name.startsWith("focus"))
                list.currentIndex = Number(action.name.slice(5))
            else if (action.name === "place")
                Kodi.execute("log place=" + list.currentIndex + "|"
                             + Math.round(list.contentX - list.originX) + "|"
                             + items.keyAt(list.currentIndex))
            else
                return
            action.accepted = true
        }
    }
}
)QML";

// Three lists read in their own order: w0 as it changes, w2 and then w1 in later updates.
const char* READ_ORDER_QML = R"QML(
import QtQuick
import Kodi

Item {
    id: root
    property bool open

    DirectoryModel { id: w0; path: "test://w0" }
    DirectoryModel { id: w1; path: "test://w1"; readOrder: 2 }
    DirectoryModel { id: w2; path: "test://w2"; readOrder: 1 }

    Connections {
        target: Kodi
        function onActionTriggered(action) {
            if (action.name === "now1")
                w1.readOrder = 0
            else if (action.name === "counts")
                Kodi.execute("log counts=" + w0.count + "|" + w1.count + "|" + w2.count)
            else
                return
            action.accepted = true
        }
    }
}
)QML";

std::vector<std::string> Logs(const CNativeBackend& backend, const std::string& name)
{
  std::vector<std::string> values;
  const std::string prefix = "log " + name + "=";
  for (const auto& [window, builtin] : backend.builtins)
    if (builtin.rfind(prefix, 0) == 0)
      values.push_back(builtin.substr(prefix.size()));
  return values;
}

std::string Join(const std::vector<std::string>& values)
{
  std::string joined;
  for (const std::string& v : values)
    joined += (joined.empty() ? "" : ",") + v;
  return "[" + joined + "]";
}

ItemData Row(int id)
{
  ItemData item;
  item.path = "test://row/" + std::to_string(id);
  item.key = item.path;
  item.label = std::to_string(id);
  return item;
}

class CTestModel : public CItemListModel
{
public:
  using CItemListModel::Attach;
};

//! What a model's signals did to its rows, and whether rows that stayed were followed.
struct SDiffResult
{
  bool order{false}; //!< the rows are the new list's, in its order
  bool followed{true}; //!< persistent indexes of rows that stayed point at them
  int moves{0};
  int resets{0};
  int layouts{0};
  int signals{0};
  int changed{0}; //!< dataChanged() signals
  std::vector<std::pair<int, int>> changedRows; //!< each dataChanged()'s first and last row
  QList<int> changedRoles; //!< the roles of every dataChanged()
  double ms{0};
};

SDiffResult ApplyDiff(CTestModel& model,
                      CNativeBackend::List& list,
                      const std::vector<ItemData>& next)
{
  SDiffResult result;
  // rows by key and occurrence of the key, as the model tells them apart
  const auto occurrences = [](const std::vector<std::string>& keys)
  {
    std::vector<std::string> out;
    std::map<std::string, int> seen;
    for (const std::string& key : keys)
      out.push_back(key + "#" + std::to_string(seen[key]++));
    return out;
  };
  std::vector<std::string> oldKeys;
  std::vector<QPersistentModelIndex> before;
  for (int row = 0; row < model.count(); ++row)
  {
    before.emplace_back(model.index(row));
    oldKeys.push_back(
        model.data(model.index(row), CItemListModel::KeyRole).toString().toStdString());
  }
  std::vector<std::string> newKeys;
  for (const ItemData& item : next)
    newKeys.push_back(item.key);
  const std::vector<std::string> oldIds = occurrences(oldKeys);
  const std::vector<std::string> newIds = occurrences(newKeys);

  QObject guard;
  QObject::connect(&model, &QAbstractItemModel::rowsMoved, &guard, [&result] {
    ++result.moves;
    ++result.signals;
  });
  QObject::connect(&model, &QAbstractItemModel::modelReset, &guard, [&result] {
    ++result.resets;
    ++result.signals;
  });
  QObject::connect(&model, &QAbstractItemModel::layoutChanged, &guard, [&result] {
    ++result.layouts;
    ++result.signals;
  });
  QObject::connect(&model, &QAbstractItemModel::rowsInserted, &guard, [&result] { ++result.signals; });
  QObject::connect(&model, &QAbstractItemModel::rowsRemoved, &guard, [&result] { ++result.signals; });
  QObject::connect(&model, &QAbstractItemModel::dataChanged, &guard,
                   [&result](const QModelIndex& first, const QModelIndex& last, const QList<int>& roles)
                   {
                     ++result.changed;
                     result.changedRows.emplace_back(first.row(), last.row());
                     result.changedRoles += roles;
                   });

  list.items = next;
  ++list.generation;
  const auto start = std::chrono::steady_clock::now();
  model.ApplyState({list.generation, false});
  result.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                  .count();

  result.order = model.count() == static_cast<int>(next.size());
  for (int row = 0; result.order && row < model.count(); ++row)
    result.order = model.data(model.index(row), CItemListModel::KeyRole).toString().toStdString() ==
                       next[row].key &&
                   model.data(model.index(row), Qt::DisplayRole).toString().toStdString() ==
                       next[row].label;
  if (result.resets == 0)
  {
    for (size_t i = 0; i < before.size(); ++i)
    {
      const auto at = std::find(newIds.begin(), newIds.end(), oldIds[i]);
      if (at != newIds.end() && before[i].row() != static_cast<int>(at - newIds.begin()))
        result.followed = false;
    }
  }
  return result;
}

void RunDiff(SProbe& probe)
{
  CNativeBackend& backend = probe.backend;
  const auto check = probe.check;
  std::mt19937 random(7);

  auto& list = backend.lists["test://diff"];
  const int handle = backend.OpenList(0, ListSpec{"test://diff"});
  CTestModel model;
  model.Attach(handle);

  // Small edits of a 300-row list, a few rows each: moves, inserts, removals, data, duplicates.
  std::vector<ItemData> rows;
  for (int i = 0; i < 300; ++i)
    rows.push_back(Row(i));
  ApplyDiff(model, list, rows);
  int nextId = 300;
  bool order = true;
  bool followed = true;
  int resets = 0;
  for (int round = 0; round < 200; ++round)
  {
    const int edits = 1 + static_cast<int>(random() % 6);
    for (int e = 0; e < edits; ++e)
    {
      const auto pick = [&] { return static_cast<int>(random() % rows.size()); };
      switch (random() % 5)
      {
        case 0:
        {
          const int from = pick();
          ItemData moved = rows[from];
          rows.erase(rows.begin() + from);
          rows.insert(rows.begin() + pick(), moved);
          break;
        }
        case 1:
          rows.insert(rows.begin() + pick(), Row(nextId++));
          break;
        case 2:
          if (rows.size() > 10)
            rows.erase(rows.begin() + pick());
          break;
        case 3:
          rows[pick()].label += "*";
          break;
        default:
          rows.insert(rows.begin() + pick(), rows[pick()]);
          break;
      }
    }
    const SDiffResult r = ApplyDiff(model, list, rows);
    order = order && r.order;
    followed = followed && r.followed;
    resets += r.resets;
  }
  check(order && followed && resets == 0,
        "small changes come as row operations that keep every row that stays followed",
        std::string(order ? "" : "order ") + (followed ? "" : "followed ") +
            std::to_string(resets) + " resets");

  // One row moved across a long list is one move.
  rows.clear();
  for (int i = 0; i < 10000; ++i)
    rows.push_back(Row(i));
  ApplyDiff(model, list, rows);
  std::rotate(rows.begin(), rows.end() - 1, rows.end());
  const SDiffResult one = ApplyDiff(model, list, rows);
  check(one.order && one.followed && one.moves == 1 && one.signals == 1,
        "a row moved across 10000 is one move",
        std::to_string(one.moves) + " moves, " + std::to_string(one.ms) + " ms");

  // A re-sort of a long list is one layout change, fast, that keeps every row followed.
  std::shuffle(rows.begin(), rows.end(), random);
  const SDiffResult shuffled = ApplyDiff(model, list, rows);
  std::reverse(rows.begin(), rows.end());
  const SDiffResult reversed = ApplyDiff(model, list, rows);
  check(shuffled.order && shuffled.followed && shuffled.layouts == 1 && shuffled.signals == 1 &&
            reversed.order && reversed.followed && reversed.layouts == 1 &&
            reversed.signals == 1 && shuffled.ms < 100 && reversed.ms < 100,
        "re-sorting 10000 rows is one layout change that keeps every row followed",
        std::to_string(shuffled.ms) + " ms shuffled, " + std::to_string(reversed.ms) +
            " ms reversed");

  // With rows gone as well it is one reset.
  std::shuffle(rows.begin(), rows.end(), random);
  rows.pop_back();
  const SDiffResult fewer = ApplyDiff(model, list, rows);
  check(fewer.order && fewer.resets == 1 && fewer.signals == 1,
        "re-sorting 10000 rows less one is one reset", std::to_string(fewer.ms) + " ms");

  // A widget row read again with every item another, as many (a random row): its rows change
  // in place. So with a few items kept, or kept out of order; one item more, or one entered in
  // front with the others after it, come as row operations.
  rows.clear();
  for (int i = 0; i < 15; ++i)
    rows.push_back(Row(20000 + i));
  ApplyDiff(model, list, rows);
  const QPersistentModelIndex fourth = model.index(3);
  for (int i = 0; i < 15; ++i)
    rows[i] = Row(20100 + i);
  const SDiffResult replaced = ApplyDiff(model, list, rows);
  const bool held = fourth.row() == 3;
  // three kept, one where it was, two elsewhere and swapped
  const ItemData stays = rows[3];
  const ItemData early = rows[5];
  const ItemData late = rows[12];
  for (int i = 0; i < 15; ++i)
    rows[i] = Row(20400 + i);
  rows[3] = stays;
  rows[1] = late;
  rows[9] = early;
  const SDiffResult kept = ApplyDiff(model, list, rows);
  const bool keptSilent = kept.changedRows == std::vector<std::pair<int, int>>{{0, 2}, {4, 14}};
  // the same, shuffled
  std::shuffle(rows.begin(), rows.end(), random);
  std::reverse(rows.begin(), rows.end());
  const SDiffResult reshuffled = ApplyDiff(model, list, rows);
  rows.insert(rows.begin(), Row(20500));
  rows.pop_back();
  const SDiffResult front = ApplyDiff(model, list, rows);
  for (int i = 0; i < 15; ++i)
    rows[i] = Row(20200 + i);
  rows.push_back(Row(20300));
  const SDiffResult more = ApplyDiff(model, list, rows);
  check(replaced.order && held && replaced.signals == 0 && replaced.changed == 1 && kept.order &&
            kept.signals == 0 && keptSilent && reshuffled.order && reshuffled.signals == 0 &&
            front.order && front.signals > 0 && front.changed == 0 && more.order &&
            more.signals > 0,
        "a row read again with most items another or out of order changes in place",
        std::to_string(replaced.signals) + "/" + std::to_string(kept.signals) + "/" +
            std::to_string(reshuffled.signals) + " row signals, " +
            std::to_string(front.signals) + " in front" + (held ? "" : ", row 3 moved") +
            (keptSilent ? "" : ", an item kept in its row was changed"));

  // An item's data changed: its row, with the roles that changed only.
  rows[6].playCount = 1;
  rows[6].resumePercent = 40;
  const SDiffResult played = ApplyDiff(model, list, rows);
  const QList<int> playedRoles{
      CItemListModel::FirstFieldRole + static_cast<int>(RowFieldNames().indexOf("playCount")),
      CItemListModel::FirstFieldRole + static_cast<int>(RowFieldNames().indexOf("resumePercent"))};
  check(played.signals == 0 && played.changedRows == std::vector<std::pair<int, int>>{{6, 6}} &&
            played.changedRoles == playedRoles,
        "an item's changed data is its row's changed roles", "");

  // A view asks about its rows at each signal, as it gets it: every row below count() answers
  // for its own item, or with nothing for one that is going, as the list grows, shrinks and
  // moves.
  int asks = 0;
  int wrong = 0;
  bool ordered = true;
  const auto askedAlong = [&](std::vector<int> ids)
  {
    std::vector<ItemData> next;
    for (int id : ids)
      next.push_back(Row(id));
    list.labels.clear();
    for (size_t i = 0; i < next.size(); ++i)
      list.labels[std::to_string(i) + ":ListItem.Path"] = next[i].path;
    const auto ask = [&]
    {
      for (int row = 0; row < model.count(); ++row)
      {
        ++asks;
        const QString key = model.keyAt(row);
        const bool going = std::none_of(next.begin(), next.end(), [&key](const ItemData& item)
                                        { return QString::fromStdString(item.key) == key; });
        const QString later = model.infoLater(row, QStringLiteral("ListItem.Path"));
        const QString now = model.info(row, QStringLiteral("ListItem.Path"));
        if (going ? !later.isEmpty() || !now.isEmpty() : later != key || now != key)
          ++wrong;
      }
    };
    QObject guard;
    QObject::connect(&model, &QAbstractItemModel::rowsInserted, &guard, ask);
    QObject::connect(&model, &QAbstractItemModel::rowsRemoved, &guard, ask);
    QObject::connect(&model, &QAbstractItemModel::rowsMoved, &guard, ask);
    QObject::connect(&model, &QAbstractItemModel::dataChanged, &guard, ask);
    QObject::connect(&model, &QAbstractItemModel::layoutChanged, &guard, ask);
    QObject::connect(&model, &QAbstractItemModel::modelReset, &guard, ask);
    ordered = ApplyDiff(model, list, next).order && ordered;
  };
  ApplyDiff(model, list, {});
  askedAlong({1, 2, 3});
  askedAlong({9, 1, 2, 3, 4});
  askedAlong({1, 3});
  askedAlong({1, 3, 5, 6, 7});
  askedAlong({7, 1, 6, 3, 5});
  askedAlong({8, 6, 1, 10});
  check(ordered && asks > 0 && wrong == 0,
        "a row asked about at each signal of a change answers for its own item",
        std::to_string(wrong) + " of " + std::to_string(asks) + " asks wrong");

  model.Attach(-1);
  backend.CloseList(handle);
}

void WriteFile(const std::string& path, const char* text)
{
  if (FILE* f = std::fopen(path.c_str(), "w"))
  {
    std::fputs(text, f);
    std::fclose(f);
  }
}

ItemData Title(int id)
{
  ItemData item;
  item.label = item.title = "Title" + std::to_string(id);
  item.mediaType = "movie";
  item.dbId = id;
  item.key = "db:movie:" + std::to_string(id);
  item.path = "videodb://movies/titles/" + std::to_string(id);
  return item;
}

// MediaWindow: a media window's directory, its selection both ways, and its item actions.
void RunMediaWindow(SProbe& probe, const std::string& dir)
{
  CQtUiHost& host = probe.host;
  CNativeBackend& backend = probe.backend;
  const auto check = probe.check;
  const auto frame = [&] { probe.countDraws(1); };
  constexpr int WINDOW = 710;

  WriteFile(dir + "/native/Library.qml", LIBRARY_QML);
  WriteFile(dir + "/Library.qml", LIBRARY_CONVERTED_QML);
  host.SetSkinDir(dir);

  backend.builtins.clear();
  const bool converted = host.OpenWindow(WINDOW, "Library", false);
  check(converted && Logs(backend, "kind") == std::vector<std::string>{"converted"},
        "OpenWindow() without native opens the converted QML of a window that has both",
        host.GetError() + Join(Logs(backend, "kind")));
  host.DestroyWindow(WINDOW);
  probe.settle();

  MediaWindowState& state = backend.mediaWindows[WINDOW];
  auto& rows = backend.lists["media://" + std::to_string(WINDOW)];
  backend.builtins.clear();
  const int opened = backend.opened;
  check(host.OpenWindow(WINDOW, "Library") && backend.opened == opened + 1,
        "a MediaWindow follows its window's media window", host.GetError());
  probe.settle();
  check(Logs(backend, "kind") == std::vector<std::string>{"native"} && Logs(backend, "ready").empty(),
        "it has no rows until the window gave its view items", Join(Logs(backend, "ready")));

  for (int i = 0; i < 6; ++i)
    rows.items.push_back(Title(i));
  rows.generation = 1;
  state.path = state.directory = "videodb://movies/titles/";
  state.label = "Movies";
  state.content = "movies";
  state.art = {{"fanart", "fanart.jpg"}};
  state.properties = {{"showplot", "true"}};
  state.selected = 2;
  state.selectSequence = 1;
  state.view = {54, "info", "InfoWall"};
  state.views = {{50, "list", "List"}, state.view};
  backend.builtins.clear();
  frame();
  check(Logs(backend, "ready") == std::vector<std::string>{"true"} &&
            Logs(backend, "directory") ==
                std::vector<std::string>{"videodb://movies/titles/|Movies|movies|fanart.jpg|true"} &&
            Logs(backend, "view") == std::vector<std::string>{"54|info|InfoWall|2"} &&
            Logs(backend, "current") == std::vector<std::string>{"2:Title2"} &&
            Logs(backend, "windowSelected") == std::vector<std::string>{"2"} &&
            Logs(backend, "title") == std::vector<std::string>{"Title2"},
        "the window's directory, views and selection arrive with its rows, in one frame",
        Join(Logs(backend, "directory")) + Join(Logs(backend, "view")) +
            Join(Logs(backend, "current")) + Join(Logs(backend, "title")));

  backend.builtins.clear();
  host.SendAction(NavKey::None, 1, "select4");
  frame();
  check(backend.mediaSelects == std::vector<std::pair<int, int>>{{WINDOW, 4}} &&
            Logs(backend, "current") == std::vector<std::string>{"4:Title4"} &&
            Logs(backend, "windowSelected").empty(),
        "setting currentIndex moves the window's selection", Join(Logs(backend, "current")));

  // A batch that carries the selection the window made before QML moved it changes nothing.
  backend.builtins.clear();
  state.label = "Films";
  frame();
  check(Logs(backend, "current").empty() && Logs(backend, "directory").size() == 1,
        "a selection the window made earlier does not undo QML's", Join(Logs(backend, "current")));

  backend.builtins.clear();
  state.selected = 1;
  state.selectSequence = 2;
  frame();
  check(Logs(backend, "current") == std::vector<std::string>{"1:Title1"} &&
            Logs(backend, "windowSelected") == std::vector<std::string>{"1"},
        "a selection the window makes moves currentIndex", Join(Logs(backend, "current")));

  // New rows (a re-sort): the selection the window makes with them is of the new rows.
  backend.builtins.clear();
  std::rotate(rows.items.begin() + 1, rows.items.begin() + 2, rows.items.end());
  ++rows.generation;
  state.selected = 5;
  ++state.selectSequence;
  frame();
  host.SendAction(NavKey::None, 1, "count");
  check(Logs(backend, "current") == std::vector<std::string>{"5:Title1"} &&
            Logs(backend, "title").empty() && Logs(backend, "count") ==
                std::vector<std::string>{"6|Title0"},
        "rows and selection change together: the current item stays the same",
        Join(Logs(backend, "current")) + Join(Logs(backend, "title")) +
            Join(Logs(backend, "count")));

  backend.builtins.clear();
  RowUpdate update{backend.HandleOf("media://" + std::to_string(WINDOW)), rows.generation, 5,
                   rows.items[5]};
  update.item.title = "Title1 (edit)";
  rows.items[5].title = update.item.title;
  backend.rowUpdates = {update};
  frame();
  check(Logs(backend, "title") == std::vector<std::string>{"Title1 (edit)"},
        "the current item follows its row changing in place", Join(Logs(backend, "title")));

  backend.actions.clear();
  backend.builtins.clear();
  host.SendAction(NavKey::None, 1, "info");
  check(Logs(backend, "act") == std::vector<std::string>{"true"} && backend.actions.size() == 1 &&
            std::get<0>(backend.actions[0]) == "media://" + std::to_string(WINDOW) &&
            std::get<1>(backend.actions[0]) == 2 && std::get<2>(backend.actions[0]) == 11,
        "act() asks the media window to act on its row", Join(Logs(backend, "act")));

  // Kodi fetches the next directory while the window is drawn: it says so, and only the
  // fetch can be acted on.
  backend.actions.clear();
  backend.builtins.clear();
  state.loading = true;
  state.loadingPath = "videodb://movies/genres/";
  state.loadingNavigation = Navigation::Down;
  frame();
  host.SendAction(NavKey::None, 1, "info");
  host.SendAction(NavKey::None, 140, "nextletter");
  check(Logs(backend, "loading") ==
                std::vector<std::string>{"true|videodb://movies/genres/|1"} &&
            Logs(backend, "act") == std::vector<std::string>{"false"} &&
            backend.actions.empty() && backend.mediaActions.empty(),
        "while the window loads, it says where to, and its rows are not acted on",
        Join(Logs(backend, "loading")) + Join(Logs(backend, "act")));
  host.SendAction(NavKey::None, 1, "cancel");
  check(backend.mediaCancels == std::vector<int>{WINDOW},
        "cancelLoad() asks the window to stop its fetch", "");

  // The next level arrives: navigating comes while the rows are still the old ones.
  backend.builtins.clear();
  state.loading = false;
  state.loadingPath.clear();
  state.loadingNavigation = Navigation::Jump;
  state.path = state.directory = "videodb://movies/genres/";
  state.navigation = Navigation::Down;
  ++state.navigationSequence;
  state.letters = {{"A", 0}, {"T", 1}};
  rows.items = {Title(10), Title(11)};
  ++rows.generation;
  state.selected = 1;
  ++state.selectSequence;
  frame();
  const auto at = [&](const std::string& entry)
  {
    for (size_t i = 0; i < backend.builtins.size(); ++i)
      if (backend.builtins[i].second == entry)
        return static_cast<int>(i);
    return -1;
  };
  check(Logs(backend, "navigating") == std::vector<std::string>{"1|6|Title0"} &&
            Logs(backend, "rearranging").empty() &&
            at("log navigating=1|6|Title0") < at("log current=1:Title11") &&
            Logs(backend, "loading") == std::vector<std::string>{"false||0"} &&
            Logs(backend, "letters") == std::vector<std::string>{"A:0 T:1"},
        "a new directory signals navigating, with its direction, before its rows replace the old",
        Join(Logs(backend, "navigating")) + Join(Logs(backend, "current")) +
            Join(Logs(backend, "letters")));

  backend.builtins.clear();
  state.selected = 0;
  ++state.selectSequence;
  frame();
  check(Logs(backend, "navigating").empty(), "a selection in the same directory is no navigation",
        Join(Logs(backend, "navigating")));

  backend.builtins.clear();
  host.SendAction(NavKey::None, 140, "nextletter");
  host.SendAction(NavKey::None, 0xFFFE, "unicode", false, 0, "t");
  check(backend.mediaActions ==
                std::vector<std::tuple<int, int, std::string>>{{WINDOW, 140, ""},
                                                               {WINDOW, 0xFFFE, "t"}} &&
            Logs(backend, "text") == std::vector<std::string>{"|0", "t|0"},
        "sendAction() hands a letter action and its typed text to the window",
        Join(Logs(backend, "text")));

  // The side menu's options: what the window says, and what QML asks of it.
  backend.builtins.clear();
  state.sorts = {{1, "Title"}, {2, "Year"}};
  state.sort = 0;
  state.order = SortDirection::Ascending;
  state.watched = "All videos";
  state.filter = "ti";
  frame();
  check(Logs(backend, "options") ==
            std::vector<std::string>{"Title,Year|0|ascending|All videos|ti"},
        "a MediaWindow has the window's sorts, order, watched mode and filter",
        Join(Logs(backend, "options")));

  backend.mediaCommands.clear();
  for (const char* name :
       {"sort1", "order", "view500", "view999", "watched", "filter", "openfilter", "search"})
    host.SendAction(NavKey::None, 1, name);
  using Command = std::tuple<int, MediaCommand, int, std::string>;
  check(backend.mediaCommands == std::vector<Command>{{WINDOW, MediaCommand::Sort, 1, ""},
                                                      {WINDOW, MediaCommand::Order, 0, ""},
                                                      {WINDOW, MediaCommand::Watched, 0, ""},
                                                      {WINDOW, MediaCommand::Filter, 0, "ti"},
                                                      {WINDOW, MediaCommand::OpenFilter, 0, ""},
                                                      {WINDOW, MediaCommand::Search, 0, ""}},
        "its options are the window's commands; a view it does not have is none",
        std::to_string(backend.mediaCommands.size()));
  backend.mediaCommands.clear();
  state.views.push_back({500, "icon", "Wall"});
  state.loading = true;
  frame();
  host.SendAction(NavKey::None, 1, "view500");
  host.SendAction(NavKey::None, 1, "sort1");
  state.loading = false;
  frame();
  host.SendAction(NavKey::None, 1, "view500");
  check(backend.mediaCommands == std::vector<Command>{{WINDOW, MediaCommand::View, 500, ""}},
        "no command is sent while the window loads", std::to_string(backend.mediaCommands.size()));

  // The rows change in place: rearranging comes with the old rows, rearranged with the new.
  backend.builtins.clear();
  rows.items.push_back(Title(12));
  ++rows.generation;
  frame();
  check(Logs(backend, "rearranging") == std::vector<std::string>{"2|Title11"} &&
            Logs(backend, "rearranged") == std::vector<std::string>{"3|Title12"} &&
            Logs(backend, "navigating").empty(),
        "rows changed in the same directory signal rearranging, then rearranged",
        Join(Logs(backend, "rearranging")) + Join(Logs(backend, "rearranged")));

  // The window shown again binds the same rows under a new generation: no rearranging, so the
  // wall's tiles are not pooled; another sort keeps rearranging even when the order is the same.
  backend.builtins.clear();
  ++rows.generation;
  frame();
  check(Logs(backend, "rearranging").empty() && Logs(backend, "rearranged").empty() &&
            Logs(backend, "change").empty() && Logs(backend, "navigating").empty(),
        "the same rows under a new generation are no rearranging",
        Join(Logs(backend, "rearranging")) + Join(Logs(backend, "change")));
  backend.builtins.clear();
  state.sort = 1;
  ++rows.generation;
  frame();
  check(Logs(backend, "rearranging") == std::vector<std::string>{"3|Title12"} &&
            Logs(backend, "rearranged") == std::vector<std::string>{"3|Title12"},
        "another sort with the rows in the same order still rearranges",
        Join(Logs(backend, "rearranging")) + Join(Logs(backend, "rearranged")));

  // Each directory has a level of its own: kept while Kodi's history can go back to it, its
  // rows a diff when it is live again; pooled, for a directory of its kind, once dropped.
  const auto levels = [&]
  {
    host.SendAction(NavKey::None, 1, "levels");
    const std::vector<std::string> logged = Logs(backend, "levels");
    return logged.empty() ? std::string() : logged.back();
  };
  const auto load = [&](const std::string& path, Navigation navigation)
  {
    state.loading = true;
    state.loadingPath = path;
    state.loadingNavigation = navigation;
    frame();
  };
  const auto arrive = [&](const std::string& path, std::vector<std::string> history,
                          std::vector<ItemData> items, Navigation navigation)
  {
    state.loading = false;
    state.loadingPath.clear();
    state.loadingNavigation = Navigation::Jump;
    state.path = state.directory = path;
    state.history = std::move(history);
    state.navigation = navigation;
    ++state.navigationSequence;
    rows.items = std::move(items);
    ++rows.generation;
    state.selected = 0;
    ++state.selectSequence;
    frame();
  };
  const std::string genres = "videodb://movies/genres/";
  const std::string genre1 = genres + "1/";
  const std::string genre2 = genres + "2/";
  const std::vector<ItemData> genre1Rows{Title(20), Title(21), Title(22), Title(23)};
  std::vector<ItemData> genresRows = rows.items;

  backend.builtins.clear();
  load(genre1, Navigation::Down);
  arrive(genre1, {genres}, genre1Rows, Navigation::Down);
  check(levels() == genre1 + "@1*#4:0|" + genres + "@0#3:0" &&
            Logs(backend, "change") ==
                std::vector<std::string>{"videodb://movies/titles/ remove 0-5",
                                         genre1 + " insert 0-3"} &&
            Logs(backend, "levelView").empty() &&
            Logs(backend, "level") == std::vector<std::string>{genre1},
        "going down, the parent's level keeps its rows; the next takes over a level pooled "
        "for its kind, its rows removed and the new inserted, its view kept",
        levels() + Join(Logs(backend, "change")) + Join(Logs(backend, "levelView")));

  backend.builtins.clear();
  load(genres, Navigation::Up);
  check(Logs(backend, "loadingLevel") == std::vector<std::string>{genres + "#3"},
        "going back, the level it goes to is there at once", Join(Logs(backend, "loadingLevel")));
  genresRows[1].playCount = 1;
  arrive(genres, {}, genresRows, Navigation::Up);
  check(levels() == genre1 + "@-1#4:0|" + genres + "@0*#3:0" &&
            Logs(backend, "change") == std::vector<std::string>{genres + " data 1-1"},
        "a kept level live again: an item watched meanwhile is its row's data changed",
        levels() + Join(Logs(backend, "change")));

  backend.builtins.clear();
  load(genre1, Navigation::Down);
  arrive(genre1, {genres}, genre1Rows, Navigation::Down);
  check(Logs(backend, "loadingLevel") == std::vector<std::string>{genre1 + "#4", ""} &&
            Logs(backend, "change").empty() && Logs(backend, "levelView").empty(),
        "the directory a pooled level has is there at once, and nothing changes when it comes",
        Join(Logs(backend, "loadingLevel")) + Join(Logs(backend, "change")));

  backend.builtins.clear();
  load(genres, Navigation::Up);
  genresRows.erase(genresRows.begin() + 1);
  arrive(genres, {}, genresRows, Navigation::Up);
  check(Logs(backend, "change") == std::vector<std::string>{genres + " remove 1-1"},
        "a kept level live again: an item gone meanwhile is its row removed",
        Join(Logs(backend, "change")));

  load(genre1, Navigation::Down);
  arrive(genre1, {genres}, genre1Rows, Navigation::Down);
  backend.builtins.clear();
  load(genres, Navigation::Up);
  genresRows.insert(genresRows.begin() + 1, Title(13));
  arrive(genres, {}, genresRows, Navigation::Up);
  check(Logs(backend, "change") == std::vector<std::string>{genres + " insert 1-1"},
        "a kept level live again: a refresh done meanwhile is its rows inserted, not a reset",
        Join(Logs(backend, "change")));

  backend.builtins.clear();
  load(genre2, Navigation::Down);
  arrive(genre2, {genres}, {Title(30), Title(31), Title(32)}, Navigation::Down);
  check(Logs(backend, "loadingLevel") == std::vector<std::string>{"", ""} &&
            Logs(backend, "change") ==
                std::vector<std::string>{genre1 + " remove 0-3", genre2 + " insert 0-2"} &&
            Logs(backend, "levelView").empty(),
        "another directory of a pooled level's kind: its rows removed and inserted, never a "
        "reset; the view stays",
        Join(Logs(backend, "loadingLevel")) + Join(Logs(backend, "change")));

  // A filter in the level: the same level, its rows changed.
  backend.builtins.clear();
  rows.items.pop_back();
  ++rows.generation;
  frame();
  check(Logs(backend, "change") == std::vector<std::string>{genre2 + " remove 2-2"} &&
            Logs(backend, "level").empty() && Logs(backend, "rearranging").size() == 1,
        "rows filtered or sorted are the same level's", Join(Logs(backend, "change")));

  // A jump elsewhere (a search, Home's widget): the levels its history has not are pooled;
  // past MediaWindow.POOLED, those live the longest ago go.
  backend.builtins.clear();
  const std::vector<std::string> shows{"", "videodb://", "videodb://tvshows/"};
  state.content = "tvshows";
  arrive("videodb://tvshows/titles/", shows, {Title(40)}, Navigation::Jump);
  check(levels() == genre2 + "@-1#2:0|" + genres + "@-1#3:0|videodb://tvshows/titles/@3*#1:0" &&
            Logs(backend, "levelView") == std::vector<std::string>{"made"},
        "levels Kodi's history drops are pooled", levels());
  backend.builtins.clear();
  load("videodb://tvshows/", Navigation::Up);
  check(Logs(backend, "loadingLevel") == std::vector<std::string>{""},
        "going back to a directory no level has (a jump in deep), none is there", "");
  state.content = "seasons";
  arrive("videodb://tvshows/", {"", "videodb://"}, {Title(41)}, Navigation::Up);
  state.content = "episodes";
  arrive("videodb://tvshows/titles/1/", {"", "videodb://"}, {Title(42)}, Navigation::Jump);
  check(Logs(backend, "levelView") == std::vector<std::string>{"made", "made", "gone"} &&
            levels() == genre2 + "@-1#2:0|videodb://tvshows/titles/@-1#1:0|"
                            "videodb://tvshows/@-1#1:0|videodb://tvshows/titles/1/@2*#1:0",
        "at most MediaWindow.POOLED levels are pooled", levels());
  state.content = "movies";
  state.history.clear();

  // ImageAdmission: a few a frame, by priority; an image admitted before at once.
  backend.builtins.clear();
  host.SendAction(NavKey::None, 1, "admit");
  host.SendAction(NavKey::None, 1, "admitted");
  frame();
  host.SendAction(NavKey::None, 1, "admitted");
  frame();
  host.SendAction(NavKey::None, 1, "admitted");
  host.SendAction(NavKey::None, 1, "release3");
  host.SendAction(NavKey::None, 1, "admitted");
  host.SendAction(NavKey::None, 1, "request3");
  host.SendAction(NavKey::None, 1, "admitted");
  check(Logs(backend, "admitted") ==
            std::vector<std::string>{"false,false,false,false|4", "false,false,true,true|2",
                                     "true,true,true,true|0", "true,true,true,false|0",
                                     "true,true,true,true|0"},
        "ImageAdmission admits up to limit items in flight, lowest priority first, and a known "
        "image at once",
        Join(Logs(backend, "admitted")));

  backend.builtins.clear();
  host.SendAction(NavKey::Down, 4, "down");
  host.SendAction(NavKey::Down, 4, "down", true, 700);
  host.SendAction(NavKey::None, 140, "nextletter", true, 300);
  check(Logs(backend, "hold") == std::vector<std::string>{"0|false", "700|true"} &&
            Logs(backend, "text") == std::vector<std::string>{"|300"},
        "Kodi.holdTime and ActionEvent.holdTime tell for how long a key is held",
        Join(Logs(backend, "hold")) + Join(Logs(backend, "text")));

  check(probe.countDraws(100) == 0, "the library window idles without drawing", "");
  const int closed = backend.closed;
  host.DestroyWindow(WINDOW);
  probe.settle();
  check(backend.closed == closed + 1, "the media window is let go with the window", "");

  // A root that asks to be kept is hidden when its window closes, and shown again when it
  // opens.
  constexpr int KEPT = 711;
  WriteFile(dir + "/native/Kept.qml", KEPT_QML);
  backend.builtins.clear();
  host.OpenWindow(KEPT, "Kept");
  probe.settle();
  host.DestroyWindow(KEPT);
  probe.settle();
  host.OpenWindow(KEPT, "Kept");
  probe.settle();
  check(Logs(backend, "created") == std::vector<std::string>{"1"} &&
            Logs(backend, "open") ==
                std::vector<std::string>{"true|true", "false|true", "true|true"},
        "a root with keepAlive is kept between its window's visits",
        Join(Logs(backend, "created")) + Join(Logs(backend, "open")));
  host.DestroyWindow(KEPT);
  probe.settle();
  backend.builtins.clear();
  host.SetSkinDir(dir);
  host.OpenWindow(KEPT, "Kept");
  probe.settle();
  check(Logs(backend, "created") == std::vector<std::string>{"1"},
        "a new skin directory lets kept roots go", Join(Logs(backend, "created")));
  host.DestroyWindow(KEPT);
  probe.settle();

  // A window made ahead while the scene rests is made hidden: it shows nothing until it opens.
  constexpr int AHEAD = 712;
  WriteFile(dir + "/native/Ahead.qml", AHEAD_QML);
  probe.settle();
  backend.builtins.clear();
  const bool preparing = host.PrepareWindow(AHEAD, "Ahead");
  int aheadPages = 0;
  // the component compiles on the loader's thread
  for (int i = 0; i < 400 && host.IsPreparing(); ++i)
  {
    aheadPages += probe.countDraws(1);
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  const bool prepared = !host.IsPreparing();
  aheadPages += probe.countDraws(30);
  host.OpenWindow(AHEAD, "Ahead");
  probe.settle();
  check(preparing && prepared && aheadPages == 0 &&
            Logs(backend, "created") == std::vector<std::string>{"1"},
        "a window made ahead draws no page until it opens",
        std::to_string(aheadPages) + " pages; " + Join(Logs(backend, "created")));
  host.DestroyWindow(AHEAD);
  probe.settle();
}

// A row read again keeps its place as guilib's container does: focus on its item if the item
// is still there, else on its position, and the row's first item where it was.
void RunKeepPlace(SProbe& probe, const std::string& dir)
{
  CQtUiHost& host = probe.host;
  CNativeBackend& backend = probe.backend;
  constexpr int WINDOW = 721;

  const char* skin = std::getenv("QTUI_NATIVE_SKIN");
  if (!skin)
  {
    std::printf("SKIP rows read again keep their place (QTUI_NATIVE_SKIN is not set)\n");
    return;
  }
  std::string qml = KEEP_PLACE_QML;
  qml.replace(qml.find("NATIVE_DIR"), 10, std::string(skin) + "/native");
  WriteFile(dir + "/native/KeepPlaceRow.qml", qml.c_str());
  host.SetSkinDir(dir);

  auto& list = backend.lists["test://keep"];
  const auto fill = [&](const std::vector<std::string>& names)
  {
    list.items.clear();
    for (const std::string& name : names)
    {
      ItemData item;
      item.label = name;
      item.path = "test://keep/" + name;
      item.key = item.path;
      list.items.push_back(item);
    }
    ++list.generation;
    probe.settle();
  };
  const auto place = [&]
  {
    backend.builtins.clear();
    host.SendAction(NavKey::None, 1, "place");
    const std::vector<std::string> logged = Logs(backend, "place");
    return logged.empty() ? std::string() : logged.back();
  };
  std::vector<std::string> names;
  for (int i = 0; i < 20; ++i)
    names.push_back("k" + std::to_string(i));

  fill({});
  const bool opened = host.OpenWindow(WINDOW, "KeepPlaceRow");
  probe.settle();
  fill(names);
  host.SendAction(NavKey::None, 1, "focus12");
  probe.settle();
  const std::string before = place();
  const size_t bar = before.find('|');
  const std::string edge = bar == std::string::npos ? "" : before.substr(bar, before.rfind('|') - bar);
  const auto at = [&](int index) { return std::to_string(index) + edge + "|test://keep/" + names[index]; };
  const bool focused = before == at(12);

  // Gone, items inserted in front: focus stays where it was, the row starts where it did.
  names.erase(names.begin() + 12);
  names.insert(names.begin(), {"n0", "n1"});
  fill(names);
  const std::string stayed = place();
  const bool stays = stayed == at(12);
  // Every item another, as many: the same.
  for (std::string& name : names)
    name = "m" + name;
  fill(names);
  const std::string replaced = place();
  const bool replacedStays = replaced == at(12);
  // Kept, one item more in front: focus goes with it, the row starts where it did.
  host.SendAction(NavKey::None, 1, "focus8");
  probe.settle();
  names.insert(names.begin(), "n2");
  fill(names);
  const std::string followed = place();
  const bool follows = followed == at(9);
  probe.check(opened && focused && follows && stays && replacedStays,
              "a row read again keeps focus on its item, else on its place, and its first item",
              before + " " + followed + " " + stayed + " " + replaced);
  host.DestroyWindow(WINDOW);
  probe.settle();
}

// A list with a read order above 0 is read in a later update, one list an update, lowest
// order first, once, with the newest state; set back to 0, at once.
void RunReadOrder(SProbe& probe, const std::string& dir)
{
  CQtUiHost& host = probe.host;
  CNativeBackend& backend = probe.backend;
  constexpr int WINDOW = 722;

  WriteFile(dir + "/native/ReadOrderLists.qml", READ_ORDER_QML);
  host.SetSkinDir(dir);
  const auto fill = [&](const std::string& path, int items)
  {
    auto& list = backend.lists[path];
    list.items.clear();
    for (int i = 0; i < items; ++i)
      list.items.push_back(Row(i));
    ++list.generation;
  };
  const auto counts = [&]
  {
    backend.builtins.clear();
    host.SendAction(NavKey::None, 1, "counts");
    const std::vector<std::string> logged = Logs(backend, "counts");
    return logged.empty() ? std::string() : logged.back();
  };
  const auto all = [&](int items)
  {
    for (const char* path : {"test://w0", "test://w1", "test://w2"})
      fill(path, items);
  };
  const auto reads = [&] { return Join(backend.listReads); };

  all(1);
  const bool opened = host.OpenWindow(WINDOW, "ReadOrderLists");
  probe.settle();
  const std::string first = counts();

  // Each list in turn, an update each.
  backend.listReads.clear();
  all(2);
  std::string steps;
  for (int frame = 0; frame < 4; ++frame)
  {
    probe.advance(16);
    steps += reads();
  }
  const bool inTurn =
      steps == "[test://w0][test://w0,test://w2][test://w0,test://w2,test://w1]"
               "[test://w0,test://w2,test://w1]";
  probe.check(opened && first == "1|1|1" && inTurn && counts() == "2|2|2",
              "lists that wait are read an update after another, lowest order first",
              first + " " + steps);

  // Changed again while waiting: read once, as it is now.
  backend.listReads.clear();
  all(3);
  probe.advance(16);
  fill("test://w1", 4);
  fill("test://w2", 5);
  probe.settle();
  const std::string once = reads();
  const std::string newest = counts();
  probe.check(once == "[test://w0,test://w2,test://w1]" && newest == "3|4|5",
              "a list changed again while it waits is read once, as it is now", once + " " + newest);

  // Back to order 0 while waiting: read at once, before the next update.
  backend.listReads.clear();
  all(6);
  probe.advance(16);
  host.SendAction(NavKey::None, 1, "now1");
  const std::string atOnce = reads();
  probe.settle();
  probe.check(atOnce == "[test://w0,test://w1]" && reads() == "[test://w0,test://w1,test://w2]" &&
                  counts() == "6|6|6",
              "a list that waits is read at once when its order goes back to 0", atOnce);

  host.DestroyWindow(WINDOW);
  probe.settle();
  for (const char* path : {"test://w0", "test://w1", "test://w2"})
    backend.lists.erase(path);
}

// MyVideoNav in a window of its own, with the means to find its hero and say what it shows.
const char* WALL_HERO_QML = R"QML(
import QtQuick
import Kodi

FocusScope {
    id: root
    property bool open
    property bool keepAlive: true
    property var kept: null

    Loader {
        id: wall
        anchors.fill: parent
        focus: true
        source: "MyVideoNav.qml"
        onLoaded: item.open = Qt.binding(() => root.open)
    }
    function find(item, has) {
        for (const child of item.children) {
            if (has(child))
                return child
            const found = find(child, has)
            if (found)
                return found
        }
        return null
    }
    function count(item, has) {
        let n = 0
        for (const child of item.children)
            n += (has(child) ? 1 : 0) + count(child, has)
        return n
    }
    function hero() {
        return wall.item ? find(wall.item, o => o.bare !== undefined && o.front !== undefined) : null
    }
    Connections {
        target: Kodi
        function onActionTriggered(action) {
            if (action.name === "keep") {
                root.kept = root.hero()
            } else if (action.name === "soon") {
                wall.item.keepFor = 300
            } else if (action.name === "hero") {
                const h = root.hero()
                const isPage = o => o.phase !== undefined && o.item
                const page = h ? root.find(h, o => isPage(o) && o.phase === 0) : null
                const pages = h ? root.count(h, o => isPage(o) && o.phase > -1 && o.phase < 1) : 0
                Kodi.execute("log hero=" + (h !== null && h === root.kept) + "|" + (h ? h.bare : "")
                             + "|" + (page ? page.item.title : "-") + "|" + pages)
            } else {
                return
            }
            action.accepted = true
        }
    }
}
)QML";

// The wall hidden under fullscreen video keeps its hero without its images; shown again, the
// hero has the focused item in the first frame, the same item or another, on one page.
void RunWallHero(SProbe& probe, const std::string& dir)
{
  CQtUiHost& host = probe.host;
  CNativeBackend& backend = probe.backend;
  constexpr int WINDOW = 10025;
  const char* skin = std::getenv("QTUI_NATIVE_SKIN");
  if (!skin)
  {
    std::printf("SKIP the wall's hero under video (QTUI_NATIVE_SKIN is not set)\n");
    return;
  }
  const std::string wallDir = dir + "/wall";
  std::filesystem::create_directories(wallDir);
  std::filesystem::copy(std::string(skin) + "/native", wallDir + "/native",
                        std::filesystem::copy_options::recursive |
                            std::filesystem::copy_options::overwrite_existing);
  WriteFile(wallDir + "/native/WallHero.qml", WALL_HERO_QML);
  host.SetSkinDir(wallDir);

  MediaWindowState& state = backend.mediaWindows[WINDOW];
  auto& rows = backend.lists["media://" + std::to_string(WINDOW)];
  const auto fill = [&](int first)
  {
    rows.items.clear();
    for (int i = 0; i < 6; ++i)
      rows.items.push_back(Title(first + i));
    ++rows.generation;
  };
  fill(0);
  state = {};
  state.path = state.directory = "videodb://movies/titles/";
  state.label = "Movies";
  state.content = "movies";
  state.selected = 0;
  state.selectSequence = 1;
  state.view = {54, "info", "InfoWall"};
  state.views = {state.view};
  const auto hero = [&]
  {
    backend.builtins.clear();
    host.SendAction(NavKey::None, 1, "hero");
    const std::vector<std::string> logged = Logs(backend, "hero");
    return logged.empty() ? std::string() : logged.back();
  };
  // Frames 16 ms apart on the wall clock, for the release steps' timers.
  const auto wait = [&](int ms)
  {
    for (int t = 0; t < ms; t += 16)
    {
      std::this_thread::sleep_for(std::chrono::milliseconds(16));
      probe.countDraws(1);
    }
  };
  // Hidden under video until the release steps are done (a few seconds); then what the hero
  // holds. An action holds the steps back for 500 ms, so it is read seldom.
  const auto underVideo = [&]
  {
    host.SendAction(NavKey::None, 1, "keep");
    host.DestroyWindow(WINDOW);
    backend.state.Set("windows.active", "12005", probe.now());
    std::string held;
    for (int t = 0; t < 12000 && held.find("|true|") == std::string::npos; t += 2000)
    {
      wait(2000);
      held = hero();
    }
    return held;
  };
  // Shown again, Kodi selecting its item anew: the hero in the first frame.
  const auto back = [&]
  {
    backend.state.Set("windows.active", std::to_string(WINDOW), probe.now());
    ++state.selectSequence;
    host.OpenWindow(WINDOW, "WallHero");
    probe.countDraws(1);
    const std::string first = hero();
    probe.settle();
    return first;
  };

  backend.state.Set("windows.active", std::to_string(WINDOW), probe.now());
  const bool opened = host.OpenWindow(WINDOW, "WallHero");
  probe.settle();
  host.SendAction(NavKey::None, 1, "keep");
  const std::string shown = hero();

  const std::string hidden = underVideo();
  rows.items[0].resumePercent = 40;
  ++rows.generation;
  const std::string same = back();
  probe.check(opened && shown == "true|false|Title0|1" && hidden == "true|true|Title0|1" &&
                  same == "true|false|Title0|1",
              "the wall under video keeps its hero without its images, and shown again has its "
              "item in the first frame",
              shown + " " + hidden + " " + same);

  // As on the box at the stop: Kodi selects the wall's item while the wall is still hidden,
  // and shows it after.
  underVideo();
  backend.state.Set("windows.active", std::to_string(WINDOW), probe.now());
  ++state.selectSequence;
  probe.settle();
  const std::string selectedHidden = hero();
  host.OpenWindow(WINDOW, "WallHero");
  probe.countDraws(1);
  const std::string shownAfter = hero();
  probe.settle();
  probe.check(selectedHidden.starts_with("true|false|Title0|") &&
                  shownAfter == "true|false|Title0|1",
              "the wall's item selected while it is hidden, then shown: the same hero, not bare, "
              "its item in the first frame",
              selectedHidden + " " + shownAfter);

  underVideo();
  fill(10);
  state.selected = 3;
  const std::string other = back();
  probe.check(other == "true|false|Title13|1",
              "and another item in the first frame when the focus moved meanwhile", other);

  // The video stopped into another window: the hero goes as the wall's other parts do.
  underVideo();
  host.SendAction(NavKey::None, 1, "soon");
  backend.state.Set("windows.active", "10000", probe.now());
  wait(1500);
  const std::string gone = hero();
  probe.check(gone == "false||-|0",
              "the wall left for another window after the video lets its hero go", gone);

  backend.mediaWindows.erase(WINDOW);
  backend.lists.erase("media://" + std::to_string(WINDOW));
  probe.settle();
}

} // namespace

// Views scrolled by native/Glide.qml survive their models changing under them.
void RunViewScroll(SProbe& probe, const std::string& dir)
{
  CQtUiHost& host = probe.host;
  constexpr int WINDOW = 720;
  constexpr int CHANGES = 6000;

  const char* skin = std::getenv("QTUI_NATIVE_SKIN");
  if (!skin)
  {
    std::printf("SKIP views scrolled by Glide (QTUI_NATIVE_SKIN is not set)\n");
    return;
  }
  std::string qml = VIEW_SCROLL_QML;
  qml.replace(qml.find("NATIVE_DIR"), 10, std::string(skin) + "/native");
  WriteFile(dir + "/native/ViewScroll.qml", qml.c_str());
  host.SetSkinDir(dir);

  // Qt warns of a view whose items it lost track of before it crashes on them.
  static int lost;
  static QtMessageHandler previous;
  lost = 0;
  previous = qInstallMessageHandler(
      [](QtMsgType type, const QMessageLogContext& context, const QString& message)
      {
        if (message.contains(QStringLiteral("prepareTransition")))
          ++lost;
        previous(type, context, message);
      });

  const bool opened = host.OpenWindow(WINDOW, "ViewScroll");
  probe.settle();
  std::mt19937 random(11);
  constexpr std::array<int64_t, 8> WAITS{0, 0, 0, 16, 16, 33, 100, 200};
  for (int i = 0; i < CHANGES && opened; ++i)
  {
    host.SendAction(NavKey::None, 1, "change");
    probe.advance(WAITS[random() % WAITS.size()]);
  }
  qInstallMessageHandler(previous);
  probe.check(opened && lost == 0,
              "views that Glide scrolls keep track of their items as their models change",
              opened ? std::to_string(lost) + " lost" : host.GetError());
  host.DestroyWindow(WINDOW);
  probe.settle();
}

// A directory listed again, as after playback, is the list the scene has when its keys are the
// same in the same order; then only its rows that differ are sent.
void RunChangedRows(SProbe& probe)
{
  const auto check = probe.check;
  const auto row = [](const ItemData& data) -> const ItemRow& { return data; };
  std::vector<ItemData> had;
  for (int i = 0; i < 5; ++i)
    had.push_back(Row(i));

  std::vector<ItemData> next = had;
  const auto same = ChangedRows(had, next, row);
  next[1].isPlaying = true;
  next[3].label += "*";
  const auto two = ChangedRows(had, next, row);
  check(same && same->empty() && two && *two == std::vector<size_t>{1, 3},
        "a list read again with the same keys sends the rows that differ, none if none do", "");

  std::vector<ItemData> moved = had;
  std::swap(moved[0], moved[4]);
  std::vector<ItemData> longer = had;
  longer.push_back(Row(5));
  std::vector<ItemData> other = had;
  other[2].key += "x";
  check(!ChangedRows(had, moved, row) && !ChangedRows(had, longer, row) &&
            !ChangedRows(had, other, row) && !ChangedRows(had, std::vector<ItemData>{}, row),
        "a list read again with other keys, in another order or of another length is a new list",
        "");

  // Library items listed again come without art until the thumb loader fills them.
  for (ItemData& item : had)
    item.art = {{"poster", "image://" + item.key + "/poster"}};
  const auto relisted = [&](const std::vector<ItemRow>& loaded, const std::vector<bool>& filled)
  {
    std::vector<ItemData> rows = had;
    for (size_t i = 0; i < rows.size(); ++i)
    {
      ItemData& item = rows[i];
      item.art = filled[i] ? loaded[i].art : ItemArt{};
      HoldArt(item, filled[i], &had[i]);
    }
    return ChangedRows(had, rows, row);
  };
  std::vector<ItemRow> loaded(had.begin(), had.end());
  const std::vector<bool> none(had.size(), false);
  const std::vector<bool> all(had.size(), true);
  const auto waiting = relisted(loaded, none);
  const auto unchanged = relisted(loaded, all);
  loaded[0].art = {{"poster", "image://other"}};
  loaded[2].art = {};
  const auto art = relisted(loaded, all);
  had[0].art = loaded[0].art;
  had[2].art = loaded[2].art;
  const auto after = relisted(loaded, all);
  check(waiting && waiting->empty() && unchanged && unchanged->empty() && art &&
            *art == std::vector<size_t>{0, 2} && after && after->empty(),
        "a library item listed again keeps its art until the loader fills it, then sends a "
        "changed or removed art once",
        "");

  ItemData added = Row(9);
  HoldArt(added, false, nullptr);
  ItemData kept = had[1];
  kept.art = {};
  HoldArt(kept, true, &had[1]);
  check(added.art.empty() && kept.art.empty(),
        "an item the loader has not filled with no row before, or filled with no art, has none",
        "");
}

void RunItems(SProbe& probe)
{
  CQtUiHost& host = probe.host;
  CNativeBackend& backend = probe.backend;
  CStateStore& store = backend.state;
  const auto check = probe.check;
  const auto frame = [&] { probe.countDraws(1); };

  RunDiff(probe);
  RunChangedRows(probe);

  char dirTemplate[] = "/tmp/qtui-items-XXXXXX";
  const std::string dir = mkdtemp(dirTemplate);
  mkdir((dir + "/native").c_str(), 0755);
  if (FILE* f = std::fopen((dir + "/native/Items.qml").c_str(), "w"))
  {
    std::fputs(ITEMS_QML, f);
    std::fclose(f);
  }
  host.SetSkinDir(dir);
  host.SetDevicePixelRatio(1.0);

  auto& list = backend.lists["test://items"];
  for (int i = 0; i < 4; ++i)
    list.items.push_back(Row(i));
  ItemData& movie = list.items[1];
  movie.title = "Movie";
  movie.mediaType = "movie";
  movie.dbId = 5;
  movie.key = "db:movie:5";
  movie.plot = "Plot";
  movie.genre = "Drama / Crime";
  list.labels["1:ListItem.Studio"] = "Studio";
  list.generation = 1;
  ItemDetails details;
  details.cast = {{"Actor", "Role", "thumb"}};
  details.video = {{"hevc", "", 0, 3840, 2160, 1.78f, "dolbyvision"}};
  details.audio = {{"truehd", "eng", 8}};
  details.versions = {"Theatrical", "Director's cut"};
  backend.details["db:movie:5"] = details;

  backend.builtins.clear();
  check(host.OpenWindow(700, "Items"), "the items window opens", host.GetError());
  probe.settle();
  host.SendAction(NavKey::None, 1, "hold");
  check(Logs(backend, "item") ==
            std::vector<std::string>{"true|Movie|Plot|Drama / Crime|db:movie:5|Studio|true"},
        "itemAt() gives the row's item with every field, the same object while it is held",
        Join(Logs(backend, "item")));

  // The held item follows its row by key wherever it goes, and changes once.
  backend.builtins.clear();
  ItemData moved = list.items[1];
  moved.title = "Movie (edit)";
  list.items.erase(list.items.begin() + 1);
  list.items.push_back(moved);
  ++list.generation;
  frame();
  check(Logs(backend, "heldTitle") == std::vector<std::string>{"Movie (edit)"} &&
            Logs(backend, "reset").empty() && Logs(backend, "moved").size() == 1,
        "a held item follows its row when the list changes",
        Join(Logs(backend, "heldTitle")) + Join(Logs(backend, "moved")));

  // A row that changes in place is one data change, for the rows of the list as fetched.
  backend.builtins.clear();
  RowUpdate update{backend.HandleOf("test://items"), list.generation, 0, list.items[0]};
  update.item.playCount = 3;
  RowUpdate stale = update;
  stale.generation = list.generation - 1;
  stale.item.playCount = 9;
  list.items[0].playCount = 3;
  backend.rowUpdates = {stale, update};
  frame();
  host.SendAction(NavKey::None, 1, "delegate");
  check(Logs(backend, "changed") == std::vector<std::string>{"0-0"} &&
            Logs(backend, "delegate") == std::vector<std::string>{"3"} &&
            Logs(backend, "inserted").empty() && Logs(backend, "reset").empty(),
        "a row changed in place is one data change; an update for an older fetch is dropped",
        Join(Logs(backend, "changed")) + Join(Logs(backend, "delegate")));

  backend.builtins.clear();
  update = {backend.HandleOf("test://items"), list.generation, 3, list.items[3]};
  update.item.title = "Movie (again)";
  list.items[3].title = "Movie (again)";
  backend.rowUpdates = {update};
  frame();
  check(Logs(backend, "heldTitle") == std::vector<std::string>{"Movie (again)"},
        "a held item follows its row changing in place", Join(Logs(backend, "heldTitle")));

  // Rows changed in one batch are applied at once.
  backend.builtins.clear();
  for (const int at : {3, 0, 1, 0})
  {
    RowUpdate changed{backend.HandleOf("test://items"), list.generation, at, list.items[at]};
    changed.item.playCount = 5 + at + static_cast<int>(backend.rowUpdates.size());
    list.items[at].playCount = changed.item.playCount;
    backend.rowUpdates.push_back(changed);
  }
  frame();
  host.SendAction(NavKey::None, 1, "delegate");
  check(Logs(backend, "changed") == std::vector<std::string>{"0-1", "3-3"} &&
            Logs(backend, "delegate") == std::vector<std::string>{"8"},
        "rows changed in one batch are one data change per run of adjacent rows, the last "
        "update of a row winning",
        Join(Logs(backend, "changed")) + Join(Logs(backend, "delegate")));

  // Details are asked for once and arrive with a later batch.
  backend.builtins.clear();
  host.SendAction(NavKey::None, 1, "details");
  host.SendAction(NavKey::None, 1, "details");
  frame();
  frame();
  check(Logs(backend, "details") ==
                std::vector<std::string>{"1|Actor|Role|3840|8|Theatrical+Director's cut"} &&
            backend.detailRequests == 1,
        "loadDetails() reads cast, streams and versions once, off the frame path",
        Join(Logs(backend, "details")) + " " + std::to_string(backend.detailRequests) +
            " requests");

  // Actions by name or id; unknown names do nothing.
  backend.builtins.clear();
  backend.actions.clear();
  host.SendAction(NavKey::None, 1, "act");
  check(Logs(backend, "act") == std::vector<std::string>{"true|true|false"} &&
            backend.actions.size() == 2 && std::get<2>(backend.actions[0]) == 34 &&
            std::get<2>(backend.actions[1]) == 251,
        "act() takes any action by its keymap name or id",
        Join(Logs(backend, "act")) + " " + std::to_string(backend.actions.size()) + " actions");

  // The playing item is a MediaItem of the same fields.
  backend.builtins.clear();
  store.Set("item.title", "Playing", probe.now());
  store.Set("item.plot", "Its plot", probe.now());
  store.Set("item.mediaType", "movie", probe.now());
  store.Set("item.dbId", "7", probe.now());
  frame();
  check(Logs(backend, "playing") == std::vector<std::string>{"Playing|Its plot|7|db:movie:7"},
        "Kodi.player.item has the field table's fields and key; bindings see it changed whole",
        Join(Logs(backend, "playing")));

  check(probe.countDraws(100) == 0, "the items window idles without drawing", "");
  host.DestroyWindow(700);
  probe.settle();

  RunMediaWindow(probe, dir);
  RunViewScroll(probe, dir);
  RunKeepPlace(probe, dir);
  RunReadOrder(probe, dir);
  RunWallHero(probe, dir);
}

} // namespace NATIVE_PROBE

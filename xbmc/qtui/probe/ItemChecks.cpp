/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "NativeChecks.h"
#include "QtUiHost.h"
#include "QtUiModel.h"

#include <algorithm>
#include <chrono>
#include <map>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <sys/stat.h>

#include <QtCore/QPersistentModelIndex>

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
  int signals{0};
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
  QObject::connect(&model, &QAbstractItemModel::rowsInserted, &guard, [&result] { ++result.signals; });
  QObject::connect(&model, &QAbstractItemModel::rowsRemoved, &guard, [&result] { ++result.signals; });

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

  // A re-sort of a long list is one reset, fast.
  std::shuffle(rows.begin(), rows.end(), random);
  const SDiffResult shuffled = ApplyDiff(model, list, rows);
  std::reverse(rows.begin(), rows.end());
  const SDiffResult reversed = ApplyDiff(model, list, rows);
  check(shuffled.order && shuffled.resets == 1 && shuffled.signals == 1 && reversed.order &&
            reversed.resets == 1 && shuffled.ms < 100 && reversed.ms < 100,
        "re-sorting 10000 rows is one reset",
        std::to_string(shuffled.ms) + " ms shuffled, " + std::to_string(reversed.ms) +
            " ms reversed");

  model.Attach(-1);
  backend.CloseList(handle);
}

} // namespace

void RunItems(SProbe& probe)
{
  CQtUiHost& host = probe.host;
  CNativeBackend& backend = probe.backend;
  CStateStore& store = backend.state;
  const auto check = probe.check;
  const auto frame = [&] { probe.countDraws(1); };

  RunDiff(probe);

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
}

} // namespace NATIVE_PROBE

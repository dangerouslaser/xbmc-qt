/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "NativeChecks.h"
#include "QtUiHost.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <sys/stat.h>
#include <utility>

using namespace KODI::QTUI;

namespace NATIVE_PROBE
{

namespace
{

const char* TV_QML = R"QML(
import QtQuick
import Kodi

FocusScope {
    id: root
    property bool open

    function log(name, value) { Kodi.execute("log " + name + "=" + value) }

    TvModel {
        id: tv
        onChannelsReset: root.log("reset", count)
    }

    ListView {
        id: list
        width: 400; height: 100
        highlightFollowsCurrentItem: false
        model: tv
        delegate: Item {
            id: row
            required property string number
            required property var programmes
            width: 400; height: 50
            Component.onCompleted: root.log("made", number)
            onProgrammesChanged: root.log("programmes", number + ":" + programmes.map(p => p.id + "/" + p.title).join(" "))
        }
    }

    Connections {
        target: Kodi
        function onActionTriggered(action) {
            switch (action.name) {
            case "report":
                root.log("report", [tv.ready, tv.count, tv.groupName, tv.playing,
                                    tv.groups.map(g => g.name + ":" + g.count).join(" "),
                                    list.currentIndex, list.contentY, tv.indexOfNumber("103")].join("|"))
                break
            case "scroll":
                list.currentIndex = 2
                list.contentY = 50
                break
            case "want":
                tv.want(0, 5, 1000, 5000)
                break
            case "fields":
                root.log("fields", [tv.programmeCount(1), tv.programmeAt(1, 3500), tv.programmeAt(1, 99999),
                                    tv.programmeIndex(1, 13), tv.programmeIndex(1, 99),
                                    tv.programmeId(1, 1), tv.programmeStart(1, 1), tv.programmeEnd(1, 1),
                                    tv.programmeTitle(1, 1), tv.programmePlayable(1, 1), tv.programmeTimer(1, 1),
                                    tv.programmeId(1, 9), "[" + tv.programmeTitle(1, 9) + "]",
                                    tv.programmeCount(2), tv.programmeCount(7)].join("|"))
                root.log("stamps", [tv.programmeStamp(1, 0), tv.programmeStamp(1, 1)].join("|"))
                break
            case "group":
                tv.group = 2
                break
            case "select":
                tv.act(1, 12, "select")
                tv.act(0, 0, "menu")
                break
            }
        }
    }
}
)QML";

// The real guide in a window made ahead's order: made hidden without a width, filled, given its
// width while still hidden ("size"), then shown ("show").
const char* GUIDE_AHEAD_QML = R"QML(
import QtQuick
import Kodi

FocusScope {
    id: root
    property bool open
    Item {
        id: holder
        visible: false
        width: 0
        height: 1080
        Loader {
            id: guide
            width: holder.width
            height: holder.height
            focus: true
            source: "MyPVRGuide.qml"
        }
    }
    Connections {
        target: Kodi
        function onActionTriggered(action) {
            if (action.name === "size") {
                holder.width = root.width
            } else if (action.name === "show") {
                holder.visible = true
                guide.item.open = true
            }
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
  return joined;
}

TvChannel Channel(int64_t key, const char* number)
{
  TvChannel channel;
  channel.key = key;
  channel.number = number;
  channel.name = std::string("Channel ") + number;
  return channel;
}

TvProgramme Programme(unsigned int id, int64_t start, int64_t end, const char* title)
{
  TvProgramme programme;
  programme.id = id;
  programme.start = start;
  programme.end = end;
  programme.title = title;
  return programme;
}

} // namespace

void RunTv(SProbe& probe)
{
  CQtUiHost& host = probe.host;
  CNativeBackend& backend = probe.backend;
  const auto check = probe.check;
  const auto frame = [&] { probe.countDraws(1); };
  const auto report = [&]
  {
    backend.builtins.clear();
    host.SendAction(NavKey::None, 1, "report");
    const std::vector<std::string> logs = Logs(backend, "report");
    return logs.empty() ? std::string() : logs.back();
  };

  char dirTemplate[] = "/tmp/qtui-tv-XXXXXX";
  const std::string dir = mkdtemp(dirTemplate);
  mkdir((dir + "/native").c_str(), 0755);
  if (FILE* f = std::fopen((dir + "/native/Tv.qml").c_str(), "w"))
  {
    std::fputs(TV_QML, f);
    std::fclose(f);
  }
  host.SetSkinDir(dir);
  host.SetDevicePixelRatio(1.0);

  // keys as Kodi's: client and unique id
  const int64_t a = (7LL << 32) | 1, b = (7LL << 32) | 2, c = (7LL << 32) | 3;
  backend.tv.groups = {{1, "All", 3}, {2, "News", 2}};
  backend.tv.group = 1;
  backend.tv.channels = {Channel(a, "101"), Channel(b, "102"), Channel(c, "103")};
  backend.tv.playing = b;
  backend.programmes[a] = {Programme(1, 0, 2000, "A1"), Programme(2, 2000, 6000, "A2"),
                           Programme(3, 6000, 9000, "A3")};
  backend.programmes[b] = {Programme(11, 500, 3000, "B1"), Programme(12, 3000, 4000, "B2")};

  backend.builtins.clear();
  check(host.OpenWindow(800, "Tv"), "the TV window opens", host.GetError());
  probe.settle();
  check(backend.tvOpened == 1 && report() == "true|3|All|1|All:3 News:2|-1|0|2",
        "TvModel has the group's channels, the groups and the playing channel's row",
        std::to_string(backend.tvOpened) + " opened; " + report());

  // The guide: only the channels and the time asked for, each row's when it arrives.
  backend.builtins.clear();
  host.SendAction(NavKey::None, 1, "want");
  frame();
  const auto& want = backend.tvWants.back();
  check(want.channels == std::vector<int64_t>{a, b, c} && want.from == 1000 && want.to == 5000,
        "want() asks for the rows' channels, clamped to the rows there are, and the time", {});
  check(Logs(backend, "programmes") == std::vector<std::string>{"101:1/A1 2/A2", "102:11/B1 12/B2"},
        "each row gets its channel's programmes in that time",
        Join(Logs(backend, "programmes")));

  const auto fields = [&]
  {
    backend.builtins.clear();
    host.SendAction(NavKey::None, 1, "fields");
    const std::vector<std::string> f = Logs(backend, "fields"), s = Logs(backend, "stamps");
    return std::pair{f.empty() ? std::string() : f.back(), s.empty() ? std::string() : s.back()};
  };
  const auto [fieldsBefore, stampsBefore] = fields();
  check(fieldsBefore == "2|1|2|-1|-1|12|3000|4000|B2|false|false|0|[]|0|0",
        "a row's programmes read one field at a time, as the role has them", fieldsBefore);

  // An update of the guide changes that row's programmes in place: no row is made again, and
  // the view keeps its focus and scroll.
  host.SendAction(NavKey::None, 1, "scroll");
  frame();
  const std::string before = report();
  backend.builtins.clear();
  backend.programmes[b][1].title = "B2 (moved)";
  backend.programmes[b].push_back(Programme(13, 4000, 5000, "B3"));
  frame();
  check(Logs(backend, "programmes") == std::vector<std::string>{"102:11/B1 12/B2 (moved) 13/B3"} &&
            Logs(backend, "made").empty() && Logs(backend, "reset").empty(),
        "a guide update changes the row's programmes in place",
        Join(Logs(backend, "programmes")) + " made " + Join(Logs(backend, "made")));
  check(report() == before, "a guide update keeps the view's focus and scroll", report());
  const auto [fieldsAfter, stampsAfter] = fields();
  const auto stamp = [](const std::string& stamps, bool second)
  { return second ? stamps.substr(stamps.find('|') + 1) : stamps.substr(0, stamps.find('|')); };
  check(fieldsAfter == "3|1|3|2|-1|12|3000|4000|B2 (moved)|false|false|0|[]|0|0" &&
            stamp(stampsAfter, false) == stamp(stampsBefore, false) &&
            stamp(stampsAfter, true) != stamp(stampsBefore, true),
        "after a guide update the fields are the new ones, and only a changed programme's stamp changes",
        fieldsAfter + " stamps " + stampsBefore + " -> " + stampsAfter);

  // A channel's own change (now recording) is a change of its row, not a reset.
  backend.builtins.clear();
  backend.tv.channels[2].recording = true;
  frame();
  check(Logs(backend, "reset").empty() && Logs(backend, "made").empty(),
        "a channel's change is not a reset", Join(Logs(backend, "reset")));

  // Another group: Kodi is asked, and its channels arrive as a reset.
  backend.builtins.clear();
  host.SendAction(NavKey::None, 1, "group");
  frame();
  check(backend.tvGroups == std::vector<int>{2}, "setting group asks Kodi for it", {});
  backend.tv.group = 2;
  backend.tv.channels = {Channel(c, "103"), Channel(b, "102")};
  frame();
  const std::string resets = Join(Logs(backend, "reset"));
  check(resets == "2" && report().starts_with("true|2|News|1|"),
        "the group's channels arrive as a reset, the playing channel found in them",
        resets + " " + report());

  host.SendAction(NavKey::None, 1, "select");
  frame();
  check(backend.tvActions.size() == 2 &&
            backend.tvActions[0] == std::tuple{b, 12u, TvAction::Select} &&
            backend.tvActions[1] == std::tuple{c, 0u, TvAction::ContextMenu},
        "act() gives Kodi the row's channel, the programme and the action", {});

  host.CloseWindow(800);
  host.DestroyWindow(800);
  probe.countDraws(2);
  check(backend.tvClosed == 1, "closing the window closes the TV model", {});

  // The guide made ahead, as Kodi makes kept windows while idle: its first rows can be made and
  // filled over frames, hidden and before the window has its size, and still show their titles
  // once it is placed and shown.
  const char* skin = std::getenv("QTUI_NATIVE_SKIN");
  if (!skin)
  {
    std::printf("SKIP the native guide (QTUI_NATIVE_SKIN is not set)\n");
    return;
  }
  const std::string guideDir = dir + "/guide";
  std::filesystem::create_directories(guideDir);
  std::filesystem::copy(std::string(skin) + "/native", guideDir + "/native",
                        std::filesystem::copy_options::recursive);
  if (FILE* f = std::fopen((guideDir + "/native/GuideAhead.qml").c_str(), "w"))
  {
    std::fputs(GUIDE_AHEAD_QML, f);
    std::fclose(f);
  }
  host.SetSkinDir(guideDir);
  const int64_t slot = 30 * 60000;
  const int64_t first = probe.now() / slot * slot - 2 * slot;
  backend.tv.groups = {{1, "All", 12}};
  backend.tv.group = 1;
  backend.tv.channels.clear();
  backend.tv.playing = 0;
  for (int i = 0; i < 12; ++i)
  {
    const int64_t key = (7LL << 32) | (100 + i);
    const std::string number = std::to_string(101 + i);
    backend.tv.channels.push_back(Channel(key, number.c_str()));
    auto& programmes = backend.programmes[key];
    programmes.clear();
    for (int k = 0; k < 12; ++k)
      programmes.push_back(Programme(1000 * (i + 1) + k, first + k * slot, first + (k + 1) * slot,
                                     "Programme"));
  }
  check(host.OpenWindow(10702, "GuideAhead"), "the guide opens unsized", host.GetError());
  probe.advance(1500);
  host.SendAction(NavKey::None, 1, "size");
  probe.advance(1000);
  host.SendAction(NavKey::None, 1, "show");
  probe.advance(1000);
  probe.settle();
  // the second row (the first has the focus): light title text on its dark cells
  const double s = probe.height / 1080.0;
  int light = 0;
  for (const SRgba& p : probe.region(static_cast<int>(460 * s), static_cast<int>(495 * s),
                                     static_cast<int>(1300 * s), static_cast<int>(30 * s)))
    if (p.r > 180 && p.g > 180 && p.b > 180)
      ++light;
  check(light > 100, "a guide filled hidden before it has its size shows its titles once shown",
        std::to_string(light) + " light pixels in the second row's titles");
  host.CloseWindow(10702);
  probe.advance(600);
  host.DestroyWindow(10702);
}

} // namespace NATIVE_PROBE

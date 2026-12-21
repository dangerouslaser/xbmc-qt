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
            required property int guide
            width: 400; height: 50
            Component.onCompleted: root.log("made", number)
            onGuideChanged: root.log("guide", number + ":" + guide)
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
            case "navigate":
                tv.act(1, 12, "guidemenu")
                tv.act(1, 12, "pickdate")
                break
            }
        }
    }
    Connections {
        target: tv
        function onGuideRangeChanged() { root.log("range", tv.guideStart + "-" + tv.guideEnd) }
        function onNavigate() { root.log("navigate", 1) }
        function onDatePicked(time) { root.log("picked", time) }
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
                Kodi.execute("log nowShown=" + (guide.item.now === Kodi.clock.now.getTime()))
                guide.item.open = true
            } else if (action.name === "hide") {
                guide.item.open = false
                holder.visible = false
            } else if (action.name === "now") {
                Kodi.execute("log nowHidden=" + (guide.item.now === Kodi.clock.now.getTime()))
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
  check(Logs(backend, "guide") == std::vector<std::string>{"101:1", "102:1", "103:1"},
        "a row without programmes in that time is answered too", Join(Logs(backend, "guide")));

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

  // The guide's menu and date input: Kodi's answers come back as signals, once each.
  backend.builtins.clear();
  host.SendAction(NavKey::None, 1, "navigate");
  frame();
  check(backend.tvActions.size() == 4 &&
            backend.tvActions[2] == std::tuple{b, 12u, TvAction::GuideMenu} &&
            backend.tvActions[3] == std::tuple{b, 12u, TvAction::PickDate},
        "act() asks Kodi for the guide's menu and its date input", {});
  backend.tv.guideStart = 1000;
  backend.tv.guideEnd = 90000;
  backend.tv.navigations = 1;
  frame();
  backend.tv.pickedDate = 86400000;
  backend.tv.picks = 1;
  frame();
  frame();
  check(Join(Logs(backend, "range")) == "1000-90000" && Join(Logs(backend, "navigate")) == "1" &&
            Join(Logs(backend, "picked")) == "86400000",
        "the guide's time, Navigate... chosen and a date picked reach TvModel, each once",
        Join(Logs(backend, "range")) + " navigate " + Join(Logs(backend, "navigate")) +
            " picked " + Join(Logs(backend, "picked")));
  backend.builtins.clear();
  backend.tv.navigations = 0;
  backend.tv.picks = 0;
  frame();
  check(Logs(backend, "navigate").empty() && Logs(backend, "picked").empty(),
        "counts that start again, with Kodi's source opened again, are no choice",
        Join(Logs(backend, "navigate")) + " " + Join(Logs(backend, "picked")));
  backend.tv.guideStart = backend.tv.guideEnd = backend.tv.pickedDate = 0;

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
  backend.state.Set("clock.epochms", std::to_string(probe.now() + 3 * 60000), probe.now());
  probe.settle();
  host.SendAction(NavKey::None, 1, "now");
  host.SendAction(NavKey::None, 1, "show");
  probe.advance(1000);
  probe.settle();
  check(Logs(backend, "nowShown") == std::vector<std::string>{"true"} &&
            Logs(backend, "nowHidden") == std::vector<std::string>{"false"},
        "a guide made hidden and never shown does not follow the clock, and has the time as it "
        "first shows",
        Join(Logs(backend, "nowShown")) + " / " + Join(Logs(backend, "nowHidden")));
  // the second row (the first has the focus): light title text on its dark cells
  const double s = probe.height / 1080.0;
  int light = 0;
  for (const SRgba& p : probe.region(static_cast<int>(460 * s), static_cast<int>(495 * s),
                                     static_cast<int>(1300 * s), static_cast<int>(30 * s)))
    if (p.r > 180 && p.g > 180 && p.b > 180)
      ++light;
  check(light > 100, "a guide filled hidden before it has its size shows its titles once shown",
        std::to_string(light) + " light pixels in the second row's titles");
  // Hidden again, it does not follow the clock, and has the time again as it shows.
  host.SendAction(NavKey::None, 1, "hide");
  probe.settle();
  backend.state.Set("clock.epochms", std::to_string(probe.now() + 7 * 60000), probe.now());
  probe.settle();
  host.SendAction(NavKey::None, 1, "now");
  host.SendAction(NavKey::None, 1, "show");
  probe.settle();
  check(Logs(backend, "nowShown") == std::vector<std::string>{"true", "true"} &&
            Logs(backend, "nowHidden") == std::vector<std::string>{"false", "false"},
        "a hidden guide does not follow the clock, and has the time as it shows",
        Join(Logs(backend, "nowShown")) + " / " + Join(Logs(backend, "nowHidden")));
  host.CloseWindow(10702);
  probe.advance(600);
  host.DestroyWindow(10702);

  // The guide search: Kodi's own rows (its dialog, the saved searches) are the buttons of the
  // line under the header, not results; the line's term and options search again.
  constexpr int SEARCH = 10704;
  const std::string media = "media://" + std::to_string(SEARCH);
  MediaWindowState& search = backend.mediaWindows[SEARCH];
  auto& rows = backend.lists[media];
  const auto row = [](const std::string& path, const std::string& label)
  {
    ItemData item;
    item.label = item.title = label;
    item.path = item.key = path;
    return item;
  };
  rows.items = {row("pvr://search/search_dialog", "New search..."),
                row("pvr://search/tv/savedsearches/", "Saved searches")};
  rows.items[1].isFolder = true;
  for (int i = 0; i < 2; ++i)
  {
    ItemData& found = rows.items.emplace_back(
        row("pvr://guide/1/" + std::to_string(i) + ".epg", "Found " + std::to_string(i)));
    found.startTime = probe.now() + i * slot;
    found.endTime = found.startTime + slot;
  }
  rows.generation = 1;
  search.path = search.directory = "pvr://search/tv/";
  search.properties = {{"searchterm", "river"}, {"searchoptions", "3"}};
  // Kodi selects its first row, "New search..."
  search.selected = 0;
  search.selectSequence = 1;
  backend.tv.recordings = false;
  check(host.IsNativeWindow("MyPVRSearch") && host.OpenWindow(SEARCH, "MyPVRSearch"),
        "the native search window opens", host.GetError());
  probe.settle();
  // the list's top row, lit: the first programme found
  int lit = 0;
  for (const SRgba& p : probe.region(static_cast<int>(400 * s), static_cast<int>(200 * s),
                                     static_cast<int>(600 * s), static_cast<int>(80 * s)))
    if (std::abs(p.r - 0x12) + std::abs(p.g - 0xa0) + std::abs(p.b - 0xc7) < 30)
      ++lit;
  check(lit > 1000, "Kodi's own rows take no room in the list; the first programme found is lit",
        std::to_string(lit) + " accent pixels in the list's top row");

  using Command = std::tuple<int, MediaCommand, int, std::string>;
  backend.actions.clear();
  backend.mediaCommands.clear();
  // a programme; up to the term (the keyboard: no text); its first option, off; then "More..."
  // (no "Ignore present recordings" without recordings) and the saved searches
  for (const NavKey key : {NavKey::Select, NavKey::Up, NavKey::Select, NavKey::Right,
                           NavKey::Select, NavKey::Right, NavKey::Right, NavKey::Select,
                           NavKey::Right, NavKey::Select})
  {
    host.SendAction(key, 1, "");
    probe.settle();
  }
  const auto action = [&](size_t i, int row)
  { return backend.actions.size() > i && backend.actions[i] == std::tuple{media, row, 7}; };
  check(backend.actions.size() == 3 && action(0, 2) && action(1, 0) && action(2, 1),
        "a programme, \"More...\" and the saved searches are their rows' selection in Kodi",
        std::to_string(backend.actions.size()) + " actions");
  check(backend.mediaCommands == std::vector<Command>{{SEARCH, MediaCommand::SearchGuide, 3, ""},
                                                      {SEARCH, MediaCommand::SearchGuide, 2, "river"}},
        "the term asks Kodi for a new one; an option searches the term again with it",
        std::to_string(backend.mediaCommands.size()) + " commands");

  // Before the first search the options are only chosen, for the search to come.
  rows.items.resize(2);
  ++rows.generation;
  search.properties = {{"searchoptions", "6"}};
  search.selected = 0;
  ++search.selectSequence;
  probe.settle();
  backend.mediaCommands.clear();
  for (const NavKey key : {NavKey::Right, NavKey::Select, NavKey::Left, NavKey::Select})
  {
    host.SendAction(key, 1, "");
    probe.settle();
  }
  check(backend.mediaCommands == std::vector<Command>{{SEARCH, MediaCommand::SearchGuide, 7, ""}},
        "with nothing found the term has the focus, and options wait for the search",
        std::to_string(backend.mediaCommands.size()) + " commands");

  // Programmes found (a search typed, or back from the saved searches): the list has the focus.
  rows.items.push_back(row("pvr://guide/1/9.epg", "Found 9"));
  ++rows.generation;
  search.properties = {{"searchterm", "river"}, {"searchoptions", "7"}};
  probe.settle();
  backend.actions.clear();
  host.SendAction(NavKey::Select, 1, "");
  check(backend.actions.size() == 1 && action(0, 2), "programmes found take the focus",
        std::to_string(backend.actions.size()) + " actions");

  // The same search again (saved, say): Kodi selects its first row once more.
  search.selected = 0;
  ++search.selectSequence;
  ++rows.generation;
  probe.settle();
  backend.actions.clear();
  host.SendAction(NavKey::Select, 1, "");
  check(backend.actions.size() == 1 && action(0, 2),
        "a selection Kodi makes of its own rows moves to the first programme",
        std::to_string(backend.actions.size()) + " actions");
  host.CloseWindow(SEARCH);
  probe.advance(600);
  host.DestroyWindow(SEARCH);

  backend.tv.recordings = backend.tv.timers = true;
  const auto shut = [&](int window)
  {
    host.CloseWindow(window);
    probe.advance(600);
    host.DestroyWindow(window);
  };
  const auto open = [&](int window, const char* name, std::vector<ItemData> items,
                        const std::string& path)
  {
    const std::string url = "media://" + std::to_string(window);
    MediaWindowState& state = backend.mediaWindows[window];
    backend.lists[url].items = std::move(items);
    ++backend.lists[url].generation;
    state.path = state.directory = path;
    state.selected = 0;
    ++state.selectSequence;
    const bool opened = host.OpenWindow(window, name);
    probe.settle();
    backend.actions.clear();
    backend.builtins.clear();
    return opened;
  };
  const auto keys = [&](std::initializer_list<NavKey> list)
  {
    for (const NavKey key : list)
    {
      host.SendAction(key, 1, "");
      probe.settle();
    }
  };
  const auto activated = [&](int window, std::vector<int> wanted)
  {
    std::vector<int> got;
    for (const auto& [url, row, how] : backend.actions)
      if (url == "media://" + std::to_string(window))
        got.push_back(row);
    return got == wanted;
  };
  const auto opens = [&](const std::string& builtin)
  {
    return backend.builtins.size() == 1 && backend.builtins[0].second == builtin;
  };

  // Recordings: a title's folder and a recording; Up from the first row is the header.
  constexpr int RECORDINGS = 10701;
  ItemData folder = row("pvr://recordings/tv/active/Title/", "Title");
  folder.isFolder = true;
  folder.totalEpisodes = 3;
  ItemData recording = row("pvr://recordings/tv/active/Other.pvr", "Other");
  recording.startTime = probe.now() - 2 * slot;
  recording.endTime = probe.now() - slot;
  check(open(RECORDINGS, "MyPVRRecordings", {folder, recording}, "pvr://recordings/tv/active/"),
        "the native recordings window opens", host.GetError());
  keys({NavKey::Select, NavKey::Down, NavKey::Select, NavKey::Up, NavKey::Up, NavKey::Right,
        NavKey::Select});
  check(activated(RECORDINGS, {0, 1}) && opens("ActivateWindow(TVTimers)"),
        "recordings: Enter opens a folder or a recording; Up from the first row is the header",
        std::to_string(backend.actions.size()) + " actions, " +
            std::to_string(backend.builtins.size()) + " built-ins");
  // nothing recorded: the header has the focus
  shut(RECORDINGS);
  check(open(RECORDINGS, "MyPVRRecordings", {}, "pvr://recordings/tv/active/"),
        "the recordings window opens empty", host.GetError());
  keys({NavKey::Left, NavKey::Select});
  check(opens("ActivateWindow(TVGuide)"), "with no recordings the header has the focus",
        std::to_string(backend.builtins.size()) + " built-ins");
  shut(RECORDINGS);

  // Timers: Kodi's "Add timer..." is the line's button, not a row of the list.
  constexpr int TIMERS = 10703;
  const ItemData add = row("pvr://timers/addtimer/", "Add timer...");
  ItemData timer = row("pvr://timers/tv/timers/1/1", "Timer");
  timer.startTime = probe.now() + slot;
  timer.endTime = probe.now() + 2 * slot;
  timer.timerState = "scheduled";
  check(open(TIMERS, "MyPVRTimers", {add, timer, timer}, "pvr://timers/tv/timers/"),
        "the native timers window opens", host.GetError());
  keys({NavKey::Select, NavKey::Up, NavKey::Select, NavKey::Up, NavKey::Right, NavKey::Select});
  check(activated(TIMERS, {1, 0}) && opens("ActivateWindow(TVTimerRules)"),
        "timers: the first timer has the focus; Up is \"Add timer...\", then the header",
        std::to_string(backend.actions.size()) + " actions, " +
            std::to_string(backend.builtins.size()) + " built-ins");
  shut(TIMERS);
  check(open(TIMERS, "MyPVRTimers", {add}, "pvr://timers/tv/timers/"),
        "the timers window opens empty", host.GetError());
  keys({NavKey::Down, NavKey::Select});
  check(activated(TIMERS, {0}), "with no timers \"Add timer...\" has the focus",
        std::to_string(backend.actions.size()) + " actions");
  shut(TIMERS);

  // Timer rules: a rule is a folder of its timers; Enter opens it.
  constexpr int RULES = 10710;
  ItemData rule = row("pvr://timers/tv/rules/1/7", "Rule");
  rule.isFolder = rule.isRule = true;
  check(open(RULES, "MyPVRTimers", {add, rule}, "pvr://timers/tv/rules/"),
        "the native timer rules window opens", host.GetError());
  keys({NavKey::Select});
  check(activated(RULES, {1}), "Enter on a rule opens it",
        std::to_string(backend.actions.size()) + " actions");
  shut(RULES);
}

} // namespace NATIVE_PROBE

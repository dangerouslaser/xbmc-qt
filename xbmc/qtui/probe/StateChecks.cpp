/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "NativeChecks.h"
#include "QtUiHost.h"
#include "QtUiState.h"
#include "QtUiSubtitleLift.h"
#include "QtUiTasks.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <sys/stat.h>

using namespace KODI::QTUI;

namespace NATIVE_PROBE
{

namespace
{

// Logs what it sees through Kodi.execute("log <name>=<value>"): one line per notification.
// Polled at an interval, as what the state model does not cover is.
const char* HIDDEN_QML = R"QML(
import QtQuick
import Kodi

Item {
    property bool open
    property bool keepAlive: true
    InfoBool { id: hidden; expression: "Probe.Hidden" }
    // made by an Instantiator: no item among its parents
    Instantiator {
        id: made
        model: 1
        delegate: InfoLabel { text: "$INFO[Probe.Made]" }
    }
    onOpenChanged: Kodi.execute("log hiddenopen=" + open + "|" + hidden.value + "|"
                                + (made.object ? made.object.value : "none"))
    Item {
        visible: shows.value
        InfoBool {
            id: shows
            expression: "Probe.Shows"
            onValueChanged: Kodi.execute("log shows=" + value)
        }
    }
    // a row hidden by its own label, as DialogPlayerProcessInfo's are
    Item {
        visible: said.value !== ""
        onVisibleChanged: Kodi.execute("log row=" + visible)
        InfoLabel {
            id: said
            text: "$INFO[Probe.Said]"
            onValueChanged: Kodi.execute("log said=" + value)
        }
    }
}
)QML";

const char* STATE_QML = R"QML(
import QtQuick
import Kodi

FocusScope {
    id: root
    property bool open
    property bool busy
    property bool follow: true

    function log(name, value) { Kodi.execute("log " + name + "=" + value) }

    Connections {
        target: Kodi.player
        function onActiveChanged() { root.log("active", Kodi.player.active) }
        function onPlayingChanged() { root.log("playing", Kodi.player.playing) }
        function onHasVideoChanged() { root.log("hasVideo", Kodi.player.hasVideo) }
        function onShowInfoChanged() { root.log("showInfo", Kodi.player.showInfo) }
        function onChannelInputChanged() { root.log("channelInput", Kodi.player.channelInput) }
        function onDetailsChanged() {
            const l = Kodi.player.live
            if (l.channelName)
                root.log("live", [l.channelName, l.title, l.start, l.nextTitle, l.nextStart, l.nextEnd,
                                  l.channelPath, l.hasTeletext].join("|"))
            const p = Kodi.player, c = p.chapters
            root.log("details", [c.length, c.length > 1 ? c[1].name + "@" + c[1].start + "-" + c[1].end : "",
                                 p.audioStreams.length, p.audioStream, p.subtitleStreams.length,
                                 p.video.hdrType].join("|"))
        }
    }
    Connections {
        target: Kodi.player.item
        function onTitleChanged() { root.log("title", Kodi.player.item.title) }
    }
    Connections {
        target: Kodi.clock
        function onTimeChanged() { root.log("time", Kodi.clock.time) }
    }
    Connections {
        target: Kodi.volume
        function onPercentChanged() { root.log("volume", Kodi.volume.percent) }
    }
    Connections {
        target: Kodi.library
        function onHasMoviesChanged() { root.log("hasMovies", Kodi.library.hasMovies) }
        function onScanningChanged() { root.log("scanning", Kodi.library.scanning) }
    }
    Connections {
        target: Kodi.windows
        function onActiveChanged() { root.log("window", Kodi.windows.active) }
    }
    Connections {
        target: Kodi.skin
        function onThemeChanged() { root.log("theme", Kodi.skin.theme) }
    }

    // Bindings subscribe what they use.
    readonly property int position: follow ? Kodi.player.position : -1
    onPositionChanged: log("position", position)
    readonly property int chapter: follow ? Kodi.player.chapter : -2
    onChapterChanged: log("chapter", chapter)
    readonly property string liveWindow: follow ? Kodi.player.liveOrigin + "|" + Kodi.player.bufferStart : ""
    onLiveWindowChanged: if (follow && liveWindow !== "0|0") log("window", liveWindow)
    readonly property int seconds: follow ? Kodi.clock.seconds : -1
    readonly property string temperature: follow ? Kodi.weather.temperature : ""

    SkinSetting { id: flag; name: "Probe.Flag"; onValueChanged: root.log("flag", value) }
    readonly property bool flag2: Kodi.skin.setting("probe.flag").value
    onFlag2Changed: log("flag2", flag2)
    WindowProperty { id: prop; window: "Home"; name: "Probe.Prop"; onValueChanged: root.log("prop", value) }
    AddonStatus { id: addon; addonId: "plugin.probe"; onEnabledChanged: root.log("addon", enabled) }
    WindowStatus { id: videos; window: "Videos"; onActiveChanged: root.log("videos", active) }
    InfoBool {
        id: cond
        expression: "Skin.HasSetting(probe.flag) + !Player.HasMedia"
        onValueChanged: root.log("cond", value)
    }
    InfoBool { id: tail; expression: "System.CanReboot" }
    InfoBool {
        id: exp
        expression: "$EXP[probe_exp] + System.GetBool(probe.setting)"
        onValueChanged: root.log("exp", value)
    }
    Setting {
        id: setting
        settingId: "probe.setting"
        onValueChanged: root.log("setting", value)
        onEnabledChanged: root.log("settingEnabled", enabled)
    }
    readonly property int level: Kodi.settings.setting("probe.level").value
    onLevelChanged: log("level", level)
    InfoLabel { id: disc; text: "$INFO[System.DVDLabel]"; onValueChanged: root.log("discLabel", value) }

    Component.onCompleted: log("init", [Kodi.clock.time, flag.value, prop.value, addon.enabled,
                                        videos.active, cond.value, disc.value,
                                        Kodi.player.playing, exp.value, setting.value,
                                        level].join("|"))

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Home) {
            flag.value = true
            prop.set("x y\"z")
            Kodi.volume.setLevel(0.25)
            Kodi.player.playPause()
            setting.value = false
            Kodi.settings.set("probe.level", 7)
        } else if (event.key === Qt.Key_End) {
            root.follow = false
        } else if (event.key === Qt.Key_PageUp) {
            Kodi.player.seekTo(30000)
        } else if (event.key === Qt.Key_PageDown) {
            Kodi.player.playChapter(2)
            Kodi.player.setAudioStream(2)
            Kodi.player.setSubtitle(-1)
        } else if (event.key === Qt.Key_Info) {
            Kodi.player.setSubtitleLimit(560)
        }
        event.accepted = true
    }

    Rectangle { width: 10; height: 10; color: Kodi.clock.time === "" ? "red" : "green" }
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

int LastPosition(const CNativeBackend& backend)
{
  const std::vector<std::string> positions = Logs(backend, "position");
  return positions.empty() ? -1 : std::atoi(positions.back().c_str());
}

bool Contains(const CNativeBackend& backend, const std::string& builtin)
{
  for (const auto& entry : backend.builtins)
    if (entry.second == builtin)
      return true;
  return false;
}

} // namespace

// Subtitles go up while the OSD or the seek bar is up, and back to where they were on every way
// out; positions are screen pixels, larger is lower.
template<typename Check>
void CheckSubtitleLift(const Check& check)
{
  const auto up = [](int position)
  {
    CSubtitleLift::Frame frame;
    frame.limit = 700;
    frame.panelUp = true;
    frame.playing = true;
    frame.movable = true;
    frame.position = position;
    return frame;
  };
  const auto str = [](std::optional<int> value)
  { return value ? std::to_string(*value) : std::string("none"); };

  CSubtitleLift lift;
  std::optional<int> set = lift.Update(up(1000));
  check(set == 700 && lift.Lifted(), "subtitles go up to the limit while a panel is up",
        str(set));
  set = lift.Update(up(700));
  check(!set, "and stay there", str(set));
  CSubtitleLift::Frame frame = up(700);
  frame.limit = 560;
  set = lift.Update(frame);
  check(set == 560, "a higher panel (the OSD over the seek bar) takes them higher", str(set));

  const auto exit = [&](const char* what, const std::function<void(CSubtitleLift::Frame&)>& change)
  {
    CSubtitleLift l;
    l.Update(up(1000));
    CSubtitleLift::Frame f = up(700);
    change(f);
    const std::optional<int> back = l.Update(f);
    check(back == 1000 && !l.Lifted(), what, str(back));
  };
  exit("the panel closing (Back, auto-close, Kodi) puts them back",
       [](CSubtitleLift::Frame& f) { f.panelUp = false; });
  exit("the owner giving up its limit puts them back",
       [](CSubtitleLift::Frame& f) { f.limit.reset(); });
  exit("the subtitle calibration opening puts them back first",
       [](CSubtitleLift::Frame& f) { f.calibrating = true; });
  exit("playback stopping puts them back", [](CSubtitleLift::Frame& f) { f.playing = false; });
  exit("subtitles hidden puts them back", [](CSubtitleLift::Frame& f) { f.movable = false; });

  // The next item: the player set its own position; that one is kept, and lifted again.
  CSubtitleLift next;
  next.Update(up(1000));
  set = next.Update(up(980));
  const std::optional<int> after = next.Update(up(700));
  CSubtitleLift::Frame closed = up(700);
  closed.panelUp = false;
  const std::optional<int> back = next.Update(closed);
  check(set == 700 && !after && back == 980,
        "a new item's own position is the one lifted and put back",
        str(set) + " " + str(after) + " " + str(back));

  // Stopped while up and the next item started: nothing is put back over the new position.
  CSubtitleLift stopped;
  stopped.Update(up(1000));
  CSubtitleLift::Frame f = up(1000);
  f.panelUp = false;
  set = stopped.Update(f);
  check(!set && !stopped.Lifted(), "a position the player reset meanwhile is left alone",
        str(set));

  CSubtitleLift high;
  set = high.Update(up(600));
  closed = up(600);
  closed.panelUp = false;
  const std::optional<int> unchanged = high.Update(closed);
  check(!set && !unchanged, "subtitles already above the panel are not moved",
        str(set) + " " + str(unchanged));
}

// The order rules of the work the scene posts to Kodi's thread, driven as GuilibBackend drives
// them: a message per task (Next), WantMessage() once a frame, RunMoves() when a key was handled.
template<typename Check>
void CheckTasks(const Check& check)
{
  std::string ran;
  const auto task = [&ran](const char* name) { return [&ran, name] { ran += name; }; };

  CTasks tasks;
  tasks.Post(task("m"), 10, false, true);
  tasks.RunMoves(10, false);
  check(ran == "m", "a move posted while a key is handled has run when the key returns", ran);
  tasks.Post(task("c"), 12, false, false);
  // the move's message, then the click's, both before the click is due
  tasks.Next(10, false);
  tasks.Next(10, false);
  const bool early = ran.find('c') == std::string::npos;
  const bool asked = tasks.WantMessage(12, false);
  tasks.Next(12, false);
  check(ran == "mc" && early && asked,
        "a message for a task already run does nothing; held work is asked for again when due",
        ran);

  ran.clear();
  tasks.Post(task("s"), 12, false, false);
  tasks.Post(task("m"), 10, false, true);
  tasks.RunMoves(10, false);
  tasks.Next(10, false);
  tasks.Next(10, false);
  check(ran.empty(), "held work in front of a move stops it", ran);
  for (uint64_t frame = 11; frame <= 13; ++frame)
  {
    while (tasks.WantMessage(frame, false))
      tasks.Next(frame, false);
  }
  check(ran == "sm", "both run in order once the held work is due", ran);
}

// Where a media window went, by the paths it went from and to.
template<typename Check>
void CheckNavigation(const Check& check)
{
  const auto is = [](const char* from, const char* to, Navigation want)
  { return NavigationOf(from, to) == want; };
  check(is("videodb://movies/", "videodb://movies/titles/", Navigation::Down) &&
            is("videodb://movies/titles/", "videodb://movies/sets/12/", Navigation::Down) &&
            is("videodb://movies/sets/12/", "videodb://movies/titles/", Navigation::Up) &&
            is("videodb://movies/titles/", "videodb://tvshows/titles/", Navigation::Jump),
        "library levels go down, up and elsewhere as before", {});
  check(is("library://video/", "sources://video/", Navigation::Down) &&
            is("sources://video/", "smb://nas/films/", Navigation::Down) &&
            is("smb://nas/films/", "smb://nas/films/new/", Navigation::Down) &&
            is("smb://nas/films/", "sources://video/", Navigation::Up) &&
            is("addons://sources/video/", "library://video/", Navigation::Up),
        "a source is under the sources list, and that and the add-ons under the Videos menu", {});
  check(is("sources://video/", "videodb://movies/", Navigation::Jump) &&
            is("/storage/videos/", "smb://nas/films/", Navigation::Jump),
        "one source to another, or to the library, is elsewhere", {});
  const std::vector<std::string> history{"addons://sources/video/", "plugin://plugin.video.a/"};
  check(is("addons://sources/video/", "plugin://plugin.video.a/", Navigation::Down) &&
            NavigationOf("plugin://plugin.video.a/", "plugin://plugin.video.a/?list=new",
                         {"addons://sources/video/"}) == Navigation::Down &&
            NavigationOf("plugin://plugin.video.a/?list=new", "plugin://plugin.video.a/", history) ==
                Navigation::Up &&
            is("plugin://plugin.video.a/", "addons://sources/video/", Navigation::Up) &&
            is("plugin://plugin.video.a/", "plugin://plugin.video.b/", Navigation::Jump),
        "an add-on is under the add-ons, and its directories go down, and up to one it came from",
        {});
}

void RunState(SProbe& probe)
{
  CQtUiHost& host = probe.host;
  CNativeBackend& backend = probe.backend;
  CStateStore& store = backend.state;
  const auto check = probe.check;
  CStateHub* hub = CStateHub::Instance();
  const auto set = [&](const char* name, const char* value)
  {
    if (!store.Set(name, value, probe.now()))
      check(false, "the probe sets a known state value", name);
  };
  const auto frame = [&] { probe.countDraws(1); };
  const auto expect = [&](const char* name, const std::vector<std::string>& want)
  { return Logs(backend, name) == want; };

  char dirTemplate[] = "/tmp/qtui-state-XXXXXX";
  const std::string dir = mkdtemp(dirTemplate);
  mkdir((dir + "/native").c_str(), 0755);
  if (FILE* f = std::fopen((dir + "/native/State.qml").c_str(), "w"))
  {
    std::fputs(STATE_QML, f);
    std::fclose(f);
  }
  host.SetSkinDir(dir);
  host.SetDevicePixelRatio(1.0);

  set("clock.time", "10:00");
  set("skin.bool.Probe.Flag", "true");
  set("property.home.probe.prop", "hello");
  set("addon.installed.plugin.probe", "true");
  set("addon.enabled.plugin.probe", "true");
  set("system.discLabel", "DISC");
  set("library.hasMovies", "false");
  set("setting.probe.setting", "true");
  set("setting.probe.level", "3");
  backend.expressions["probe_exp"] = "Skin.HasSetting(probe.flag) | Player.HasMedia";
  backend.builtins.clear();
  check(host.OpenWindow(600, "State"), "the state window opens", host.GetError());
  probe.settle();
  check(expect("init", {"10:00|true|hello|true|false|true|DISC|false|true|true|3"}),
        "a native window's objects start from the current state", Join(Logs(backend, "init")));
  const char* covered = "$EXP[probe_exp] + System.GetBool(probe.setting)";
  check(probe.polls("Skin.HasSetting(probe.flag) + !Player.HasMedia") == 0 &&
            probe.polls("System.DVDLabel") == 0 && probe.polls(covered) == 0,
        "conditions and labels the state model covers are not polled, skin expressions and "
        "settings included",
        std::to_string(probe.polls(covered)));
  check(probe.polls("System.CanReboot") > 0, "others are evaluated by the backend",
        std::to_string(probe.polls("System.CanReboot")));
  check((store.Subscribed() & (STATE_CLOCK_SECONDS | STATE_PLAYBACK_CLOCK | STATE_WEATHER)) ==
            (STATE_CLOCK_SECONDS | STATE_PLAYBACK_CLOCK | STATE_WEATHER),
        "bindings subscribe the domains read only while used",
        std::to_string(store.Subscribed()));

  // A change reaches QML in the next frame, notified once.
  backend.builtins.clear();
  set("player.active", "true");
  set("player.speed", "1");
  set("player.hasVideo", "true");
  set("item.title", "Movie");
  frame();
  check(expect("active", {"true"}) && expect("playing", {"true"}) &&
            expect("hasVideo", {"true"}) && expect("title", {"Movie"}) &&
            expect("cond", {"false"}) && expect("time", {}),
        "playback starting reaches QML in one frame, each change notified once",
        Join(Logs(backend, "active")) + Join(Logs(backend, "cond")));
  backend.builtins.clear();
  store.Touch(STATE_PLAYER | STATE_PLAYING_ITEM);
  set("skin.bool.probe.flag", "true");
  frame();
  check(backend.builtins.empty(), "values that come again unchanged do not notify",
        std::to_string(backend.builtins.size()) + " notifications");

  // Every domain follows its changes in one frame.
  backend.builtins.clear();
  set("skin.bool.PROBE.FLAG", "false");
  set("property.home.probe.prop", "world");
  set("addon.enabled.plugin.probe", "false");
  set("window.active.videos", "true");
  set("system.discLabel", "DISC2");
  set("volume.level", "0.5");
  set("library.hasMovies", "true");
  set("library.scanningVideo", "true");
  set("skin.theme", "Dark");
  set("windows.active", "10025");
  set("clock.time", "10:01");
  set("setting.probe.level", "4");
  frame();
  check(expect("level", {"4"}), "a setting follows its change in one frame, as its type",
        Join(Logs(backend, "level")));
  check(expect("flag", {"false"}) && expect("flag2", {"false"}) && expect("prop", {"world"}) &&
            expect("addon", {"false"}) && expect("videos", {"true"}) &&
            expect("discLabel", {"DISC2"}) && expect("volume", {"50"}) &&
            expect("hasMovies", {"true"}) && expect("scanning", {"true"}) &&
            expect("theme", {"Dark"}) && expect("window", {"10025"}) &&
            expect("time", {"10:01"}),
        "skin settings, window properties, add-ons, windows, system, volume, library, skin and "
        "clock follow a change in one frame",
        std::to_string(backend.builtins.size()) + " notifications");

  // A batch a frame.
  const int takes = store.Takes();
  probe.countDraws(10);
  check(store.Takes() - takes == 10, "the backend is asked for changes once a frame",
        std::to_string(store.Takes() - takes));

  // Playback time is derived from a sample with the frame's clock.
  backend.builtins.clear();
  set("playback.total", "60000");
  set("playback.time", "10000");
  set("playback.rate", "1");
  const int64_t sampled = probe.now();
  probe.advance(1000);
  std::vector<std::string> positions = Logs(backend, "position");
  const std::string expected = std::to_string(10000 + (probe.now() - sampled));
  check(positions.size() >= 60 && positions.back() == expected,
        "playback time follows the frame clock between samples",
        std::to_string(positions.size()) + " changes, last " +
            (positions.empty() ? "-" : positions.back()) + ", expected " + expected);
  set("playback.rate", "0");
  frame();
  backend.builtins.clear();
  probe.advance(500);
  check(Logs(backend, "position").empty(), "paused playback time stays", "");

  // A sample a little off what was shown is eased into, not jumped to.
  set("player.canSeek", "true");
  set("playback.rate", "1");
  frame();
  const int shown = LastPosition(backend);
  backend.builtins.clear();
  set("playback.time", std::to_string(shown + 400).c_str());
  const int64_t resampled = probe.now();
  probe.advance(700);
  positions = Logs(backend, "position");
  int largest = 0;
  for (size_t i = 1; i < positions.size(); ++i)
    largest = std::max(largest,
                       std::atoi(positions[i].c_str()) - std::atoi(positions[i - 1].c_str()));
  const int eased = shown + 400 + static_cast<int>(probe.now() - resampled);
  check(shown > 0 && largest < 60 && LastPosition(backend) == eased,
        "a sample off by 400 ms is eased into over half a second",
        "largest step " + std::to_string(largest) + " ms, last " +
            std::to_string(LastPosition(backend)) + ", expected " + std::to_string(eased));

  // A seek from QML shows its target at once and holds it until Kodi reports the seek made.
  backend.builtins.clear();
  host.SendAction(NavKey::PageUp, 5, "pageup");
  frame();
  std::vector<PlayerCommand> commands = backend.PlayerCommands();
  const bool sent = commands.size() == 1 && commands[0].kind == PlayerCommandKind::SeekTo &&
                    commands[0].value == 30000;
  probe.advance(300);
  check(sent && LastPosition(backend) == 30000,
        "Kodi.player.seekTo() queues a command and holds the position at its target",
        std::to_string(commands.size()) + " commands, position " +
            std::to_string(LastPosition(backend)));
  store.state.player.command = commands.empty() ? 0 : commands[0].id;
  store.Touch(STATE_PLAYER);
  set("playback.time", "30000");
  set("playback.jump", "1");
  const int64_t landed = probe.now();
  probe.advance(300);
  const int following = 30000 + static_cast<int>(probe.now() - landed);
  check(LastPosition(backend) == following,
        "once Kodi applied the seek and jumped, the position follows its samples again",
        std::to_string(LastPosition(backend)) + ", expected " + std::to_string(following));

  // Chapters, streams and video facts arrive; the chapter follows the position.
  backend.builtins.clear();
  PlayerDetails& details = store.state.playerDetails;
  details.chapters = {{"Opening", 0}, {"Middle", 20000}, {"End", 50000}};
  details.audioStreams = {{0, "TrueHD 7.1"}, {1, "AC3 5.1"}, {2, "Commentary"}};
  details.audioStream = 1;
  details.subtitleStreams = {{0, "English"}, {1, "French"}};
  details.hdrType = "hdr10";
  store.Touch(STATE_PLAYER_DETAILS);
  frame();
  check(expect("details", {"3|Middle@20000-50000|3|1|2|hdr10"}) &&
            Logs(backend, "chapter") == std::vector<std::string>{"1"},
        "chapters, streams and video facts arrive in one frame, and the chapter follows",
        Join(Logs(backend, "details")) + Join(Logs(backend, "chapter")));
  host.SendAction(NavKey::PageDown, 6, "pagedown");
  frame();
  commands = backend.PlayerCommands();
  check(commands.size() == 4 && commands[1].kind == PlayerCommandKind::Chapter &&
            commands[1].value == 2 && commands[2].kind == PlayerCommandKind::AudioStream &&
            commands[2].value == 2 && commands[3].kind == PlayerCommandKind::Subtitle &&
            commands[3].value == -1 && commands[1].id < commands[2].id &&
            commands[2].id < commands[3].id,
        "chapter, audio and subtitle commands reach the backend in order",
        std::to_string(commands.size()) + " commands");
  // Live TV: next's times, the channel's path in its group, the timeshift window.
  backend.builtins.clear();
  LiveState& live = details.live;
  live.channelName = "Kestrel";
  live.title = "Now";
  live.startEpochMs = 1797076800000;
  live.nextTitle = "Next";
  live.nextStartEpochMs = 1797078600000;
  live.nextEndEpochMs = 1797080400000;
  live.channelPath = "pvr://channels/tv/Test A/pvr.iptvsimple_105.pvr";
  live.hasTeletext = true;
  store.Touch(STATE_PLAYER_DETAILS);
  set("playback.origin", "1797076000000");
  set("playback.bufferstart", "12000");
  frame();
  check(expect("live", {"Kestrel|Now|1797076800000|Next|1797078600000|1797080400000|"
                        "pvr://channels/tv/Test A/pvr.iptvsimple_105.pvr|true"}) &&
            expect("window", {"1797076000000|12000"}),
        "live TV's next times, channel path and timeshift window reach QML",
        Join(Logs(backend, "live")) + Join(Logs(backend, "window")));
  set("player.showinfo", "true");
  set("player.channelinput", "10");
  frame();
  check(expect("showInfo", {"true"}) && expect("channelInput", {"10"}),
        "Kodi's show-info and the channel number being typed reach QML",
        Join(Logs(backend, "showInfo")) + Join(Logs(backend, "channelInput")));
  set("player.showinfo", "false");
  set("player.channelinput", "");
  frame();
  details.live = {};
  store.Touch(STATE_PLAYER_DETAILS);
  set("playback.origin", "0");
  set("playback.bufferstart", "0");
  frame();
  set("playback.rate", "0");
  frame();

  // Writes go to Kodi as built-ins, their parameters quoted.
  backend.builtins.clear();
  host.SendAction(NavKey::Home, 159, "firstpage");
  frame();
  check(Contains(backend, "Skin.SetBool(\"Probe.Flag\",true)") &&
            Contains(backend, "SetProperty(\"Probe.Prop\",\"x y\\\"z\",\"Home\")") &&
            Contains(backend, "SetVolume(25)") &&
            backend.PlayerCommands().back().kind == PlayerCommandKind::PlayPause,
        "SkinSetting, WindowProperty and Kodi.volume write through built-ins, Kodi.player "
        "through its command queue",
        std::to_string(backend.builtins.size()) + " built-ins");
  check(backend.settings ==
            std::vector<std::pair<std::string, std::string>>{{"probe.setting", "false"},
                                                             {"probe.level", "7"}},
        "Setting and Kodi.settings write settings as text",
        std::to_string(backend.settings.size()) + " writes");

  host.SendAction(NavKey::Info, 11, "info");
  frame();
  check(backend.PlayerCommands().back().kind == PlayerCommandKind::SubtitleLimit &&
            backend.PlayerCommands().back().value == 560,
        "Kodi.player.setSubtitleLimit goes through the command queue", "");
  CheckSubtitleLift(check);
  CheckTasks(check);
  CheckNavigation(check);

  // A setting's value, and a skin expression made of followed values.
  backend.builtins.clear();
  set("player.active", "false");
  frame();
  check(expect("exp", {"false"}), "a skin expression follows the values it is made of",
        Join(Logs(backend, "exp")));
  backend.builtins.clear();
  set("player.active", "true");
  set("setting.probe.setting", "false");
  frame();
  check(expect("setting", {"false"}) && expect("exp", {}),
        "a setting follows its change, and conditions on it", Join(Logs(backend, "exp")));

  // What the state model does not cover is polled once a second.
  const int64_t tailPolls = probe.polls("System.CanReboot");
  const int draws = probe.countDraws(300);
  const int64_t tail = probe.polls("System.CanReboot") - tailPolls;
  check(tail >= 4 && tail <= 6, "a condition the state model does not cover is polled once a second",
        std::to_string(tail) + " polls in 4.8 s");
  check(draws == 0, "the window draws nothing while nothing changes",
        std::to_string(draws) + " draws in 300 frames");

  // Bindings that stop using a domain unsubscribe it.
  host.SendAction(NavKey::End, 160, "lastpage");
  frame();
  frame();
  check((store.Subscribed() & (STATE_PLAYBACK_CLOCK | STATE_CLOCK_SECONDS | STATE_WEATHER)) == 0,
        "bindings that stop using a domain unsubscribe it", std::to_string(store.Subscribed()));

  // Lifetime: windows come and go, the skin is reloaded; nothing stays behind.
  SStateStats stats = hub->Stats();
  const size_t entries = stats.entries;
  check(stats.elements == 5 && stats.conditions == 3,
        "the window's elements and evaluated conditions are counted",
        std::to_string(stats.elements) + " elements, " + std::to_string(stats.conditions) +
            " conditions");
  for (int i = 0; i < 10; ++i)
  {
    host.DestroyWindow(600);
    frame();
    host.SetSkinDir(dir);
    host.OpenWindow(600, "State");
    probe.settle();
  }
  stats = hub->Stats();
  check(stats.entries == entries && stats.elements == 5 && stats.conditions == 3,
        "ten skin reloads leave one window's worth of objects",
        std::to_string(stats.entries) + " entries, " + std::to_string(stats.elements) +
            " elements");
  backend.builtins.clear();
  set("skin.bool.probe.flag", "true");
  frame();
  check(expect("flag", {"true"}) && expect("flag2", {"true"}),
        "after reloading, a change is seen once, by the new window only",
        Join(Logs(backend, "flag")));
  host.DestroyWindow(600);
  frame();
  frame();
  stats = hub->Stats();
  check(stats.elements == 0 && stats.conditions == 0 && stats.subscribed == 0 &&
            store.Subscribed() == 0,
        "closing the last window leaves nothing registered or subscribed",
        std::to_string(stats.elements) + " elements, " + std::to_string(stats.conditions) +
            " conditions, subscribed " + std::to_string(stats.subscribed));

  // An object at an interval is read while it could be seen if it showed or hid its item; in a
  // hidden window it is not, and it is read once as the window shows, before it opens.
  constexpr int HIDDEN = 602;
  if (FILE* f = std::fopen((dir + "/native/Hidden.qml").c_str(), "w"))
  {
    std::fputs(HIDDEN_QML, f);
    std::fclose(f);
  }
  const auto revise = [&]
  {
    set("player.active", "true");
    frame();
    set("player.active", "false");
    frame();
  };
  probe.setBool("Probe.Hidden", false);
  probe.setBool("Probe.Shows", false);
  probe.setLabel("Probe.Said", "");
  probe.setLabel("Probe.Made", "before");
  check(host.OpenWindow(HIDDEN, "Hidden"), "the window with objects at an interval opens",
        host.GetError());
  probe.settle();
  backend.builtins.clear();
  probe.setBool("Probe.Shows", true);
  probe.setLabel("Probe.Said", "said");
  revise();
  check(expect("shows", {"true"}) && expect("said", {"said"}) && expect("row", {"true"}),
        "an object at an interval is read while its item's parent is shown: a row hidden by its "
        "own label comes back when the label does",
        Join(Logs(backend, "shows")) + Join(Logs(backend, "said")) + Join(Logs(backend, "row")));
  host.DestroyWindow(HIDDEN);
  frame();
  const int64_t hiddenPolls = probe.polls("Probe.Hidden");
  const int64_t madePolls = probe.polls("Probe.Made");
  probe.setBool("Probe.Hidden", true);
  probe.setLabel("Probe.Made", "after");
  revise();
  probe.advance(2500);
  check(probe.polls("Probe.Hidden") == hiddenPolls && probe.polls("Probe.Made") > madePolls,
        "an object at an interval is not read while its window is hidden, as the state changes "
        "or as it falls due; one with no item among its parents is read as before",
        std::to_string(probe.polls("Probe.Hidden") - hiddenPolls) + ", " +
            std::to_string(probe.polls("Probe.Made") - madePolls) + " polls");
  backend.builtins.clear();
  host.OpenWindow(HIDDEN, "Hidden");
  const int64_t shownPolls = probe.polls("Probe.Hidden") - hiddenPolls;
  check(shownPolls == 1 && expect("hiddenopen", {"true|true|after"}),
        "it is read once as its window shows, before anything is drawn, and the window opens "
        "with its value",
        std::to_string(shownPolls) + " polls; " + Join(Logs(backend, "hiddenopen")));
  host.DestroyWindow(HIDDEN);
  frame();

  // Nothing plays, and no time is set, for the windows opened after these checks.
  store.state.player = {};
  store.state.playback = {};
  store.state.playingItem = {};
  store.state.playerDetails = {};
  store.state.clock = {};
  store.Touch(STATE_PLAYER | STATE_PLAYBACK_CLOCK | STATE_PLAYING_ITEM | STATE_PLAYER_DETAILS |
              STATE_CLOCK);
}

} // namespace NATIVE_PROBE

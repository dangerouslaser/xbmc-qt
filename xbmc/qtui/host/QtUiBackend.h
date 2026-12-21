/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace KODI::QTUI
{

/*!
 * \brief An item of a container, for labels and conditions used inside item layouts.
 *
 * index is the position in the container's item list; a negative index means
 * no item, and the label or condition is evaluated for the window alone.
 */
struct ItemRef
{
  int containerId{0};
  int index{-1};
};

struct ControlState
{
  bool exists{false};
  bool visible{false};
  bool focused{false};
  bool enabled{true};
  bool selected{false}; //!< radio button, toggle button, a button drawn as selected; a
                        //!< settings slider: it takes left and right; a text box: in its
                        //!< mono font
  std::string type; //!< as in the skin: "button", "label", "grouplist", ...
  std::string label;
  std::string label2;
  std::string texture; //!< image and multi image controls: the file shown
  //! progress and slider: percent; scroll bar: the part of the list a page shows, percent
  float value{0.0f};
  //! group list and text box: offset in skin pixels; scroll bar: first item shown, percent
  float scroll{0.0f};
  //! Position in the parent group and size, in skin pixels, as guilib has them now.
  float x{0.0f};
  float y{0.0f};
  float width{0.0f};
  float height{0.0f};
  int cursor{-1}; //!< edit: cursor position in label2, in characters; -1 if guilib draws none
  bool cursorShown{false}; //!< edit: the blinking cursor is in its shown phase
  std::string hint; //!< edit: shown in place of an empty label2 while not focused
  uint32_t color{0}; //!< colour button: the colour it shows, 0xAARRGGBB
  //! label: the characters [start, end) drawn in the text colour, the rest dimmed; none if equal
  int highlightStart{0};
  int highlightEnd{0};

  bool operator==(const ControlState&) const = default;
};

struct WindowState
{
  bool exists{false};
  //! Position of the window's controls, origins applied, and size, in skin pixels.
  float x{0.0f};
  float y{0.0f};
  float width{0.0f};
  float height{0.0f};

  bool operator==(const WindowState&) const = default;
};

struct ContainerState
{
  bool exists{false};
  bool focused{false};
  int itemCount{0};
  int offset{0}; //!< first row or column shown, as guilib counts it
  int cursor{0}; //!< focused slot, relative to offset
  float scroll{0.0f}; //!< scroll position in skin pixels
  uint32_t generation{0}; //!< changes whenever the list of items does

  bool operator==(const ContainerState&) const = default;
};

struct ChildInfo
{
  int id{0};
  std::string type;

  bool operator==(const ChildInfo&) const = default;
};

struct Image
{
  int width{0};
  int height{0};
  std::vector<uint8_t> bgra; //!< straight alpha, rows top first
};

//! A directory shown by a native window, as a container's <content> element gives it.
struct ListSpec
{
  std::string path; //!< videodb://, library://, addons://, favourites://, a playlist, a folder ...
  std::string target; //!< window that opens folders, e.g. "videos"; empty: the path's own
  std::string sortBy; //!< as <content sortby>: "title", "random", "lastplayed", ...
  std::string sortOrder; //!< "ascending" or "descending"
  std::string browse; //!< as <content browse>: "auto", "always", "never"
  int limit{0}; //!< 0: no limit

  bool operator==(const ListSpec&) const = default;
};

struct ListState
{
  uint32_t generation{0}; //!< 0 until the first fetch is done, then changes with the items
  bool updating{false};

  bool operator==(const ListState&) const = default;
};

// Fields of an item, as list rows, MediaItem and the playing item carry them:
// X(name, type, initial value), type String, Bool, Int or Number. Rows carry the row
// fields; a full item (ItemData) carries the detail fields too.
#define QTUI_ROW_FIELDS(X) \
  X(label, String, ) \
  X(label2, String, ) \
  X(path, String, ) \
  X(isFolder, Bool, false) \
  X(isParentFolder, Bool, false) \
  X(mediaType, String, ) /* ListItem.DBType: movie, tvshow, season, episode, album, ... */ \
  X(dbId, Int, -1) \
  X(title, String, ) \
  X(tvShowTitle, String, ) \
  X(year, Int, 0) \
  X(season, Int, -1) \
  X(episode, Int, -1) \
  X(rating, Number, 0.0f) \
  X(duration, Int, 0) /* seconds */ \
  X(playCount, Int, 0) \
  X(totalEpisodes, Int, 0) /* a show's or season's; a set's films */ \
  X(watchedEpisodes, Int, 0) \
  X(resumePercent, Number, 0.0f) \
  X(isPlaying, Bool, false) \
  X(isSelected, Bool, false) /* chosen in a select dialog */ \
  /* guide programmes */ \
  X(channelName, String, ) \
  X(channelNumber, String, ) \
  X(episodeName, String, ) \
  X(startTime, Time, 0) /* ms since the epoch */ \
  X(endTime, Time, 0) \
  X(timerState, String, ) /* scheduled, recording, conflict, disabled, error; empty: no timer */ \
  X(hasRecording, Bool, false) \
  X(isNew, Bool, false) \
  X(isPlayable, Bool, false) \
  /* timers; a recording has the programme's fields, timerState "recording" while it records */ \
  X(isRule, Bool, false) /* a timer rule: a folder of the timers it scheduled */ \
  X(status, String, ) /* a timer's state, in Kodi's words */ \
  X(summary, String, ) /* a timer's days and times, in Kodi's words */ \
  X(timerType, String, )

// Formatted as Kodi's ListItem labels format them, spoiler rules applied.
#define QTUI_DETAIL_FIELDS(X) \
  X(originalTitle, String, ) \
  X(plot, String, ) \
  X(plotOutline, String, ) \
  X(tagline, String, ) \
  X(genre, String, ) \
  X(director, String, ) \
  X(writer, String, ) \
  X(studio, String, ) \
  X(country, String, ) \
  X(mpaa, String, ) \
  X(premiered, String, ) \
  X(set, String, ) \
  X(trailer, String, ) \
  X(userRating, Int, 0) \
  X(votes, Int, 0) \
  X(videoResolution, String, ) \
  X(videoCodec, String, ) \
  X(videoAspect, String, ) \
  X(hdrType, String, ) \
  X(audioCodec, String, ) \
  X(audioChannels, String, ) \
  X(audioLanguage, String, ) \
  X(subtitleLanguage, String, ) \
  X(artist, String, ) \
  X(album, String, ) \
  X(trackNumber, Int, 0)

#define QTUI_ITEM_String std::string
#define QTUI_ITEM_Bool bool
#define QTUI_ITEM_Int int
#define QTUI_ITEM_Number float
#define QTUI_ITEM_Time int64_t
#define QTUI_ITEM_MEMBER(name, type, init) QTUI_ITEM_##type name{init};

//! art type -> image URL as LoadImage() takes it: poster, fanart, thumb, icon, landscape, ...
using ItemArt = std::vector<std::pair<std::string, std::string>>;

//! One item of a list, as its row carries it; fields that do not apply keep their initial value.
struct ItemRow
{
  QTUI_ROW_FIELDS(QTUI_ITEM_MEMBER)
  //! Identity across refreshes: "db:<type>:<id>" for library items, else the path.
  std::string key;
  //! poster, thumb, fanart, landscape, clearlogo, banner, icon; with their fallbacks; a
  //! programme's channellogo
  ItemArt art;

  bool operator==(const ItemRow&) const = default;
};

//! An item with every field, and all of its art.
struct ItemData : ItemRow
{
  QTUI_DETAIL_FIELDS(QTUI_ITEM_MEMBER)

  bool operator==(const ItemData&) const = default;
};

struct CastMember
{
  std::string name;
  std::string role;
  std::string thumb;

  bool operator==(const CastMember&) const = default;
};

struct StreamInfo
{
  std::string codec;
  std::string language;
  int channels{0}; //!< audio
  int width{0}; //!< video
  int height{0};
  float aspect{0.0f};
  std::string hdrType;

  bool operator==(const StreamInfo&) const = default;
};

//! What an item's details have that its fields do not, read from the library on request.
struct ItemDetails
{
  std::vector<CastMember> cast;
  std::vector<StreamInfo> video;
  std::vector<StreamInfo> audio;
  std::vector<StreamInfo> subtitles;
  std::vector<std::string> versions; //!< names of the item's versions, if it has more than one

  bool operator==(const ItemDetails&) const = default;
};

//! A row whose item changed in place, in the list state of \p generation.
struct RowUpdate
{
  int handle{-1};
  uint32_t generation{0};
  int row{0};
  ItemRow item;
};

//! A view of a media window: one of the skin's containers that can show its items.
struct ViewInfo
{
  int id{0}; //!< the container's id
  std::string type; //!< "list", "icon", "wide", "info", "biginfo", ...
  std::string label;

  bool operator==(const ViewInfo&) const = default;
};

//! Where a media window went when it showed another directory.
enum class Navigation
{
  Jump, //!< elsewhere: a new start path, a search, history
  Down, //!< into a folder of the last directory
  Up, //!< to a parent of the last directory
};

/*!
 * \brief Where a window went from directory \p from to \p to, both without options but an
 * add-on's; \p history, the directories it could go back to from \p from.
 */
inline Navigation NavigationOf(const std::string& from,
                               const std::string& to,
                               const std::vector<std::string>& history = {})
{
  // a movie set is a folder of the movie lists it is grouped into
  const std::string movies = "videodb://movies/";
  const std::string sets = movies + "sets/";
  const auto isSet = [&sets](const std::string& path)
  { return path.starts_with(sets) && path.size() > sets.size(); };
  // the Videos menu lists Kodi's other roots; the sources list holds the
  // sources, whose paths are their own
  const auto isMenu = [](const std::string& path) { return path == "library://video/"; };
  const auto isSources = [](const std::string& path) { return path.starts_with("sources://"); };
  const auto isFiles = [](const std::string& path)
  {
    for (const char* scheme : {"videodb://", "library://", "addons://", "sources://", "plugin://"})
    {
      if (path.starts_with(scheme))
        return false;
    }
    return true;
  };
  // an add-on's directories are its own, not each other's prefixes
  const auto addon = [](const std::string& path)
  { return path.starts_with("plugin://") ? path.substr(0, path.find_first_of("/?", 9)) : ""; };
  const auto under = [&](const std::string& parent, const std::string& child)
  {
    return child.starts_with(parent) || (isSet(child) && parent.starts_with(movies) && !isSet(parent)) ||
           (isMenu(parent) && !child.starts_with("library://")) ||
           (isSources(parent) && isFiles(child)) ||
           (parent.starts_with("addons://") && child.starts_with("plugin://"));
  };
  if (from.empty())
    return Navigation::Jump;
  if (!addon(from).empty() && addon(from) == addon(to))
    return std::ranges::find(history, to) != history.end() ? Navigation::Up : Navigation::Down;
  if (under(from, to))
    return Navigation::Down;
  if (under(to, from))
    return Navigation::Up;
  return Navigation::Jump;
}

//! The first row of the rows whose sort label starts with a letter, as Kodi's letter jumps go.
struct LetterInfo
{
  std::string letter;
  int row{0};

  bool operator==(const LetterInfo&) const = default;
};

//! A way a media window can sort its directory.
struct SortInfo
{
  int method{0}; //!< the SortBy value
  std::string label;

  bool operator==(const SortInfo&) const = default;
};

enum class SortDirection
{
  None, //!< the sort has no order to turn around
  Ascending,
  Descending,
};

//! What a native view asks of a media window, as the controls of its side menu would.
enum class MediaCommand
{
  Sort, //!< sort by MediaWindowState::sorts[value]
  Order, //!< turn the order of the sort around
  View, //!< show the view of id value; the window keeps it for the content
  Watched, //!< go on to the next watched mode
  Filter, //!< show the items whose labels have text in them
  OpenFilter, //!< open the window's filter: its filter dialog, or else the keyboard
  Search, //!< open the window's search
  //! a PVR search window's guide search for text, with value's SEARCH_* options; without text,
  //! the keyboard asks for it
  SearchGuide,
};

//! A guide search's options; a PVR search window shows its search as the properties
//! "searchterm" (none before the first search) and "searchoptions"
constexpr int SEARCH_DESCRIPTION = 1; //!< in the plot too
constexpr int SEARCH_IGNORE_FINISHED = 2; //!< not programmes that have ended
constexpr int SEARCH_IGNORE_RECORDINGS = 4; //!< not those being recorded

//! A media window (videos, music, programs, ...) as its controller last showed it.
struct MediaWindowState
{
  ListState list; //!< the rows: those of the items the window's view was last given
  std::string path;
  std::string directory; //!< path without its options
  //! The directories Back goes up through, without options, the nearest last: Kodi's history
  std::vector<std::string> history;
  std::string label; //!< the folder's name, as Container.FolderName
  std::string content; //!< as Container.Content: "movies", "tvshows", ... or empty
  ItemArt art;
  std::vector<std::pair<std::string, std::string>> properties;
  //! The selected row; set by the window, or by SelectMediaItem()
  int selected{-1};
  //! Changes whenever the window sets the selection itself
  uint32_t selectSequence{0};
  ViewInfo view; //!< the view shown; id 0 if none
  std::vector<ViewInfo> views; //!< the views the content allows, in the window's order
  //! The window is fetching a directory, and still shows the last one; CancelMediaLoad() stops it
  bool loading{false};
  //! The directory the fetch goes to, without options; empty while it fetches the one shown
  std::string loadingPath;
  Navigation loadingNavigation{Navigation::Jump}; //!< where loadingPath is from the one shown
  //! Changes whenever the window shows another directory; navigation says where it went
  uint32_t navigationSequence{0};
  Navigation navigation{Navigation::Jump};
  std::vector<LetterInfo> letters;
  std::vector<SortInfo> sorts; //!< the ways the directory can be sorted
  int sort{-1}; //!< the one it is sorted by, in sorts
  SortDirection order{SortDirection::None};
  //! The watched mode's name ("All", "Unwatched", ...), empty if the window has none
  std::string watched;
  std::string filter; //!< the text the items are filtered by

  bool operator==(const MediaWindowState&) const = default;
};

// State model: application state native windows follow, sent as changes once per frame.

//! Groups of state; bits of StateBatch::changed and of IBackend::SubscribeState().
enum StateDomain : uint32_t
{
  STATE_WINDOWS = 1u << 0, //!< active window, dialogs, watched windows
  STATE_WINDOW_PROPERTIES = 1u << 1, //!< watched window properties
  STATE_SKIN = 1u << 2, //!< watched skin settings, theme
  STATE_LIBRARY = 1u << 3,
  STATE_CLOCK = 1u << 4, //!< wall clock, minute by minute
  STATE_CLOCK_SECONDS = 1u << 5, //!< subscribed: the clock goes second by second
  STATE_WEATHER = 1u << 6, //!< subscribed: weather is fetched and refreshed
  STATE_SYSTEM = 1u << 7,
  STATE_ADDONS = 1u << 8, //!< watched add-ons
  STATE_VOLUME = 1u << 9,
  STATE_PLAYER = 1u << 10,
  STATE_PLAYBACK_CLOCK = 1u << 11, //!< subscribed: playback time is sampled
  STATE_PLAYING_ITEM = 1u << 12,
  STATE_LISTS = 1u << 13, //!< open lists
  STATE_SETTINGS = 1u << 14, //!< watched settings
  STATE_ITEMS = 1u << 15, //!< rows changed in place, item details loaded
  STATE_MEDIA_WINDOW = 1u << 16, //!< open media windows
  STATE_PLAYER_DETAILS = 1u << 17, //!< chapters, streams, the playing streams' facts, live TV
  STATE_TV = 1u << 18, //!< open TV channel lists and their guides
  STATE_SUBTITLES = 1u << 19, //!< the subtitles over full-screen video
};

//! Keyed state a native window asks for; followed by the backend once watched.
enum class StateKeyKind
{
  SkinBool, //!< Skin.HasSetting(key)
  SkinString, //!< Skin.String(key)
  WindowProperty, //!< Window(window).Property(key)
  Addon, //!< add-on id
  Window, //!< window name or id, as Window.IsActive() takes it
  WeatherData, //!< Weather.Data(key)
  Setting, //!< a setting of the application by id, as System.GetBool(id) takes it
};

struct StateKey
{
  StateKeyKind kind{StateKeyKind::SkinBool};
  std::string window; //!< WindowProperty only: window name or id
  std::string key;

  bool operator==(const StateKey&) const = default;
};

struct WindowsState
{
  int active{0}; //!< the active window's id
  std::string activeName; //!< its name, e.g. "home", as Window.IsActive() takes it
  std::vector<int> dialogs; //!< running dialogs, in render order
  bool modalDialog{false}; //!< System.HasActiveModalDialog
  bool visibleModalDialog{false}; //!< System.HasVisibleModalDialog

  bool operator==(const WindowsState&) const = default;
};

struct WindowStatus
{
  bool active{false}; //!< Window.IsActive
  bool visible{false}; //!< Window.IsVisible
  bool topmost{false}; //!< Window.IsDialogTopmost

  bool operator==(const WindowStatus&) const = default;
};

struct AddonStatus
{
  bool installed{false}; //!< System.HasAddon
  bool enabled{false}; //!< System.AddonIsEnabled
  std::string name;
  std::string version;
  std::string icon;

  bool operator==(const AddonStatus&) const = default;
};

enum class SettingKind
{
  None, //!< no such setting
  Bool,
  Int,
  Number,
  String,
  List,
  Action,
};

struct SettingInfo
{
  SettingKind kind{SettingKind::None};
  bool enabled{false};
  bool visible{false};

  bool operator==(const SettingInfo&) const = default;
};

//! A watched value; the variant that applies to its kind is set.
struct StateValue
{
  StateKey key;
  bool boolValue{false}; //!< SkinBool; Setting of type Bool
  //! SkinString, WindowProperty, WeatherData; Setting: its value as the settings write it
  std::string stringValue;
  bool exists{false}; //!< WindowProperty: set on the window
  WindowStatus window; //!< Window
  AddonStatus addon; //!< Addon
  SettingInfo setting; //!< Setting
};

struct SkinState
{
  std::string theme; //!< "SKINDEFAULT" for none
  std::string colors;
  std::string aspectRatio;

  bool operator==(const SkinState&) const = default;
};

struct LibraryState
{
  bool known{false}; //!< false until the database was asked
  bool hasMovies{false};
  bool hasMovieSets{false};
  bool hasTvShows{false};
  bool hasMusicVideos{false};
  bool hasMusic{false};
  bool hasSingles{false};
  bool hasCompilations{false};
  bool hasBoxsets{false};
  bool scanningVideo{false};
  bool scanningMusic{false};

  bool operator==(const LibraryState&) const = default;
};

struct ClockState
{
  int64_t epochMs{0}; //!< the wall clock, at minute or second resolution
  std::string time; //!< System.Time: regional format, no seconds
  std::string timeSeconds; //!< regional format with seconds; set while subscribed
  std::string date; //!< System.Date: regional long date
  std::string shortDate; //!< regional short date
  //! The region's formats as Kodi's CDateTime takes them: "h:mm:ss xx", "DD/MM/YYYY"
  std::string timeFormat;
  std::string dateFormat; //!< short
  std::string am; //!< the meridiem symbols that "xx" stands for
  std::string pm;

  bool operator==(const ClockState&) const = default;
};

struct WeatherState
{
  bool fetched{false}; //!< Weather.IsFetched
  bool updating{false};
  std::string provider; //!< Weather.Plugin: the weather add-on's id
  std::string location;
  std::string lastUpdated;
  std::string condition;
  std::string temperature;
  std::string feelsLike;
  std::string humidity;
  std::string wind;
  std::string icon; //!< the condition's image, as a texture source
  std::string fanartCode;

  bool operator==(const WeatherState&) const = default;
};

struct SystemState
{
  std::string profileName;
  std::string profileThumb;
  bool hasPvrClient{false}; //!< System.HasPVRAddon
  bool discPresent{false}; //!< System.HasMediaDVD
  std::string discLabel; //!< System.DVDLabel

  bool operator==(const SystemState&) const = default;
};

struct VolumeState
{
  float level{1.0f}; //!< 0..1
  bool muted{false};

  bool operator==(const VolumeState&) const = default;
};

struct PlayerState
{
  bool active{false}; //!< Player.HasMedia
  bool paused{false}; //!< Player.Paused
  bool hasVideo{false};
  bool hasAudio{false};
  bool hasGame{false};
  bool isRemote{false};
  bool isLive{false};
  bool caching{false};
  bool canSeek{false};
  bool canPause{false};
  float speed{0.0f}; //!< 1 is normal; 0 while paused or stopped
  float tempo{1.0f};
  //! Player.Seeking: a seek step is being gathered (seekStep) or the player is seeking
  bool seeking{false};
  int seekStep{0}; //!< Player.SeekStepSize: seconds the gathered step goes, signed
  int cacheLevel{0}; //!< Player.CacheLevel: percent of the cache filled, while caching
  //! When playback will end at the speed it goes now (in real time while paused or
  //! rewinding), in the regional time format; to the minute
  std::string endTime;
  //! Player.ShowInfo: Kodi shows the player's information, as for a while after a channel switch
  bool showInfo{false};
  //! PVR.ChannelNumberInput: the channel number being typed
  std::string channelInput;
  //! The id of the last PlayerCommand applied; kept while nothing plays
  uint32_t command{0};

  bool operator==(const PlayerState&) const = default;
};

//! A chapter of what plays.
struct ChapterInfo
{
  std::string name;
  int64_t startMs{0};
  //! The image of the chapter's start, extracted when first asked for; empty when the
  //! setting myvideos.extractchapterthumbs is off
  std::string thumb;

  bool operator==(const ChapterInfo&) const = default;
};

//! An audio or subtitle stream of what plays, as the player lists it.
struct PlayerStream
{
  int id{-1}; //!< the player's index of the stream, as commands take it
  std::string name;
  std::string language; //!< the language's name, as Kodi's stream lists show it
  std::string codec;
  int channels{0}; //!< audio
  bool forced{false}; //!< subtitles
  bool external{false}; //!< subtitles: a file of its own

  bool operator==(const PlayerStream&) const = default;
};

//! The channel and programme of live TV or radio that plays.
struct LiveState
{
  std::string channelName;
  std::string channelNumber;
  std::string channelIcon;
  std::string title; //!< the programme on now
  int64_t startEpochMs{0}; //!< its start and end on the wall clock; 0 if unknown
  int64_t endEpochMs{0};
  std::string nextTitle;
  int64_t nextStartEpochMs{0};
  int64_t nextEndEpochMs{0};
  //! The channel in the group it plays from, as that group's directory lists it
  std::string channelPath;
  bool hasTeletext{false};
  bool recording{false}; //!< PVR.IsRecordingPlayingChannel
  bool canRecord{false}; //!< PVR.CanRecordPlayingChannel
  bool timeshift{false}; //!< PVR.IsTimeShift

  bool operator==(const LiveState&) const = default;
};

//! What plays beyond PlayerState: read when playback starts and when its streams change.
struct PlayerDetails
{
  std::vector<ChapterInfo> chapters; //!< in the order they play
  //! in the order Kodi's stream lists show them
  std::vector<PlayerStream> audioStreams;
  int audioStream{-1}; //!< id of the one playing
  std::vector<PlayerStream> subtitleStreams;
  int subtitleStream{-1}; //!< id of the one chosen
  bool subtitlesOn{false};
  // The streams playing, as the VideoPlayer.* labels give them
  int videoWidth{0};
  int videoHeight{0};
  std::string videoCodec;
  std::string hdrType; //!< "dolbyvision", "hdr10", "hdr10plus", "hlg"; empty for SDR
  float videoAspect{0.0f};
  std::string audioCodec;
  int audioChannels{0};
  std::string audioLanguage;
  bool hasMenu{false}; //!< VideoPlayer.HasMenu: a disc menu can be shown
  int playlistPosition{0}; //!< 1-based position in the playing playlist; 0 if none
  int playlistLength{0};
  LiveState live; //!< while PlayerState::isLive

  bool operator==(const PlayerDetails&) const = default;
};

//! What a native window asks the player to do; see IBackend::SendPlayerCommand().
enum class PlayerCommandKind
{
  PlayPause, //!< as PlayerControl(Play): pause, resume, or back to normal speed
  Stop,
  SeekTo, //!< to time value, in ms
  SeekBy, //!< by value ms
  Chapter, //!< to the start of chapter value, an index in PlayerDetails::chapters
  AudioStream, //!< play the audio stream of id value
  Subtitle, //!< show the subtitle stream of id value; -1 hides subtitles
  Speed, //!< play at speed (1 is normal)
  Next, //!< as PlayerControl(Next)
  Previous, //!< as PlayerControl(Previous)
  //! keep subtitles above scene y value (of 1080) while the OSD or the seek bar is up; -1: no
  //! need. The player's own position comes back when neither is up.
  SubtitleLimit,
};

//! A channel of a TV or radio channel group.
struct TvChannel
{
  int64_t key{0}; //!< the channel's client and its unique id there; stable across reads
  std::string number; //!< as Kodi shows it: "105", "4.1"
  std::string name;
  std::string icon; //!< a texture source; empty if none
  bool archive{false}; //!< catchup: programmes that have ended may be played
  bool recording{false};

  bool operator==(const TvChannel&) const = default;
};

struct TvGroup
{
  int id{0};
  std::string name;
  int count{0}; //!< its channels

  bool operator==(const TvGroup&) const = default;
};

//! The channel groups of TV or radio, and the channels of the one shown.
struct TvState
{
  std::vector<TvGroup> groups; //!< those not hidden, in Kodi's order
  int group{-1}; //!< the id of the group channels are of
  std::vector<TvChannel> channels;
  int64_t playing{0}; //!< the key of the channel that plays; 0 if none
  //! An enabled client has them, so their windows are there.
  bool recordings{false};
  bool timers{false};
  //! The time Kodi's guide window spans (ms since the epoch): its programmes', within the days
  //! it shows before and after now
  int64_t guideStart{0};
  int64_t guideEnd{0};
  //! Counts the times Navigate... was chosen in a guide's menu (TvAction::GuideMenu)
  unsigned int navigations{0};
  //! The date last given in TvAction::PickDate's input, at the programme's time of day, and a
  //! count of those given
  int64_t pickedDate{0};
  unsigned int picks{0};

  bool operator==(const TvState&) const = default;
};

struct TvProgramme
{
  unsigned int id{0}; //!< unique among the channel's programmes
  int64_t start{0}; //!< ms since the epoch
  int64_t end{0};
  std::string title;
  std::string episode; //!< the episode's name
  std::string plot;
  std::string genre;
  bool playable{false}; //!< it has ended and Kodi can play it (catchup)
  bool timer{false}; //!< a recording or reminder is set for it

  bool operator==(const TvProgramme&) const = default;
};

//! A channel's programmes in the time a guide asked for.
struct TvGuide
{
  int64_t channel{0}; //!< its key
  std::vector<TvProgramme> programmes; //!< those overlapping the time asked for, by start
};

//! What Kodi does with a channel, or with one of its programmes.
enum class TvAction
{
  Select, //!< as Kodi's guide or channels window does on select (epg.selectaction)
  Switch, //!< switch to the channel
  Info, //!< the programme's information, or the channel's guide
  ContextMenu,
  //! The context menu as Kodi's guide window has it: Navigate... after the item's entries
  GuideMenu,
  //! Kodi's date input, from the programme's start (now for a channel), for a date to go to
  PickDate,
  Record, //!< add or remove the programme's timer, as Kodi's guide does on Record
  TimerRule, //!< add a timer rule for the programme, as Kodi's guide does
  Hide, //!< hide the channel, as Kodi's channels window does on Delete
};

struct PlayerCommand
{
  uint32_t id{0}; //!< given by the scene, increasing; PlayerState::command reports it applied
  PlayerCommandKind kind{PlayerCommandKind::PlayPause};
  int64_t value{0};
  float speed{1.0f};
};

/*!
 * \brief A sample of playback time, from which the host derives the time of any frame:
 * time = clamp(timeMs + (now - sampledAt) * rate, minMs, maxMs).
 */
struct PlaybackSample
{
  int64_t timeMs{0};
  int64_t totalMs{0};
  int64_t minMs{0}; //!< where a live stream's timeshift buffer begins
  int64_t maxMs{0};
  //! Time 0 on the wall clock, for a stream that has one (live TV); 0 otherwise
  int64_t originEpochMs{0};
  int64_t sampledAt{0}; //!< in the clock of CQtUiHost::Frame()'s nowMs
  double rate{0.0}; //!< playback ms per ms: speed times tempo, 0 while paused or caching
  //! Changes where playback jumped (a seek, a new item): the host does not ease into it
  uint32_t jump{0};
  //! Read with the sample, at most a few times a second: what is cached, up to where
  int64_t cachedMs{0};

  bool operator==(const PlaybackSample&) const = default;
};

//! How a subtitle looks; made once for each change and shared by the frames that show it.
struct SubtitleLook
{
  //! A glyph of an atlas, at x, y in pixels of the subtitle's frame; r, g, b, a not premultiplied.
  struct Glyph
  {
    int u, v, x, y, width, height;
    uint8_t r, g, b, a;
  };
  struct Atlas
  {
    int width{0};
    int height{0};
    const uint8_t* alpha{nullptr}; //!< width x height coverage
    std::vector<Glyph> glyphs;
  };

  std::shared_ptr<const void> owner; //!< keeps the pixels alive
  std::vector<Atlas> atlases; //!< text
  //! An image: width x height premultiplied 0xAARRGGBB pixels
  int width{0};
  int height{0};
  const uint32_t* argb{nullptr};
};

//! The subtitles over full-screen video, placed in pixels of a screen of screenWidth x
//! screenHeight.
struct SubtitleState
{
  struct Placed
  {
    std::shared_ptr<const SubtitleLook> look;
    //! An image: its rectangle. Text: where the frame's origin is, and one of its pixels' size.
    float x{0};
    float y{0};
    float width{0};
    float height{0};

    bool operator==(const Placed&) const = default;
  };

  //! The scene draws them; otherwise the application does.
  bool drawn{false};
  float screenWidth{0};
  float screenHeight{0};
  std::vector<Placed> items;

  bool operator==(const SubtitleState&) const = default;
};

//! What changed since the last TakeStateChanges(); a domain's field is valid if its bit is set.
struct StateBatch
{
  uint32_t changed{0};
  WindowsState windows;
  SkinState skin;
  LibraryState library;
  ClockState clock;
  WeatherState weather;
  SystemState system;
  VolumeState volume;
  PlayerState player;
  PlaybackSample playback;
  ItemData playingItem; //!< empty while nothing plays
  PlayerDetails playerDetails; //!< empty while nothing plays
  std::vector<StateValue> values; //!< watched values that changed
  std::vector<std::pair<int, ListState>> lists; //!< open lists whose state changed, by handle
  std::vector<RowUpdate> rows; //!< STATE_ITEMS: rows of open lists that changed in place
  //! STATE_ITEMS: answers to RequestItemDetails(), by request
  std::vector<std::pair<int, ItemDetails>> details;
  //! STATE_MEDIA_WINDOW: open media windows whose state changed, by list handle
  std::vector<std::pair<int, MediaWindowState>> mediaWindows;
  //! STATE_TV: open channel lists whose state changed, by handle
  std::vector<std::pair<int, TvState>> tv;
  //! STATE_TV: programmes of channels a guide asks for, read or changed since, by handle
  std::vector<std::pair<int, TvGuide>> guides;
  SubtitleState subtitles; //!< STATE_SUBTITLES

  void Clear()
  {
    changed = 0;
    values.clear();
    lists.clear();
    rows.clear();
    details.clear();
    mediaWindows.clear();
    tv.clear();
    guides.clear();
  }
};

/*!
 * \brief What the Qt Quick scene asks of the application it draws for.
 *
 * Everything is called on the thread that calls CQtUiHost::Frame(), except
 * LoadImage(), which is called on worker threads.
 *
 * Every method is pure, so that the backend Qt's own thread calls (CServedBackend) forwards
 * each; CBackendDefaults has the defaults.
 */
class IBackend
{
public:
  virtual ~IBackend() = default;

  //! \return a handle for GetBool(); the same expression and window give the same handle
  virtual int RegisterBool(int windowId, const std::string& expression) = 0;
  virtual bool GetBool(int handle, const ItemRef& item) = 0;

  //! \param label a skin label, with $INFO, $VAR, $LOCALIZE and the like unresolved
  virtual int RegisterLabel(int windowId,
                            const std::string& label,
                            const std::string& fallback) = 0;
  /*!
   * \brief As RegisterLabel(), for a label naming an image (a texture's source):
   * GetLabel() then resolves it as guilib does for image controls, preferring
   * art and icons.
   */
  virtual int RegisterImage(int windowId,
                            const std::string& label,
                            const std::string& fallback) = 0;
  virtual std::string GetLabel(int handle, const ItemRef& item) = 0;
  /*!
   * \brief As GetLabel(), into \p label.
   * \param stamp kept with \p label, 0 at first: lets the backend skip the work while the label
   * cannot have changed, as for an item whose information is unchanged
   * \return true if \p label changed
   */
  virtual bool UpdateLabel(int handle,
                           const ItemRef& item,
                           std::string& label,
                           uint64_t& stamp) = 0;

  virtual ControlState GetControl(int windowId, int controlId) = 0;
  virtual WindowState GetWindow(int windowId) = 0;
  virtual ContainerState GetContainer(int windowId, int controlId) = 0;

  //! The controls directly inside a group, for groups filled at run time.
  virtual std::vector<ChildInfo> GetChildren(int windowId, int groupId) = 0;

  //! \return ARGB, or 0 if the skin has no colour of that name
  virtual uint32_t GetColor(const std::string& name) = 0;

  /*!
   * \brief Load a texture as the skin names it: a file of the skin's media, a
   * special:// or image:// URL, or a path.
   * \param maxWidth,maxHeight the largest size wanted; 0 for the texture's own
   */
  virtual bool LoadImage(const std::string& url, int maxWidth, int maxHeight, Image& image) = 0;

  // Native windows. Lists are fetched asynchronously; a list's rows are the
  // items its last GetListItems() returned, changed in place by StateBatch::rows.

  //! \return a handle, or -1 if the list cannot be shown
  virtual int OpenList(int windowId, const ListSpec& spec) = 0;
  /*!
   * \brief If an answer now would wait for the application's next rendezvous, takes \p work to
   * run at the start of that rendezvous instead.
   * \return false if calls are answered now
   */
  virtual bool Later(std::function<void()> work) = 0;
  virtual void CloseList(int handle) = 0;
  //! Fetches the items of the list's state that StateBatch::lists last carried.
  virtual std::vector<ItemRow> GetListItems(int handle) = 0;
  //! The row's item with every field.
  virtual bool GetListItem(int handle, int row, ItemData& item) = 0;
  //! \param label an info label for the row's item: "ListItem.Studio" or "$INFO[ListItem.Studio]"
  virtual std::string GetListItemLabel(int handle, int row, const std::string& label) = 0;
  //! Do what \p action (an action id, see TranslateAction()) does to the row's item. For a
  //! container's row, ACTION_NOOP only selects it.
  virtual bool DoListItemAction(int handle, int row, int action) = 0;
  //! \return the id of an action by its name in Kodi's keymaps ("select", "info", ...); 0 if none
  virtual int TranslateAction(const std::string& name) = 0;
  /*!
   * \brief Read a library item's details off the frame path.
   * \return a request id for StateBatch::details, or 0 if the item has none
   */
  virtual int RequestItemDetails(const std::string& mediaType, int dbId) = 0;

  /*!
   * \brief Follow a media window: its items are the rows of the returned list handle, which
   * CloseList() closes. Item actions act through the window, as its view would.
   * \return a list handle, or -1 if the window is not a media window
   */
  virtual int OpenMediaWindow(int windowId) = 0;
  //! Move the media window's selection to the row, as the user moves it.
  virtual void SelectMediaItem(int handle, int row) = 0;
  //! Stop the directory fetch of a loading media window; it stays in the directory it shows.
  virtual void CancelMediaLoad(int handle) = 0;
  /*!
   * \brief Let the media window's view handle an action on its own list: a letter jump (next and
   * previous letter, SMS keys, a typed character in \p text), which moves the selection.
   */
  virtual void SendMediaAction(int handle, int action, const std::string& text) = 0;
  //! Sort, filter, switch views in the media window, as its side menu does (MediaCommand).
  virtual void SendMediaCommand(int handle,
                                MediaCommand command,
                                int value,
                                const std::string& text) = 0;

  /*!
   * \brief Follow items of a window as it keeps them: control 0, its own item (what ListItem
   * means in it, a dialog's item); else the items its container \p controlId was given.
   * CloseList() closes the list. The row actions of a container select the row in it and do
   * what the container does with the action.
   * \return a list handle, or -1 if there is no such window
   */
  virtual int OpenWindowItems(int windowId, int controlId) = 0;
  //! Send the window a click from its control, as the control would; posted, as clicks are.
  virtual void ClickControl(int windowId, int controlId) = 0;
  /*!
   * \brief Focus the window's control and hand it \p action (an action id, see
   * TranslateAction()), as guilib hands a key to the control it has focused; posted. Nothing
   * for a control that is disabled or not visible. Left and right step a spin control as its
   * arrows do; ACTION_NOOP only focuses it. KEY_UNICODE carries the first character of \p text.
   */
  virtual void DoControlAction(int windowId,
                               int controlId,
                               int action,
                               const std::string& text) = 0;

  /*!
   * \brief Follow the channel groups of TV (or radio) and the channels of the group shown
   * (STATE_TV). It starts on the group Kodi's channel windows show.
   * \return a handle for the calls below, or -1 if there is no PVR
   */
  virtual int OpenTv(bool radio) = 0;
  virtual void CloseTv(int handle) = 0;
  //! Show the group's channels; Kodi's channel windows show it from then on too.
  virtual void SetTvGroup(int handle, int groupId) = 0;
  /*!
   * \brief The programmes of these channels between \p from and \p to (ms since the epoch),
   * in later batches (StateBatch::guides), and again whenever they change. Replaces what the
   * handle asked for before. Never waits: the guide is read off the frame path.
   */
  virtual void WantTvGuide(int handle,
                           const std::vector<int64_t>& channels,
                           int64_t from,
                           int64_t to) = 0;
  //! Act on a channel, or on its programme \p programme (0: the channel); posted, as clicks are.
  virtual void ActOnTv(int handle, int64_t channel, unsigned int programme, TvAction action) = 0;

  //! Run a built-in such as "ActivateWindow(Videos,videodb://movies/titles/,return)".
  virtual bool ExecuteBuiltin(int windowId, const std::string& builtin) = 0;
  //! A condition with the skin's expressions ($EXP[name]) put in, as the skin's XML gets them.
  virtual std::string ExpandCondition(const std::string& condition) = 0;
  //! Set a setting of the application from its value as text, as StateValue carries it.
  virtual bool SetSetting(const std::string& id, const std::string& value) = 0;
  virtual std::string Localize(int id) = 0;
  //! Every string Localize() answers, with its id; they change only with the language, and the
  //! application reloads the skin for a new one.
  virtual std::vector<std::pair<int, std::string>> GetStrings() = 0;

  // State model. The backend reads the application's state only where it changed, and
  // only for domains that are always followed or subscribed, and for watched keys.

  /*!
   * \brief The domains the scene uses now, among those that are read only while used
   * (STATE_CLOCK_SECONDS, STATE_WEATHER, STATE_PLAYBACK_CLOCK). The others are always followed.
   */
  virtual void SubscribeState(uint32_t domains) = 0;
  /*!
   * \brief Follow a keyed value from now on: later batches carry it when it changes.
   * \return its value now
   */
  virtual StateValue WatchState(const StateKey& key) = 0;
  /*!
   * \brief Have the player do something. Called on any thread, also while the application's
   * main loop is busy, and never waits: commands are queued and applied on the application's
   * main loop, in order. PlayerState::command reports the last one applied.
   */
  virtual void SendPlayerCommand(const PlayerCommand& command) {}
  /*!
   * \brief Once per frame, before the scene is polled: what changed since the last call.
   * The first call after the backend started (or the skin was loaded) carries every domain.
   * \return false if nothing changed
   */
  virtual bool TakeStateChanges(StateBatch& batch) = 0;
  /*!
   * \brief Where a native window shows the playing video: a rectangle of the scene in device
   * pixels, the picture fitted in it as in full screen; width or height 0 for none. Called on
   * any thread and never waits; the main loop follows the last one given. Kodi composes the
   * video below the scene, so the window leaves the rectangle transparent (or dims it with
   * alpha) and draws nothing there that samples what is behind it.
   */
  virtual void SetVideoArea(int windowId, float x, float y, float width, float height) = 0;
};

//! IBackend with the defaults of a backend that has no native windows or state model.
class CBackendDefaults : public IBackend
{
public:
  int RegisterImage(int windowId, const std::string& label, const std::string& fallback) override
  {
    return RegisterLabel(windowId, label, fallback);
  }
  bool UpdateLabel(int handle, const ItemRef& item, std::string& label, uint64_t& stamp) override
  {
    std::string value = GetLabel(handle, item);
    if (value == label)
      return false;
    label = std::move(value);
    return true;
  }
  WindowState GetWindow(int windowId) override { return {}; }
  int OpenList(int windowId, const ListSpec& spec) override { return -1; }
  bool Later(std::function<void()> work) override { return false; }
  void CloseList(int handle) override {}
  std::vector<ItemRow> GetListItems(int handle) override { return {}; }
  bool GetListItem(int handle, int row, ItemData& item) override { return false; }
  std::string GetListItemLabel(int handle, int row, const std::string& label) override
  {
    return {};
  }
  bool DoListItemAction(int handle, int row, int action) override { return false; }
  int TranslateAction(const std::string& name) override { return 0; }
  int RequestItemDetails(const std::string& mediaType, int dbId) override { return 0; }
  int OpenMediaWindow(int windowId) override { return -1; }
  void SelectMediaItem(int handle, int row) override {}
  void CancelMediaLoad(int handle) override {}
  void SendMediaAction(int handle, int action, const std::string& text) override {}
  void SendMediaCommand(int handle,
                        MediaCommand command,
                        int value,
                        const std::string& text) override
  {
  }
  int OpenWindowItems(int windowId, int controlId) override { return -1; }
  void ClickControl(int windowId, int controlId) override {}
  void DoControlAction(int windowId, int controlId, int action, const std::string& text) override {}
  int OpenTv(bool radio) override { return -1; }
  void CloseTv(int handle) override {}
  void SetTvGroup(int handle, int groupId) override {}
  void WantTvGuide(int handle,
                   const std::vector<int64_t>& channels,
                   int64_t from,
                   int64_t to) override
  {
  }
  void ActOnTv(int handle, int64_t channel, unsigned int programme, TvAction action) override {}
  bool ExecuteBuiltin(int windowId, const std::string& builtin) override { return false; }
  std::string ExpandCondition(const std::string& condition) override { return condition; }
  bool SetSetting(const std::string& id, const std::string& value) override { return false; }
  std::string Localize(int id) override { return {}; }
  //! None: the scene asks Localize() for each string.
  std::vector<std::pair<int, std::string>> GetStrings() override { return {}; }
  void SubscribeState(uint32_t domains) override {}
  StateValue WatchState(const StateKey& key) override
  {
    StateValue value;
    value.key = key;
    return value;
  }
  bool TakeStateChanges(StateBatch& batch) override { return false; }
  void SetVideoArea(int windowId, float x, float y, float width, float height) override {}
};

} // namespace KODI::QTUI

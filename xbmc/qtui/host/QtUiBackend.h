/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <cstdint>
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
  bool selected{false}; //!< radio button, toggle button, or a button drawn as selected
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

//! A snapshot of one item of a list; fields that do not apply are empty or zero.
struct ListItem
{
  std::string label;
  std::string label2;
  std::string path;
  bool isFolder{false};
  std::string mediaType; //!< ListItem.DBType: movie, tvshow, season, episode, album, ...
  std::string title;
  std::string showTitle;
  std::string plot;
  int year{0};
  float rating{0.0f};
  int duration{0}; //!< seconds
  int playCount{0};
  float resumePercent{0.0f};
  int season{-1};
  int episode{-1};
  //! art type -> image URL as LoadImage() takes it: poster, fanart, thumb, icon, landscape, ...
  std::vector<std::pair<std::string, std::string>> art;

  bool operator==(const ListItem&) const = default;
};

enum class ItemAction
{
  Activate, //!< what a click does: play, open or browse
  Play,
  Info,
  ContextMenu,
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

  bool operator==(const PlayerState&) const = default;
};

/*!
 * \brief A sample of playback time, from which the host derives the time of any frame:
 * time = clamp(timeMs + (now - sampledAt) * rate, minMs, maxMs).
 */
struct PlaybackSample
{
  int64_t timeMs{0};
  int64_t totalMs{0};
  int64_t minMs{0};
  int64_t maxMs{0};
  int64_t sampledAt{0}; //!< in the clock of CQtUiHost::Frame()'s nowMs
  double rate{0.0}; //!< playback ms per ms: speed times tempo, 0 while paused or caching

  bool operator==(const PlaybackSample&) const = default;
};

//! The playing item, as Player.Title, Player.Art(...) and friends give it.
struct PlayingItem
{
  std::string title;
  std::string label;
  std::string mediaType; //!< movie, episode, song, channel, ...
  std::string path;
  std::string tvShowTitle;
  std::string artist;
  std::string album;
  int season{-1};
  int episode{-1};
  int year{0};
  std::vector<std::pair<std::string, std::string>> art;

  bool operator==(const PlayingItem&) const = default;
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
  PlayingItem playingItem; //!< empty while nothing plays
  std::vector<StateValue> values; //!< watched values that changed
  std::vector<std::pair<int, ListState>> lists; //!< open lists whose state changed, by handle

  void Clear()
  {
    changed = 0;
    values.clear();
    lists.clear();
  }
};

/*!
 * \brief What the Qt Quick scene asks of the application it draws for.
 *
 * Everything is called on the thread that calls CQtUiHost::Frame(), except
 * LoadImage(), which is called on worker threads.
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
  virtual int RegisterImage(int windowId, const std::string& label, const std::string& fallback)
  {
    return RegisterLabel(windowId, label, fallback);
  }
  virtual std::string GetLabel(int handle, const ItemRef& item) = 0;
  /*!
   * \brief As GetLabel(), into \p label.
   * \param stamp kept with \p label, 0 at first: lets the backend skip the work while the label
   * cannot have changed, as for an item whose information is unchanged
   * \return true if \p label changed
   */
  virtual bool UpdateLabel(int handle, const ItemRef& item, std::string& label, uint64_t& stamp)
  {
    std::string value = GetLabel(handle, item);
    if (value == label)
      return false;
    label = std::move(value);
    return true;
  }

  virtual ControlState GetControl(int windowId, int controlId) = 0;
  virtual WindowState GetWindow(int windowId) { return {}; }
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
  // items its last GetListItems() returned.

  //! \return a handle, or -1 if the list cannot be shown
  virtual int OpenList(int windowId, const ListSpec& spec) { return -1; }
  virtual void CloseList(int handle) {}
  //! Fetches the items of the list's state that StateBatch::lists last carried.
  virtual std::vector<ListItem> GetListItems(int handle) { return {}; }
  //! \param label an info label for the row's item: "ListItem.Studio" or "$INFO[ListItem.Studio]"
  virtual std::string GetListItemLabel(int handle, int row, const std::string& label)
  {
    return {};
  }
  virtual bool DoListItemAction(int handle, int row, ItemAction action) { return false; }

  //! Run a built-in such as "ActivateWindow(Videos,videodb://movies/titles/,return)".
  virtual bool ExecuteBuiltin(int windowId, const std::string& builtin) { return false; }
  //! A condition with the skin's expressions ($EXP[name]) put in, as the skin's XML gets them.
  virtual std::string ExpandCondition(const std::string& condition) { return condition; }
  //! Set a setting of the application from its value as text, as StateValue carries it.
  virtual bool SetSetting(const std::string& id, const std::string& value) { return false; }
  virtual std::string Localize(int id) { return {}; }

  // State model. The backend reads the application's state only where it changed, and
  // only for domains that are always followed or subscribed, and for watched keys.

  /*!
   * \brief The domains the scene uses now, among those that are read only while used
   * (STATE_CLOCK_SECONDS, STATE_WEATHER, STATE_PLAYBACK_CLOCK). The others are always followed.
   */
  virtual void SubscribeState(uint32_t domains) {}
  /*!
   * \brief Follow a keyed value from now on: later batches carry it when it changes.
   * \return its value now
   */
  virtual StateValue WatchState(const StateKey& key)
  {
    StateValue value;
    value.key = key;
    return value;
  }
  /*!
   * \brief Once per frame, before the scene is polled: what changed since the last call.
   * The first call after the backend started (or the skin was loaded) carries every domain.
   * \return false if nothing changed
   */
  virtual bool TakeStateChanges(StateBatch& batch) { return false; }
};

} // namespace KODI::QTUI

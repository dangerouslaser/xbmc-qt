/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "StateTracker.h"

#include "ItemFields.h"

#include "FileItem.h"
#include "GUIInfoManager.h"
#include "GUIUserMessages.h"
#include "LangInfo.h"
#include "ServiceBroker.h"
#include "XBDateTime.h"
#include "addons/AddonEvents.h"
#include "addons/AddonManager.h"
#include "addons/AddonVersion.h"
#include "addons/IAddon.h"
#include "application/Application.h"
#include "application/ApplicationComponents.h"
#include "application/ApplicationPlayer.h"
#include "application/ApplicationVolumeHandling.h"
#include "cores/DataCacheCore.h"
#include "guilib/GUIComponent.h"
#include "guilib/GUIMessage.h"
#include "guilib/GUIWindow.h"
#include "guilib/GUIWindowManager.h"
#include "guilib/guiinfo/GUIInfoProviders.h"
#include "guilib/guiinfo/PlayerGUIInfo.h"
#include "guilib/WindowIDs.h"
#include "imagefiles/ImageFileURL.h"
#include "input/WindowTranslator.h"
#include "interfaces/AnnouncementManager.h"
#include "jobs/JobManager.h"
#include "music/MusicDatabase.h"
#include "music/tags/MusicInfoTag.h"
#include "pvr/PVRManager.h"
#include "pvr/PVRPlaybackState.h"
#include "pvr/channels/PVRChannel.h"
#include "pvr/channels/PVRChannelGroupMember.h"
#include "pvr/epg/EpgInfoTag.h"
#include "qtui/StateHooks.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "settings/lib/Setting.h"
#include "SeekHandler.h"
#include "cores/IPlayer.h"
#include "utils/Variant.h"
#include "video/VideoDatabase.h"
#include "video/VideoInfoTag.h"
#include "video/VideoStreamSelect.h"
#include "weather/WeatherManager.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <limits>
#include <mutex>

using namespace KODI::QTUI;

namespace
{

// Set from any thread, taken once a frame on the GUI thread.
constinit std::atomic<uint32_t> g_dirty{0};
// The domains the backend reads its lists' rows for, taken by it apart from g_dirty; all of
// them at first.
constexpr uint32_t ROW_DOMAINS = STATE_MEDIA_WINDOW | STATE_ITEMS | STATE_PLAYING_ITEM;
constinit std::atomic<uint32_t> g_rowsDirty{ROW_DOMAINS};

constexpr uint32_t ALWAYS_READ = ~(STATE_CLOCK_SECONDS | STATE_PLAYBACK_CLOCK | STATE_LISTS);

// how often what has no event is read again, while it is used
constexpr unsigned int WEATHER_INTERVAL = 60000;
constexpr unsigned int WEATHER_SETTLE_INTERVAL = 1000;
constexpr unsigned int PLAYER_INTERVAL = 1000;
constexpr unsigned int CACHE_INTERVAL = 500;
constexpr unsigned int LIVE_INTERVAL = 30000;
//! After a programme's end, for the EPG's next to have become its now
constexpr int64_t LIVE_SETTLE = 250;
// a playback sample is sent again when the host's extrapolation is off by more
constexpr int64_t PLAYBACK_TOLERANCE = 250;

bool Due(unsigned int now, unsigned int due)
{
  return static_cast<int>(now - due) >= 0;
}

bool Same(const StateValue& a, const StateValue& b)
{
  return a.boolValue == b.boolValue && a.stringValue == b.stringValue && a.exists == b.exists &&
         a.window == b.window && a.addon == b.addon && a.setting == b.setting;
}

uint32_t DomainOf(StateKeyKind kind)
{
  switch (kind)
  {
    case StateKeyKind::SkinBool:
    case StateKeyKind::SkinString:
      return STATE_SKIN;
    case StateKeyKind::WindowProperty:
      return STATE_WINDOW_PROPERTIES;
    case StateKeyKind::Addon:
      return STATE_ADDONS;
    case StateKeyKind::Window:
      return STATE_WINDOWS;
    case StateKeyKind::WeatherData:
      return STATE_WEATHER;
    case StateKeyKind::Setting:
      return STATE_SETTINGS;
  }
  return 0;
}

// the settings the clock and the weather follow
const SettingsContainer FOLLOWED_SETTINGS = {
    CSettings::SETTING_LOCALE_COUNTRY,      CSettings::SETTING_LOCALE_SHORTDATEFORMAT,
    CSettings::SETTING_LOCALE_LONGDATEFORMAT, CSettings::SETTING_LOCALE_TIMEFORMAT,
    CSettings::SETTING_LOCALE_USE24HOURCLOCK, CSettings::SETTING_LOCALE_TEMPERATUREUNIT,
    CSettings::SETTING_WEATHER_ADDON};

SettingKind KindOf(const CSetting& setting)
{
  switch (setting.GetType())
  {
    case SettingType::Boolean:
      return SettingKind::Bool;
    case SettingType::Integer:
      return SettingKind::Int;
    case SettingType::Number:
      return SettingKind::Number;
    case SettingType::String:
      return SettingKind::String;
    case SettingType::List:
      return SettingKind::List;
    case SettingType::Action:
      return SettingKind::Action;
    default:
      return SettingKind::None;
  }
}

} // namespace

void KODI::QTUI::NotifyStateChanged(uint32_t domains)
{
  g_dirty.fetch_or(domains, std::memory_order_relaxed);
  if (domains & ROW_DOMAINS)
    g_rowsDirty.fetch_or(domains & ROW_DOMAINS, std::memory_order_relaxed);
}

uint32_t KODI::QTUI::TakeRowChanges()
{
  return g_rowsDirty.exchange(0, std::memory_order_relaxed);
}

//! What the library has, read by a job: the databases are not asked on the GUI thread.
struct CStateTracker::SLibraryJob
{
  std::atomic<bool> recheck{true};
  std::atomic<bool> running{false};
  std::mutex mutex;
  LibraryState result;
};

CStateTracker::CStateTracker(CGUIWindowManager& windowManager)
  : m_windowManager(windowManager), m_library(std::make_shared<SLibraryJob>())
{
}

CStateTracker::~CStateTracker()
{
  Stop();
}

void CStateTracker::Start()
{
  if (m_started)
    return;
  m_started = true;
  m_all = true;

  if (const auto announcements = CServiceBroker::GetAnnouncementManager())
    announcements->AddAnnouncer(this, ANNOUNCEMENT::Player | ANNOUNCEMENT::Info |
                                          ANNOUNCEMENT::VideoLibrary |
                                          ANNOUNCEMENT::AudioLibrary |
                                          ANNOUNCEMENT::Application | ANNOUNCEMENT::Sources);
  if (const auto settings = CServiceBroker::GetSettingsComponent())
  {
    SettingsContainer ids = FOLLOWED_SETTINGS;
    for (const auto& [id, watched] : m_watched)
      if (watched.key.kind == StateKeyKind::Setting)
        ids.insert(watched.key.key);
    settings->GetSettings()->RegisterCallback(this, ids);
  }
  CServiceBroker::GetAddonMgr().Events().Subscribe(
      this, [](const ADDON::AddonEvent&) { NotifyStateChanged(STATE_ADDONS | STATE_SYSTEM); });
  if (const auto gui = CServiceBroker::GetGUI())
    gui->GetInfoManager().GetInfoProviders().GetPlayerInfoProvider().Events().Subscribe(
        this, [](const KODI::GUILIB::GUIINFO::PlayerShowInfoChangedEvent&)
        { NotifyStateChanged(STATE_PLAYER); });
  m_library->recheck = true;
}

void CStateTracker::Stop()
{
  if (!m_started)
    return;
  m_started = false;

  if (const auto announcements = CServiceBroker::GetAnnouncementManager())
    announcements->RemoveAnnouncer(this);
  if (const auto settings = CServiceBroker::GetSettingsComponent())
    settings->GetSettings()->UnregisterCallback(this);
  if (CServiceBroker::IsServiceManagerUp())
    CServiceBroker::GetAddonMgr().Events().Unsubscribe(this);
  if (const auto gui = CServiceBroker::GetGUI())
    gui->GetInfoManager().GetInfoProviders().GetPlayerInfoProvider().Events().Unsubscribe(this);

  // the info manager forgets them with the skin
  m_infos.clear();
  for (auto& [key, watched] : m_watched)
    watched.info = 0;
}

void CStateTracker::BeginFrame(unsigned int frameTime,
                               const CGUIWindow* activeWindow,
                               const std::vector<CGUIWindow*>& rendered)
{
  m_frameTime = frameTime;

  m_nextWindows.clear();
  m_nextWindows.push_back(activeWindow ? activeWindow->GetID() : WINDOW_INVALID);
  for (CGUIWindow* window : rendered)
  {
    if (window != activeWindow)
      m_nextWindows.push_back(window->GetID() * 2 +
                              (window->IsAnimating(ANIM_TYPE_WINDOW_CLOSE) ? 1 : 0));
  }
  if (m_nextWindows != m_windows)
  {
    m_windows.swap(m_nextWindows);
    m_pending |= STATE_WINDOWS;
  }

  // The player stops before its event comes: a window's video area goes in the first frame
  // without the picture, not after it.
  if (m_sent.player.active &&
      !CServiceBroker::GetAppComponents().GetComponent<CApplicationPlayer>()->IsPlaying())
    m_pending |= STATE_PLAYER;
}

void CStateTracker::OnMessage(const CGUIMessage& message)
{
  switch (message.GetMessage())
  {
    case GUI_MSG_NOTIFY_ALL:
      if (message.GetParam1() == GUI_MSG_WEATHER_FETCHED)
        NotifyStateChanged(STATE_WEATHER);
      else if (message.GetParam1() == GUI_MSG_UPDATE_SOURCES ||
               message.GetParam1() == GUI_MSG_REMOVED_MEDIA)
        NotifyStateChanged(STATE_SYSTEM);
      else if (message.GetParam1() == GUI_MSG_STATE_CHANGED)
        // among others, the seek handler's step
        NotifyStateChanged(STATE_PLAYER);
      else if (message.GetParam1() == GUI_MSG_UPDATE_ITEM ||
               message.GetParam1() == GUI_MSG_REFRESH_THUMBS ||
               message.GetParam1() == GUI_MSG_REFRESH_LIST)
        NotifyStateChanged(STATE_ITEMS);
      break;
    case GUI_MSG_PLAYBACK_STARTED:
    case GUI_MSG_PLAYBACK_AVSTARTED:
    case GUI_MSG_PLAYBACK_SEEKED:
    case GUI_MSG_PLAYBACK_STOPPED:
    case GUI_MSG_PLAYBACK_ENDED:
    case GUI_MSG_PLAYBACK_ERROR:
      ++m_jumps;
      [[fallthrough]];
    case GUI_MSG_PLAYBACK_AVCHANGE:
    case GUI_MSG_PLAYBACK_PAUSED:
    case GUI_MSG_PLAYBACK_RESUMED:
    case GUI_MSG_PLAYBACK_SPEED_CHANGED:
      NotifyStateChanged(STATE_PLAYER | STATE_PLAYBACK_CLOCK | STATE_PLAYING_ITEM |
                         STATE_PLAYER_DETAILS);
      break;
    default:
      break;
  }
}

void CStateTracker::Announce(ANNOUNCEMENT::AnnouncementFlag flag,
                             const std::string& sender,
                             const std::string& message,
                             const CVariant& data)
{
  switch (flag)
  {
    case ANNOUNCEMENT::Player:
      NotifyStateChanged(STATE_PLAYER | STATE_PLAYBACK_CLOCK | STATE_PLAYING_ITEM |
                         STATE_PLAYER_DETAILS);
      break;
    case ANNOUNCEMENT::Info:
      if (message == "OnChanged")
        NotifyStateChanged(STATE_PLAYING_ITEM);
      break;
    case ANNOUNCEMENT::VideoLibrary:
    case ANNOUNCEMENT::AudioLibrary:
      if (message != "OnScanStarted" && message != "OnCleanStarted")
        m_library->recheck = true;
      NotifyStateChanged(STATE_LIBRARY);
      break;
    case ANNOUNCEMENT::Application:
      if (message == "OnVolumeChanged")
        NotifyStateChanged(STATE_VOLUME);
      break;
    case ANNOUNCEMENT::Sources:
      NotifyStateChanged(STATE_SYSTEM);
      break;
    default:
      break;
  }
}

void CStateTracker::OnSettingChanged(const std::shared_ptr<const CSetting>& setting)
{
  if (!setting)
    return;
  const std::string& id = setting->GetId();
  if (id == CSettings::SETTING_WEATHER_ADDON || id == CSettings::SETTING_LOCALE_TEMPERATUREUNIT)
    NotifyStateChanged(STATE_WEATHER);
  else if (FOLLOWED_SETTINGS.contains(id))
    NotifyStateChanged(STATE_CLOCK);
  // a watched setting may be one of those as well
  NotifyStateChanged(STATE_SETTINGS);
}

void CStateTracker::OnSettingPropertyChanged(const std::shared_ptr<const CSetting>& setting,
                                             const char* propertyName)
{
  NotifyStateChanged(STATE_SETTINGS);
}

void CStateTracker::Subscribe(uint32_t domains)
{
  // newly used domains are read at once
  m_pending |= domains & ~m_subscribed;
  m_subscribed = domains;
}

StateValue CStateTracker::Watch(const StateKey& key)
{
  auto [it, added] = m_watched.try_emplace({static_cast<int>(key.kind), key.window, key.key});
  SWatched& watched = it->second;
  if (added)
  {
    watched.key = key;
    if (key.kind == StateKeyKind::Setting && m_started)
      if (const auto settings = CServiceBroker::GetSettingsComponent())
        settings->GetSettings()->RegisterCallback(this, {key.key});
  }
  if (!m_started)
    return Read(watched);
  watched.sent = Read(watched);
  watched.known = true;
  return watched.sent;
}

void CStateTracker::CommandApplied(uint32_t id)
{
  m_command = id;
  m_pending |= STATE_PLAYER | STATE_PLAYBACK_CLOCK;
}

bool CStateTracker::Take(StateBatch& batch)
{
  if (!m_started)
    return false;

  uint32_t dirty = g_dirty.exchange(0, std::memory_order_relaxed) | m_pending;
  m_pending = 0;
  if (m_all)
    dirty = ~0u;
  if (Due(m_frameTime, m_nextDue))
  {
    if (Due(m_frameTime, m_clockDue))
      dirty |= STATE_CLOCK;
    if ((m_subscribed & STATE_WEATHER) && Due(m_frameTime, m_weatherDue))
      dirty |= STATE_WEATHER;
    // streams, chapters and subtitles chosen in Kodi's dialogs have no event
    if (m_sent.player.active && Due(m_frameTime, m_playerDue))
      dirty |= STATE_PLAYER | STATE_PLAYER_DETAILS;
    // nor has the programme on now
    if (m_sent.player.isLive && Due(m_frameTime, m_liveDue))
      dirty |= STATE_PLAYER_DETAILS;
  }
  // a channel previewed before the switch is the current item
  if ((dirty & STATE_PLAYING_ITEM) && m_sent.player.isLive)
    dirty |= STATE_PLAYER_DETAILS;
  // read only while used
  constexpr uint32_t BACKEND = STATE_LISTS | STATE_ITEMS | STATE_MEDIA_WINDOW | STATE_TV;
  dirty &= ALWAYS_READ | m_subscribed | BACKEND;
  if (!dirty)
    return false;

  // the backend reads its lists
  batch.changed = dirty & BACKEND;
  if (dirty & STATE_WINDOWS)
    ReadWindows(batch);
  if (dirty & STATE_SKIN)
    ReadSkin(batch);
  if (dirty & STATE_LIBRARY)
    ReadLibrary(batch);
  if (dirty & (STATE_CLOCK | STATE_CLOCK_SECONDS))
    ReadClock(batch);
  if (dirty & STATE_WEATHER)
    ReadWeather(batch);
  if (dirty & STATE_SYSTEM)
    ReadSystem(batch);
  if (dirty & STATE_VOLUME)
    ReadVolume(batch);
  if (dirty & STATE_PLAYER)
    ReadPlayer(batch);
  if (dirty & (STATE_PLAYER | STATE_PLAYBACK_CLOCK))
    ReadPlayback(batch);
  if (dirty & STATE_PLAYING_ITEM)
    ReadPlayingItem(batch);
  if (dirty & STATE_PLAYER_DETAILS)
    ReadPlayerDetails(batch);
  ReadWatched(batch, dirty);

  m_all = false;
  Schedule();
  return batch.changed != 0;
}

void CStateTracker::Schedule()
{
  m_nextDue = m_clockDue;
  const auto earlier = [this](unsigned int due)
  {
    if (static_cast<int>(due - m_nextDue) < 0)
      m_nextDue = due;
  };
  if (m_subscribed & STATE_WEATHER)
    earlier(m_weatherDue);
  if (m_sent.player.active)
    earlier(m_playerDue);
  if (m_sent.player.isLive)
    earlier(m_liveDue);
}

void CStateTracker::ReadWindows(StateBatch& batch)
{
  WindowsState& state = batch.windows;
  state.active = m_windows.empty() ? WINDOW_INVALID : m_windows.front();
  state.activeName = CWindowTranslator::TranslateWindow(state.active);
  state.dialogs.clear();
  for (size_t i = 1; i < m_windows.size(); ++i)
    state.dialogs.push_back(m_windows[i] / 2);
  state.modalDialog = m_windowManager.HasModalDialog(true);
  state.visibleModalDialog = m_windowManager.HasVisibleModalDialog();
  if (m_all || state != m_sent.windows)
  {
    m_sent.windows = state;
    batch.changed |= STATE_WINDOWS;
  }
}

void CStateTracker::ReadSkin(StateBatch& batch)
{
  SkinState& state = batch.skin;
  const auto settings = CServiceBroker::GetSettingsComponent()->GetSettings();
  state.theme = settings->GetString(CSettings::SETTING_LOOKANDFEEL_SKINTHEME);
  state.colors = settings->GetString(CSettings::SETTING_LOOKANDFEEL_SKINCOLORS);
  state.aspectRatio = Label("Skin.AspectRatio");
  if (m_all || state != m_sent.skin)
  {
    m_sent.skin = state;
    batch.changed |= STATE_SKIN;
  }
}

void CStateTracker::ReadLibrary(StateBatch& batch)
{
  LibraryState& state = batch.library;
  state.scanningVideo = Bool("Library.IsScanningVideo");
  state.scanningMusic = Bool("Library.IsScanningMusic");

  // asked again once a scan is done, not for every item it adds
  if (!state.scanningVideo && !state.scanningMusic && !m_library->running &&
      m_library->recheck.exchange(false))
  {
    m_library->running = true;
    CServiceBroker::GetJobManager()->Submit(
        [job = m_library]
        {
          LibraryState result;
          result.known = true;
          CVideoDatabase video;
          if (video.Open())
          {
            result.hasMovies = video.HasContent(VideoDbContentType::MOVIES);
            result.hasMovieSets = video.HasSets();
            result.hasTvShows = video.HasContent(VideoDbContentType::TVSHOWS);
            result.hasMusicVideos = video.HasContent(VideoDbContentType::MUSICVIDEOS);
            video.Close();
          }
          CMusicDatabase music;
          if (music.Open())
          {
            result.hasMusic = music.GetSongsCount() > 0;
            result.hasSingles = music.GetSinglesCount() > 0;
            result.hasCompilations = music.GetCompilationAlbumsCount() > 0;
            result.hasBoxsets = music.GetBoxsetsCount() > 0;
            music.Close();
          }
          {
            std::unique_lock lock(job->mutex);
            job->result = result;
          }
          job->running = false;
          NotifyStateChanged(STATE_LIBRARY);
        });
  }

  {
    std::unique_lock lock(m_library->mutex);
    const LibraryState& result = m_library->result;
    state.known = result.known;
    state.hasMovies = result.hasMovies;
    state.hasMovieSets = result.hasMovieSets;
    state.hasTvShows = result.hasTvShows;
    state.hasMusicVideos = result.hasMusicVideos;
    state.hasMusic = result.hasMusic;
    state.hasSingles = result.hasSingles;
    state.hasCompilations = result.hasCompilations;
    state.hasBoxsets = result.hasBoxsets;
  }
  if (m_all || state != m_sent.library)
  {
    m_sent.library = state;
    batch.changed |= STATE_LIBRARY;
  }
}

void CStateTracker::ReadClock(StateBatch& batch)
{
  const bool seconds = m_subscribed & STATE_CLOCK_SECONDS;
  const int64_t unit = seconds ? 1000 : 60000;
  const int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();

  ClockState& state = batch.clock;
  const CDateTime time = CDateTime::GetCurrentDateTime();
  state.epochMs = now - now % unit;
  state.time = time.GetAsLocalizedTime(TIME_FORMAT_GUESS, false);
  state.timeSeconds = seconds ? time.GetAsLocalizedTime("", true) : std::string();
  state.date = time.GetAsLocalizedDate(true);
  state.shortDate = time.GetAsLocalizedDate(false);
  state.timeFormat = g_langInfo.GetTimeFormat();
  state.dateFormat = g_langInfo.GetDateFormat(false);
  state.am = g_langInfo.GetMeridiemSymbol(MeridiemSymbol::AM);
  state.pm = g_langInfo.GetMeridiemSymbol(MeridiemSymbol::PM);

  const ClockState& sent = m_sent.clock;
  if (m_all || state.time != sent.time || state.date != sent.date ||
      state.shortDate != sent.shortDate || state.timeFormat != sent.timeFormat ||
      state.dateFormat != sent.dateFormat || state.am != sent.am || state.pm != sent.pm ||
      state.epochMs / 60000 != sent.epochMs / 60000)
    batch.changed |= STATE_CLOCK;
  else if (state != sent)
    batch.changed |= STATE_CLOCK_SECONDS;
  m_sent.clock = state;

  // just past the next boundary
  m_clockDue = m_frameTime + static_cast<unsigned int>(unit - now % unit) + 2;
}

void CStateTracker::ReadWeather(StateBatch& batch)
{
  WeatherState& state = batch.weather;
  state = {};
  state.provider = CServiceBroker::GetSettingsComponent()->GetSettings()->GetString(
      CSettings::SETTING_WEATHER_ADDON);
  // reading the weather is what starts its fetches and refreshes
  if (m_subscribed & STATE_WEATHER)
  {
    CWeatherManager& weather = CServiceBroker::GetWeatherManager();
    state.fetched = weather.IsFetched();
    state.updating = weather.IsUpdating();
    state.location = Label("Weather.Location");
    state.lastUpdated = Label("Weather.LastUpdated");
    state.condition = Label("Weather.Conditions");
    state.temperature = Label("Weather.Temperature");
    state.icon = Label("Weather.ConditionsIcon");
    state.fanartCode = Label("Weather.FanartCode");
    state.feelsLike = weather.GetProperty("Current.FeelsLike");
    state.humidity = weather.GetProperty("Current.Humidity");
    state.wind = weather.GetProperty("Current.Wind");
    // a refresh starts after the read that asked for it and has no event: looked at again soon
    // while one may be starting or running
    const bool settling = state.updating || state != m_sent.weather;
    m_weatherDue = m_frameTime + (settling ? WEATHER_SETTLE_INTERVAL : WEATHER_INTERVAL);
  }
  if (m_all || state != m_sent.weather)
  {
    m_sent.weather = state;
    batch.changed |= STATE_WEATHER;
  }
}

void CStateTracker::ReadSystem(StateBatch& batch)
{
  SystemState& state = batch.system;
  state.profileName = Label("System.ProfileName");
  state.profileThumb = Label("System.ProfileThumb");
  state.hasPvrClient = Bool("System.HasPVRAddon");
  state.discPresent = Bool("System.HasMediaDVD");
  state.discLabel = Label("System.DVDLabel");
  if (m_all || state != m_sent.system)
  {
    m_sent.system = state;
    batch.changed |= STATE_SYSTEM;
  }
}

void CStateTracker::ReadVolume(StateBatch& batch)
{
  VolumeState& state = batch.volume;
  const auto volume =
      CServiceBroker::GetAppComponents().GetComponent<CApplicationVolumeHandling>();
  state.level = volume->GetVolumeRatio();
  // as Player.Muted
  state.muted =
      volume->IsMuted() || state.level <= CApplicationVolumeHandling::VOLUME_MINIMUM;
  if (m_all || state != m_sent.volume)
  {
    m_sent.volume = state;
    batch.changed |= STATE_VOLUME;
  }
}

void CStateTracker::ReadPlayer(StateBatch& batch)
{
  PlayerState& state = batch.player;
  state = {};
  const auto player = CServiceBroker::GetAppComponents().GetComponent<CApplicationPlayer>();
  state.active = player->IsPlaying();
  if (state.active)
  {
    state.paused = player->IsPausedPlayback();
    state.hasVideo = player->HasVideo();
    state.hasAudio = player->HasAudio();
    state.hasGame = player->HasGame();
    state.isRemote = player->IsRemotePlaying();
    state.isLive = Bool("Player.IsLive");
    state.caching = player->IsCaching();
    state.canSeek = player->CanSeek();
    state.canPause = player->CanPause();
    state.speed = state.paused ? 0.0f : player->GetPlaySpeed();
    state.tempo = player->GetPlayTempo();
    const CSeekHandler& seek = player->GetSeekHandler();
    state.seeking = seek.InProgress();
    state.seekStep = seek.GetSeekSize();
    state.cacheLevel = state.caching ? std::max(player->GetCacheLevel(), 0) : 0;
    const double rate = state.speed > 1.0f    ? double(state.speed)
                        : state.speed == 1.0f ? double(state.tempo)
                                              : 1.0;
    const double left = std::max(g_application.GetTotalTime() - g_application.GetTime(), 0.0);
    CDateTime end = CDateTime::GetCurrentDateTime();
    end += CDateTimeSpan(0, 0, 0, static_cast<int>(left / rate));
    state.endTime = end.GetAsLocalizedTime(TIME_FORMAT_GUESS, false);
    state.showInfo = Bool("Player.ShowInfo");
    if (state.isLive)
      state.channelInput = Label("PVR.ChannelNumberInput");
    // caching and what the player can do change without an event
    m_playerDue = m_frameTime + PLAYER_INTERVAL;
  }
  state.command = m_command;
  if (m_all || state != m_sent.player)
  {
    m_sent.player = state;
    batch.changed |= STATE_PLAYER;
  }
}

void CStateTracker::ReadPlayback(StateBatch& batch)
{
  if (!(m_subscribed & STATE_PLAYBACK_CLOCK))
    return;

  const PlayerState& player = m_sent.player;
  PlaybackSample sample;
  if (player.active)
  {
    sample.timeMs = std::llround(g_application.GetTime() * 1000.0);
    sample.totalMs = std::llround(g_application.GetTotalTime() * 1000.0);
    sample.maxMs = sample.totalMs > 0 ? sample.totalMs : std::numeric_limits<int64_t>::max();
    // a live stream's times on the wall clock, and where its timeshift buffer begins
    time_t start = 0;
    int64_t time = 0;
    int64_t min = 0;
    int64_t max = 0;
    CServiceBroker::GetDataCacheCore().GetPlayTimes(start, time, min, max);
    if (start > 0)
    {
      sample.originEpochMs = static_cast<int64_t>(start) * 1000;
      sample.minMs = min;
    }
    sample.rate = player.paused || player.caching ? 0.0 : double(player.speed) * double(player.tempo);
    // the cache moves slowly, and is read less often
    if (Due(m_frameTime, m_cacheDue))
    {
      const double cached = static_cast<double>(g_application.GetCachePercentage()) / 100.0;
      sample.cachedMs = std::llround(cached * static_cast<double>(sample.totalMs));
      m_cacheDue = m_frameTime + CACHE_INTERVAL;
    }
    else
      sample.cachedMs = m_sent.playback.cachedMs;
  }
  sample.sampledAt = m_frameTime;
  sample.jump = m_jumps;

  // the host derives the time from the last sample; send another only where it is wrong
  const PlaybackSample& sent = m_sent.playback;
  const int64_t elapsed = static_cast<int64_t>(m_frameTime) - sent.sampledAt;
  const int64_t expected = std::clamp<int64_t>(
      sent.timeMs + std::llround(static_cast<double>(elapsed) * sent.rate), sent.minMs, sent.maxMs);
  if (!m_all && sample.totalMs == sent.totalMs && sample.rate == sent.rate &&
      sample.jump == sent.jump && sample.minMs == sent.minMs &&
      sample.originEpochMs == sent.originEpochMs &&
      std::abs(sample.cachedMs - sent.cachedMs) <= std::max<int64_t>(1000, sample.totalMs / 2000) &&
      std::abs(sample.timeMs - expected) <= PLAYBACK_TOLERANCE)
    return;

  batch.playback = sample;
  m_sent.playback = sample;
  batch.changed |= STATE_PLAYBACK_CLOCK;
}

void CStateTracker::ReadPlayingItem(StateBatch& batch)
{
  ItemData& item = batch.playingItem;
  item = {};
  if (CServiceBroker::GetAppComponents().GetComponent<CApplicationPlayer>()->IsPlaying())
  {
    ReadItem(CServiceBroker::GetGUI()->GetInfoManager().GetCurrentItem(), 0, item);
    // with Kodi's fallbacks for items without a title, as streams have
    item.title = Label("Player.Title");
    item.isPlaying = true;
  }
  if (m_all || item != m_sent.playingItem)
  {
    m_sent.playingItem = item;
    batch.changed |= STATE_PLAYING_ITEM;
  }
}

void CStateTracker::ReadPlayerDetails(StateBatch& batch)
{
  PlayerDetails& details = batch.playerDetails;
  details = {};
  const auto player = CServiceBroker::GetAppComponents().GetComponent<CApplicationPlayer>();
  if (player->IsPlaying())
  {
    const int chapters = player->GetChapterCount();
    const bool thumbs = CServiceBroker::GetSettingsComponent()->GetSettings()->GetBool(
        CSettings::SETTING_MYVIDEOS_EXTRACTCHAPTERTHUMBS);
    const std::string file = thumbs ? g_application.CurrentFileItem().GetDynPath() : "";
    for (int i = 1; i <= chapters; ++i)
    {
      ChapterInfo& chapter = details.chapters.emplace_back();
      player->GetChapterName(chapter.name, i);
      chapter.startMs = std::max<int64_t>(player->GetChapterPos(i), 0) * 1000;
    }
    for (int i = 0; thumbs && i < chapters; ++i)
    {
      // a little into the chapter, past the fade that often starts one
      const int64_t endMs =
          i + 1 < chapters ? details.chapters[i + 1].startMs : player->GetTotalTime();
      const int64_t offsetMs =
          std::clamp<int64_t>((endMs - details.chapters[i].startMs) / 10, 0, 2000);
      auto url = IMAGE_FILES::CImageFileURL::FromFile(file, "video");
      url.AddOption("chapter", std::to_string(i + 1));
      if (offsetMs > 0)
      {
        url.AddOption("offset", std::to_string(offsetMs));
        url.AddOption("end", std::to_string(endMs));
      }
      details.chapters[i].thumb = url.ToCacheKey();
    }

    using KODI::VIDEO::CVideoStreamSelect;
    for (const auto& info : CVideoStreamSelect::GetAudioStreams(player.get()))
      details.audioStreams.push_back({info.streamId, info.name, info.languageDesc, info.codecName,
                                      info.channels, false, false});
    details.audioStream = player->GetAudioStream();
    for (const auto& info : CVideoStreamSelect::GetSubtitleStreams(player.get()))
      details.subtitleStreams.push_back({info.streamId, info.name, info.languageDesc,
                                         info.codecName, 0, (info.flags & FLAG_FORCED) != 0,
                                         info.isExternal});
    details.subtitleStream = player->GetSubtitle();
    details.subtitlesOn = player->GetSubtitleVisible();

    if (player->HasVideo())
    {
      VideoStreamInfo info;
      player->GetVideoStreamInfo(CURRENT_STREAM, info);
      details.videoWidth = info.width;
      details.videoHeight = info.height;
      details.videoCodec = Label("VideoPlayer.VideoCodec");
      details.hdrType = Label("VideoPlayer.HdrType");
      details.videoAspect = static_cast<float>(std::atof(Label("VideoPlayer.VideoAspect").c_str()));
    }
    details.audioCodec = Label("VideoPlayer.AudioCodec");
    details.audioChannels = std::atoi(Label("VideoPlayer.AudioChannels").c_str());
    details.audioLanguage = Label("VideoPlayer.AudioLanguage");
    details.hasMenu = Bool("VideoPlayer.HasMenu");
    const bool video = player->HasVideo();
    details.playlistPosition = std::atoi(Label(video ? "Playlist.Position(video)"
                                                     : "Playlist.Position(music)").c_str());
    details.playlistLength = std::atoi(Label(video ? "Playlist.Length(video)"
                                                   : "Playlist.Length(music)").c_str());

    const CFileItem& item = CServiceBroker::GetGUI()->GetInfoManager().GetCurrentItem();
    if (const auto channel = item.GetPVRChannelInfoTag())
    {
      LiveState& live = details.live;
      live.channelName = Label("VideoPlayer.ChannelName");
      live.channelNumber = Label("VideoPlayer.ChannelNumberLabel");
      live.channelIcon = channel->IconPath();
      const auto epochMs = [](const CDateTime& time)
      {
        time_t t = 0;
        time.GetAsTime(t);
        return static_cast<int64_t>(t) * 1000;
      };
      if (const auto now = channel->GetEPGNow())
      {
        live.title = now->Title();
        live.startEpochMs = epochMs(now->StartAsUTC());
        live.endEpochMs = epochMs(now->EndAsUTC());
      }
      if (const auto next = channel->GetEPGNext())
      {
        live.nextTitle = next->Title();
        live.nextStartEpochMs = epochMs(next->StartAsUTC());
        live.nextEndEpochMs = epochMs(next->EndAsUTC());
      }
      if (const auto member =
              CServiceBroker::GetPVRManager().PlaybackState()->GetPlayingChannelGroupMember())
        live.channelPath = member->Path();
      live.hasTeletext = Bool("VideoPlayer.HasTeletext");
      live.recording = Bool("PVR.IsRecordingPlayingChannel");
      live.canRecord = Bool("PVR.CanRecordPlayingChannel");
      live.timeshift = Bool("PVR.IsTimeShift");
      // read again as the programme ends, or in LIVE_INTERVAL
      unsigned int due = LIVE_INTERVAL;
      if (live.endEpochMs > 0)
      {
        const int64_t left = live.endEpochMs - epochMs(CDateTime::GetUTCDateTime());
        // past it, while the EPG still has it as now: again in a second
        due = left + LIVE_SETTLE > 0
                  ? static_cast<unsigned int>(std::min<int64_t>(left + LIVE_SETTLE, due))
                  : 1000;
      }
      m_liveDue = m_frameTime + due;
    }
  }
  if (m_all || details != m_sent.playerDetails)
  {
    m_sent.playerDetails = details;
    batch.changed |= STATE_PLAYER_DETAILS;
  }
}

void CStateTracker::ReadWatched(StateBatch& batch, uint32_t domains)
{
  for (auto& [id, watched] : m_watched)
  {
    if (!(domains & DomainOf(watched.key.kind)))
      continue;
    StateValue value = Read(watched);
    if (watched.known && !m_all && Same(value, watched.sent))
      continue;
    watched.sent = value;
    watched.known = true;
    batch.values.push_back(std::move(value));
    batch.changed |= DomainOf(watched.key.kind);
  }
}

StateValue CStateTracker::Read(SWatched& watched)
{
  StateValue value;
  value.key = watched.key;
  const std::string& key = watched.key.key;
  switch (watched.key.kind)
  {
    case StateKeyKind::SkinBool:
    case StateKeyKind::SkinString:
    {
      if (!m_started)
        break;
      const bool isBool = watched.key.kind == StateKeyKind::SkinBool;
      if (!watched.info)
        watched.info = Info((isBool ? "Skin.HasSetting(" : "Skin.String(") + key + ")");
      CGUIInfoManager& info = CServiceBroker::GetGUI()->GetInfoManager();
      if (isBool)
        value.boolValue = watched.info && info.GetBool(watched.info, 0);
      else if (watched.info)
        value.stringValue = info.GetLabel(watched.info, 0);
      break;
    }
    case StateKeyKind::WindowProperty:
    {
      // as Window(name).Property(key): by id only, the active window without a name
      int id = WINDOW_INVALID;
      if (watched.key.window.empty())
        id = m_windows.empty() ? WINDOW_INVALID : m_windows.front();
      else
      {
        if (watched.window == -2)
          watched.window = CWindowTranslator::TranslateWindow(watched.key.window);
        id = watched.window;
      }
      if (const CGUIWindow* window = id != WINDOW_INVALID ? m_windowManager.GetWindow(id) : nullptr)
      {
        const CVariant property = window->GetProperty(key);
        value.exists = !property.isNull();
        value.stringValue = property.asString();
      }
      break;
    }
    case StateKeyKind::Window:
    {
      // as Window.IsActive(name) and friends: by xml file name if it has one, else by id
      if (watched.window == -2)
        watched.window = key.find("xml") != std::string::npos
                             ? -1
                             : CWindowTranslator::TranslateWindow(key);
      WindowStatus& status = value.window;
      if (watched.window == -1)
      {
        status.active = m_windowManager.IsWindowActive(key);
        status.visible = m_windowManager.IsWindowVisible(key);
        status.topmost = m_windowManager.IsDialogTopmost(key);
      }
      else
      {
        status.active = m_windowManager.IsWindowActive(watched.window);
        status.visible = m_windowManager.IsWindowVisible(watched.window);
        status.topmost = m_windowManager.IsDialogTopmost(watched.window);
      }
      break;
    }
    case StateKeyKind::Addon:
    {
      // as System.HasAddon and System.AddonIsEnabled
      ADDON::CAddonMgr& addons = CServiceBroker::GetAddonMgr();
      AddonStatus& status = value.addon;
      status.installed = addons.IsAddonInstalled(key);
      ADDON::AddonPtr addon;
      if (addons.GetAddon(key, addon, ADDON::OnlyEnabled::CHOICE_NO))
      {
        status.name = addon->Name();
        status.version = addon->Version().asString();
        status.icon = addon->Icon();
      }
      status.enabled = addons.GetAddon(key, addon, ADDON::OnlyEnabled::CHOICE_YES) &&
                       !addons.IsAddonDisabled(key);
      break;
    }
    case StateKeyKind::WeatherData:
      value.stringValue = CServiceBroker::GetWeatherManager().GetProperty(key);
      break;
    case StateKeyKind::Setting:
    {
      const auto settings = CServiceBroker::GetSettingsComponent();
      const std::shared_ptr<const CSetting> setting =
          settings ? settings->GetSettings()->GetSetting(key) : nullptr;
      if (!setting)
        break;
      value.setting = {KindOf(*setting), setting->IsEnabled(), setting->IsVisible()};
      value.stringValue = setting->ToString();
      if (setting->GetType() == SettingType::Boolean)
        value.boolValue = std::static_pointer_cast<const CSettingBool>(setting)->GetValue();
      break;
    }
  }
  return value;
}

int CStateTracker::Info(const std::string& info)
{
  auto it = m_infos.find(info);
  if (it == m_infos.end())
    it = m_infos.emplace(info, CServiceBroker::GetGUI()->GetInfoManager().TranslateString(info))
             .first;
  return it->second;
}

std::string CStateTracker::Label(const std::string& info)
{
  const int id = Info(info);
  return id ? CServiceBroker::GetGUI()->GetInfoManager().GetLabel(id, 0) : std::string();
}

bool CStateTracker::Bool(const std::string& condition)
{
  const int id = Info(condition);
  return id && CServiceBroker::GetGUI()->GetInfoManager().GetBool(id, 0);
}

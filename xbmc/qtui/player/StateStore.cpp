/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "StateStore.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <sstream>
#include <utility>
#include <vector>

using namespace KODI::QTUI;

namespace
{

// Domains read only while subscribed: their changes wait for a subscriber.
constexpr uint32_t SUBSCRIBED_ONLY = STATE_CLOCK_SECONDS | STATE_PLAYBACK_CLOCK;

std::string Lower(std::string s)
{
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

bool Bool(const std::string& v)
{
  const std::string l = Lower(v);
  return l == "true" || l == "1" || l == "yes";
}

template<typename S>
struct SField
{
  const char* name;
  std::function<void(S&, const std::string&)> set;
};

#define QTUI_B(S, f) SField<S>{#f, [](S& s, const std::string& v) { s.f = Bool(v); }}
#define QTUI_T(S, f) SField<S>{#f, [](S& s, const std::string& v) { s.f = v; }}
#define QTUI_I(S, f) \
  SField<S> \
  { \
    #f, [](S& s, const std::string& v) { s.f = static_cast<decltype(s.f)>(std::atoll(v.c_str())); } \
  }
#define QTUI_F(S, f) \
  SField<S> \
  { \
    #f, [](S& s, const std::string& v) { s.f = static_cast<decltype(s.f)>(std::atof(v.c_str())); } \
  }

#define QTUI_FIELD_String QTUI_T
#define QTUI_FIELD_Bool QTUI_B
#define QTUI_FIELD_Int QTUI_I
#define QTUI_FIELD_Number QTUI_F
#define QTUI_FIELD_Time QTUI_I
#define QTUI_ITEM_SETTER(name, type, init) QTUI_FIELD_##type(ItemData, name),

template<typename S>
bool SetField(const std::vector<SField<S>>& fields,
              S& s,
              const std::string& name,
              const std::string& value)
{
  for (const SField<S>& field : fields)
  {
    if (Lower(field.name) == name)
    {
      field.set(s, value);
      return true;
    }
  }
  return false;
}

int64_t TimeAt(const PlaybackSample& s, int64_t now)
{
  int64_t time = s.timeMs + std::llround(static_cast<double>(now - s.sampledAt) * s.rate);
  if (s.maxMs > s.minMs)
    time = std::clamp(time, s.minMs, s.maxMs);
  return std::max<int64_t>(time, 0);
}

} // namespace

CStateStore::CStateStore() : m_dirty(~0u & ~STATE_LISTS)
{
}

CStateStore::Key CStateStore::KeyOf(const StateKey& key)
{
  return {static_cast<int>(key.kind), key.window, key.key};
}

StateValue& CStateStore::Value(const StateKey& key)
{
  auto it = m_values.find(KeyOf(key));
  if (it != m_values.end())
    return it->second;
  StateValue value;
  if (defaults)
    value = defaults(key);
  value.key = key;
  return m_values.emplace(KeyOf(key), value).first->second;
}

void CStateStore::Changed(const StateKey& key)
{
  if (m_watched.contains(KeyOf(key)))
    m_changed.insert(KeyOf(key));
}

bool CStateStore::Set(const std::string& rawName, const std::string& value, int64_t nowMs)
{
  const std::string name = Lower(rawName);
  const size_t dot = name.find('.');
  if (dot == std::string::npos)
    return false;
  const std::string domain = name.substr(0, dot);
  const std::string field = name.substr(dot + 1);
  // keyed values keep the key's case where Kodi does
  const std::string rawField = rawName.substr(dot + 1);
  const auto keyed = [&](StateKeyKind kind, const std::string& window, const std::string& key,
                         const std::function<void(StateValue&)>& set)
  {
    StateKey k{kind, window, key};
    set(Value(k));
    Changed(k);
    return true;
  };
  const auto after = [&rawField](size_t prefix) { return rawField.substr(prefix); };

  if (domain == "skin" && field.starts_with("bool."))
    return keyed(StateKeyKind::SkinBool, {}, Lower(after(5)),
                 [&value](StateValue& v) { v.boolValue = Bool(value); });
  if (domain == "skin" && field.starts_with("string."))
    return keyed(StateKeyKind::SkinString, {}, Lower(after(7)),
                 [&value](StateValue& v) { v.stringValue = value; });
  if (domain == "property")
  {
    const size_t split = field.find('.');
    if (split == std::string::npos)
      return false;
    return keyed(StateKeyKind::WindowProperty, field.substr(0, split), field.substr(split + 1),
                 [&value](StateValue& v)
                 {
                   v.stringValue = value;
                   v.exists = !value.empty();
                 });
  }
  if (domain == "addon")
  {
    const size_t split = field.find('.');
    if (split == std::string::npos)
      return false;
    const std::string what = field.substr(0, split);
    return keyed(StateKeyKind::Addon, {}, after(split + 1),
                 [&what, &value](StateValue& v)
                 {
                   if (what == "installed")
                     v.addon.installed = Bool(value);
                   else if (what == "enabled")
                     v.addon.enabled = Bool(value);
                   else if (what == "name")
                     v.addon.name = value;
                   else if (what == "version")
                     v.addon.version = value;
                 });
  }
  if (domain == "window" && field.find('.') != std::string::npos)
  {
    const size_t split = field.find('.');
    const std::string what = field.substr(0, split);
    return keyed(StateKeyKind::Window, {}, field.substr(split + 1),
                 [&what, &value](StateValue& v)
                 {
                   if (what == "active")
                     v.window.active = Bool(value);
                   else if (what == "visible")
                     v.window.visible = Bool(value);
                   else if (what == "topmost")
                     v.window.topmost = Bool(value);
                 });
  }
  if (domain == "weather" && field.starts_with("data."))
    return keyed(StateKeyKind::WeatherData, {}, after(5),
                 [&value](StateValue& v) { v.stringValue = value; });
  // setting.<id>: a bool for true or false, a number for a number, else a string
  if (domain == "setting")
    return keyed(StateKeyKind::Setting, {}, rawField,
                 [&value](StateValue& v)
                 {
                   const std::string lower = Lower(value);
                   char* end = nullptr;
                   std::strtod(value.c_str(), &end);
                   const bool number = !value.empty() && end && *end == '\0';
                   v.setting.kind = lower == "true" || lower == "false" ? SettingKind::Bool
                                    : number && value.find('.') == std::string::npos
                                        ? SettingKind::Int
                                    : number ? SettingKind::Number
                                             : SettingKind::String;
                   v.setting.enabled = true;
                   v.setting.visible = true;
                   v.boolValue = lower == "true";
                   v.stringValue = value;
                 });

  if (domain == "windows")
  {
    if (field == "dialogs")
    {
      state.windows.dialogs.clear();
      std::istringstream in(value);
      for (std::string id; std::getline(in, id, ',');)
        if (!id.empty())
          state.windows.dialogs.push_back(std::atoi(id.c_str()));
    }
    else if (!SetField<WindowsState>({QTUI_I(WindowsState, active),
                                      QTUI_T(WindowsState, activeName),
                                      QTUI_B(WindowsState, modalDialog),
                                      QTUI_B(WindowsState, visibleModalDialog)},
                                     state.windows, field, value))
      return false;
    m_dirty |= STATE_WINDOWS;
    return true;
  }
  if (domain == "skin")
  {
    if (!SetField<SkinState>({QTUI_T(SkinState, theme), QTUI_T(SkinState, colors),
                              QTUI_T(SkinState, aspectRatio)},
                             state.skin, field, value))
      return false;
    m_dirty |= STATE_SKIN;
    return true;
  }
  if (domain == "library")
  {
    if (!SetField<LibraryState>(
            {QTUI_B(LibraryState, known), QTUI_B(LibraryState, hasMovies),
             QTUI_B(LibraryState, hasMovieSets), QTUI_B(LibraryState, hasTvShows),
             QTUI_B(LibraryState, hasMusicVideos), QTUI_B(LibraryState, hasMusic),
             QTUI_B(LibraryState, hasSingles), QTUI_B(LibraryState, hasCompilations),
             QTUI_B(LibraryState, hasBoxsets), QTUI_B(LibraryState, scanningVideo),
             QTUI_B(LibraryState, scanningMusic)},
            state.library, field, value))
      return false;
    m_dirty |= STATE_LIBRARY;
    return true;
  }
  if (domain == "clock")
  {
    if (!SetField<ClockState>({QTUI_I(ClockState, epochMs), QTUI_T(ClockState, time),
                               QTUI_T(ClockState, timeSeconds), QTUI_T(ClockState, date),
                               QTUI_T(ClockState, shortDate), QTUI_T(ClockState, timeFormat),
                               QTUI_T(ClockState, dateFormat), QTUI_T(ClockState, am),
                               QTUI_T(ClockState, pm)},
                              state.clock, field, value))
      return false;
    m_dirty |= field == "timeseconds" ? STATE_CLOCK_SECONDS : STATE_CLOCK;
    return true;
  }
  if (domain == "weather")
  {
    if (!SetField<WeatherState>(
            {QTUI_B(WeatherState, fetched), QTUI_B(WeatherState, updating),
             QTUI_T(WeatherState, provider), QTUI_T(WeatherState, location),
             QTUI_T(WeatherState, lastUpdated), QTUI_T(WeatherState, condition),
             QTUI_T(WeatherState, temperature), QTUI_T(WeatherState, feelsLike),
             QTUI_T(WeatherState, humidity), QTUI_T(WeatherState, wind),
             QTUI_T(WeatherState, icon), QTUI_T(WeatherState, fanartCode)},
            state.weather, field, value))
      return false;
    m_dirty |= STATE_WEATHER;
    return true;
  }
  if (domain == "system")
  {
    if (!SetField<SystemState>({QTUI_T(SystemState, profileName),
                                QTUI_T(SystemState, profileThumb),
                                QTUI_B(SystemState, hasPvrClient),
                                QTUI_B(SystemState, discPresent), QTUI_T(SystemState, discLabel)},
                               state.system, field, value))
      return false;
    m_dirty |= STATE_SYSTEM;
    return true;
  }
  if (domain == "volume")
  {
    if (!SetField<VolumeState>({QTUI_F(VolumeState, level), QTUI_B(VolumeState, muted)},
                               state.volume, field, value))
      return false;
    m_dirty |= STATE_VOLUME;
    return true;
  }
  if (domain == "player")
  {
    if (!SetField<PlayerState>(
            {QTUI_B(PlayerState, active), QTUI_B(PlayerState, paused),
             QTUI_B(PlayerState, hasVideo), QTUI_B(PlayerState, hasAudio),
             QTUI_B(PlayerState, hasGame), QTUI_B(PlayerState, isRemote),
             QTUI_B(PlayerState, isLive), QTUI_B(PlayerState, caching),
             QTUI_B(PlayerState, canSeek), QTUI_B(PlayerState, canPause),
             QTUI_F(PlayerState, speed), QTUI_F(PlayerState, tempo),
             QTUI_B(PlayerState, seeking), QTUI_I(PlayerState, seekStep),
             QTUI_I(PlayerState, cacheLevel), QTUI_T(PlayerState, endTime),
             QTUI_B(PlayerState, showInfo), QTUI_T(PlayerState, channelInput)},
            state.player, field, value))
      return false;
    m_dirty |= STATE_PLAYER;
    return true;
  }
  if (domain == "playback")
  {
    PlaybackSample& s = state.playback;
    // a new sample from where the old one says playback is now
    s.timeMs = TimeAt(s, nowMs);
    s.sampledAt = nowMs;
    const int64_t ms = std::atoll(value.c_str());
    if (field == "time")
      s.timeMs = ms;
    else if (field == "total")
      s.totalMs = s.maxMs = ms;
    else if (field == "rate")
      s.rate = std::atof(value.c_str());
    else if (field == "cached")
      s.cachedMs = ms;
    else if (field == "bufferstart")
      s.minMs = ms;
    else if (field == "origin")
      s.originEpochMs = ms;
    else if (field == "jump")
      ++s.jump;
    else
      return false;
    m_dirty |= STATE_PLAYBACK_CLOCK;
    return true;
  }
  if (domain == "item")
  {
    ItemData& item = state.playingItem;
    if (field.starts_with("art."))
    {
      const std::string type = field.substr(4);
      std::erase_if(item.art, [&type](const auto& art) { return art.first == type; });
      if (!value.empty())
        item.art.emplace_back(type, value);
    }
    else if (!SetField<ItemData>({QTUI_ROW_FIELDS(QTUI_ITEM_SETTER)
                                      QTUI_DETAIL_FIELDS(QTUI_ITEM_SETTER)},
                                 item, field, value))
      return false;
    item.key = item.dbId >= 0 && !item.mediaType.empty()
                   ? "db:" + item.mediaType + ":" + std::to_string(item.dbId)
                   : item.path;
    m_dirty |= STATE_PLAYING_ITEM;
    return true;
  }
  return false;
}

#undef QTUI_ITEM_SETTER
#undef QTUI_FIELD_String
#undef QTUI_FIELD_Bool
#undef QTUI_FIELD_Int
#undef QTUI_FIELD_Number
#undef QTUI_FIELD_Time
#undef QTUI_B
#undef QTUI_T
#undef QTUI_I
#undef QTUI_F

void CStateStore::Subscribe(uint32_t domains)
{
  // what starts being followed is read anew
  m_dirty |= domains & ~m_subscribed;
  m_subscribed = domains;
}

StateValue CStateStore::Watch(const StateKey& key)
{
  m_watched.insert(KeyOf(key));
  return Value(key);
}

bool CStateStore::Take(StateBatch& batch)
{
  ++m_takes;
  const uint32_t held = SUBSCRIBED_ONLY & ~m_subscribed;
  batch.changed = m_dirty & ~held;
  m_dirty &= held;
  batch.clock = state.clock;
  batch.windows = state.windows;
  batch.skin = state.skin;
  batch.library = state.library;
  batch.weather = state.weather;
  batch.system = state.system;
  batch.volume = state.volume;
  batch.player = state.player;
  batch.playback = state.playback;
  batch.playingItem = state.playingItem;
  batch.playerDetails = state.playerDetails;
  for (const Key& key : m_changed)
    batch.values.push_back(m_values[key]);
  m_changed.clear();
  return batch.changed != 0 || !batch.values.empty();
}

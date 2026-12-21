/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiState.h"

#include "QtUiContext.h"
#include "QtUiItem.h"
#include "QtUiModel.h"
#include "QtUiNative.h"
#include "QtUiTv.h"

#include <bit>
#include <cmath>
#include <cstdio>
#include <utility>

#include <QtCore/QMetaMethod>
#include <QtQml/QQmlEngine>
#include <QtQml/qqml.h>

using namespace KODI::QTUI;

namespace
{

CStateHub* g_hub = nullptr;

QString Q(const std::string& s)
{
  return QString::fromStdString(s);
}

// Keys as Kodi compares them: skin settings, window names and property names ignore case.
StateKey Normalize(StateKey key)
{
  auto lower = [](std::string& s)
  {
    for (char& c : s)
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  };
  switch (key.kind)
  {
    case StateKeyKind::SkinBool:
    case StateKeyKind::SkinString:
    case StateKeyKind::Window:
      lower(key.key);
      break;
    case StateKeyKind::WindowProperty:
      lower(key.window);
      lower(key.key);
      break;
    case StateKeyKind::Addon:
    case StateKeyKind::WeatherData:
    case StateKeyKind::Setting:
      break;
  }
  return key;
}

template<typename T>
T* Owned(T* object)
{
  QQmlEngine::setObjectOwnership(object, QQmlEngine::CppOwnership);
  return object;
}

#define QTUI_NOTIFY(field, signal) \
  if (old.field != m_state.field) \
  Q_EMIT signal()

} // namespace

// CStateObject

CStateObject::CStateObject(CStateHub& hub, QObject* parent) : QObject(parent), m_hub(hub)
{
}

void CStateObject::Subscription(const QMetaMethod& signal, uint32_t domain, int delta)
{
  if (signal.enclosingMetaObject() == metaObject())
    m_hub.Subscribe(domain, delta);
}

// Kodi.windows

QVariantList CKodiWindows::dialogs() const
{
  QVariantList list;
  for (int id : m_state.dialogs)
    list.append(id);
  return list;
}

QObject* CKodiWindows::status(const QString& window)
{
  return m_hub.WindowEntry(window);
}

QObject* CKodiWindows::windowProperty(const QString& window, const QString& name)
{
  return m_hub.Entry({StateKeyKind::WindowProperty, window.toStdString(), name.toStdString()});
}

void CKodiWindows::Apply(const WindowsState& state)
{
  m_state = state;
}

void CKodiWindows::Notify()
{
  if (m_old == m_state)
    return;
  const WindowsState old = std::exchange(m_old, m_state);
  QTUI_NOTIFY(active, activeChanged);
  QTUI_NOTIFY(activeName, activeNameChanged);
  QTUI_NOTIFY(dialogs, dialogsChanged);
  QTUI_NOTIFY(modalDialog, modalDialogChanged);
  QTUI_NOTIFY(visibleModalDialog, visibleModalDialogChanged);
}

// Kodi.skin

QObject* CKodiSkin::setting(const QString& name)
{
  return m_hub.Entry({StateKeyKind::SkinBool, {}, name.toStdString()});
}

QObject* CKodiSkin::string(const QString& name)
{
  return m_hub.Entry({StateKeyKind::SkinString, {}, name.toStdString()});
}

void CKodiSkin::setBool(const QString& name, bool value)
{
  m_hub.Execute("Skin.SetBool(" + QuoteBuiltinParam(name.toStdString()) + "," +
                (value ? "true" : "false") + ")");
}

void CKodiSkin::setString(const QString& name, const QString& value)
{
  m_hub.Execute("Skin.SetString(" + QuoteBuiltinParam(name.toStdString()) + "," +
                QuoteBuiltinParam(value.toStdString()) + ")");
}

void CKodiSkin::reset(const QString& name)
{
  m_hub.Execute("Skin.Reset(" + QuoteBuiltinParam(name.toStdString()) + ")");
}

void CKodiSkin::Apply(const SkinState& state)
{
  m_state = state;
}

void CKodiSkin::Notify()
{
  if (m_old == m_state)
    return;
  const SkinState old = std::exchange(m_old, m_state);
  QTUI_NOTIFY(theme, themeChanged);
  QTUI_NOTIFY(colors, colorsChanged);
  QTUI_NOTIFY(aspectRatio, aspectRatioChanged);
}

// Kodi.library

void CKodiLibrary::Apply(const LibraryState& state)
{
  m_state = state;
}

void CKodiLibrary::Notify()
{
  if (m_old == m_state)
    return;
  const LibraryState old = std::exchange(m_old, m_state);
  QTUI_NOTIFY(known, knownChanged);
  QTUI_NOTIFY(hasMovies, hasMoviesChanged);
  QTUI_NOTIFY(hasMovieSets, hasMovieSetsChanged);
  QTUI_NOTIFY(hasTvShows, hasTvShowsChanged);
  QTUI_NOTIFY(hasMusicVideos, hasMusicVideosChanged);
  if (HasVideo(old) != HasVideo(m_state))
    Q_EMIT hasVideoChanged();
  QTUI_NOTIFY(hasMusic, hasMusicChanged);
  QTUI_NOTIFY(hasSingles, hasSinglesChanged);
  QTUI_NOTIFY(hasCompilations, hasCompilationsChanged);
  QTUI_NOTIFY(hasBoxsets, hasBoxsetsChanged);
  QTUI_NOTIFY(scanningVideo, scanningVideoChanged);
  QTUI_NOTIFY(scanningMusic, scanningMusicChanged);
  if ((old.scanningVideo || old.scanningMusic) != scanning())
    Q_EMIT scanningChanged();
}

// Kodi.clock

void CKodiClock::Apply(const ClockState& state)
{
  m_state = state;
}

void CKodiClock::Notify()
{
  if (m_old == m_state)
    return;
  const ClockState old = std::exchange(m_old, m_state);
  QTUI_NOTIFY(epochMs, nowChanged);
  QTUI_NOTIFY(time, timeChanged);
  QTUI_NOTIFY(timeSeconds, timeSecondsChanged);
  if ((old.epochMs / 1000) % 60 != seconds())
    Q_EMIT secondsChanged();
  QTUI_NOTIFY(date, dateChanged);
  QTUI_NOTIFY(shortDate, shortDateChanged);
  if (old.timeFormat != m_state.timeFormat || old.dateFormat != m_state.dateFormat ||
      old.am != m_state.am || old.pm != m_state.pm)
    Q_EMIT formatsChanged();
}

void CKodiClock::connectNotify(const QMetaMethod& signal)
{
  if (signal == QMetaMethod::fromSignal(&CKodiClock::timeSecondsChanged) ||
      signal == QMetaMethod::fromSignal(&CKodiClock::secondsChanged))
    Subscription(signal, STATE_CLOCK_SECONDS, 1);
}

void CKodiClock::disconnectNotify(const QMetaMethod& signal)
{
  if (signal == QMetaMethod::fromSignal(&CKodiClock::timeSecondsChanged) ||
      signal == QMetaMethod::fromSignal(&CKodiClock::secondsChanged))
    Subscription(signal, STATE_CLOCK_SECONDS, -1);
}

// Kodi.weather

QObject* CKodiWeather::data(const QString& key)
{
  return m_hub.Entry({StateKeyKind::WeatherData, {}, key.toStdString()});
}

void CKodiWeather::Apply(const WeatherState& state)
{
  m_state = state;
}

void CKodiWeather::Notify()
{
  if (m_old == m_state)
    return;
  const WeatherState old = std::exchange(m_old, m_state);
  QTUI_NOTIFY(fetched, fetchedChanged);
  QTUI_NOTIFY(updating, updatingChanged);
  QTUI_NOTIFY(provider, providerChanged);
  QTUI_NOTIFY(location, locationChanged);
  QTUI_NOTIFY(lastUpdated, lastUpdatedChanged);
  QTUI_NOTIFY(condition, conditionChanged);
  QTUI_NOTIFY(temperature, temperatureChanged);
  QTUI_NOTIFY(feelsLike, feelsLikeChanged);
  QTUI_NOTIFY(humidity, humidityChanged);
  QTUI_NOTIFY(wind, windChanged);
  QTUI_NOTIFY(icon, iconChanged);
  QTUI_NOTIFY(fanartCode, fanartCodeChanged);
}

void CKodiWeather::connectNotify(const QMetaMethod& signal)
{
  if (signal != QMetaMethod::fromSignal(&CKodiWeather::providerChanged))
    Subscription(signal, STATE_WEATHER, 1);
}

void CKodiWeather::disconnectNotify(const QMetaMethod& signal)
{
  if (signal != QMetaMethod::fromSignal(&CKodiWeather::providerChanged))
    Subscription(signal, STATE_WEATHER, -1);
}

// Kodi.system

void CKodiSystem::Apply(const SystemState& state)
{
  m_state = state;
}

void CKodiSystem::Notify()
{
  if (m_old == m_state)
    return;
  const SystemState old = std::exchange(m_old, m_state);
  QTUI_NOTIFY(profileName, profileNameChanged);
  QTUI_NOTIFY(profileThumb, profileThumbChanged);
  QTUI_NOTIFY(hasPvrClient, hasPvrClientChanged);
  QTUI_NOTIFY(discPresent, discPresentChanged);
  QTUI_NOTIFY(discLabel, discLabelChanged);
}

// Kodi.addons

QObject* CKodiAddons::status(const QString& addonId)
{
  // a binding may ask on a frame, between rendezvous
  return m_hub.AddonEntry(addonId, true);
}

// Kodi.volume

void CKodiVolume::setLevel(qreal level)
{
  const int percent = qRound(std::clamp<qreal>(level, 0.0, 1.0) * 100);
  m_hub.Execute("SetVolume(" + std::to_string(percent) + ")");
}

void CKodiVolume::toggleMute()
{
  m_hub.Execute("Mute");
}

void CKodiVolume::Apply(const VolumeState& state)
{
  m_state = state;
}

void CKodiVolume::Notify()
{
  if (m_old == m_state)
    return;
  const VolumeState old = std::exchange(m_old, m_state);
  QTUI_NOTIFY(level, levelChanged);
  if (Percent(old) != percent())
    Q_EMIT percentChanged();
  QTUI_NOTIFY(muted, mutedChanged);
}

// Kodi.player.item

CKodiPlayingItem::CKodiPlayingItem(CStateHub& hub, QObject* parent)
  : CStateObject(hub, parent), m_item(Owned(new CMediaItem(this)))
{
}

void CKodiPlayingItem::Notify()
{
  m_item->Set(m_state);
}

// Kodi.player

namespace
{
// A new sample that moves the time by less than this is eased into, over SLEW_MS.
constexpr int64_t SLEW_LIMIT_MS = 1000;
constexpr double SLEW_MS = 500.0;
// A seek the player has not reported made in this long no longer holds the position.
constexpr int64_t HOLD_MS = 3000;

QVariantMap StreamMap(const PlayerStream& stream)
{
  return {{"id", stream.id},
          {"name", QString::fromStdString(stream.name)},
          {"language", QString::fromStdString(stream.language)},
          {"codec", QString::fromStdString(stream.codec)},
          {"channels", stream.channels},
          {"forced", stream.forced},
          {"external", stream.external}};
}

QVariantList StreamList(const std::vector<PlayerStream>& streams)
{
  QVariantList list;
  for (const PlayerStream& stream : streams)
    list.append(StreamMap(stream));
  return list;
}
} // namespace

CKodiPlayer::CKodiPlayer(CStateHub& hub, QObject* parent)
  : CStateObject(hub, parent), m_item(Owned(new CKodiPlayingItem(hub, this)))
{
}

QObject* CKodiPlayer::item() const
{
  return m_item->Item();
}

qreal CKodiPlayer::progress() const
{
  if (m_sample.totalMs <= 0)
    return 0.0;
  return std::clamp(static_cast<qreal>(m_position) / m_sample.totalMs, 0.0, 1.0);
}

QVariantList CKodiPlayer::chapters() const
{
  QVariantList list;
  const auto& chapters = m_details.chapters;
  for (size_t i = 0; i < chapters.size(); ++i)
  {
    const int64_t end = i + 1 < chapters.size() ? chapters[i + 1].startMs : m_sample.totalMs;
    list.append(QVariantMap{{"name", QString::fromStdString(chapters[i].name)},
                            {"start", static_cast<qint64>(chapters[i].startMs)},
                            {"end", static_cast<qint64>(end)},
                            {"thumb", QString::fromStdString(chapters[i].thumb)}});
  }
  return list;
}

QVariantList CKodiPlayer::audioStreams() const
{
  return StreamList(m_details.audioStreams);
}

QVariantList CKodiPlayer::subtitleStreams() const
{
  return StreamList(m_details.subtitleStreams);
}

QVariantMap CKodiPlayer::video() const
{
  const PlayerDetails& d = m_details;
  return {{"width", d.videoWidth},
          {"height", d.videoHeight},
          {"codec", QString::fromStdString(d.videoCodec)},
          {"hdrType", QString::fromStdString(d.hdrType)},
          {"aspect", d.videoAspect},
          {"audioCodec", QString::fromStdString(d.audioCodec)},
          {"audioChannels", d.audioChannels},
          {"audioLanguage", QString::fromStdString(d.audioLanguage)}};
}

QVariantMap CKodiPlayer::live() const
{
  const LiveState& l = m_details.live;
  return {{"channelName", QString::fromStdString(l.channelName)},
          {"channelNumber", QString::fromStdString(l.channelNumber)},
          {"channelIcon", QString::fromStdString(l.channelIcon)},
          {"title", QString::fromStdString(l.title)},
          {"start", static_cast<qint64>(l.startEpochMs)},
          {"end", static_cast<qint64>(l.endEpochMs)},
          {"nextTitle", QString::fromStdString(l.nextTitle)},
          {"nextStart", static_cast<qint64>(l.nextStartEpochMs)},
          {"nextEnd", static_cast<qint64>(l.nextEndEpochMs)},
          {"channelPath", QString::fromStdString(l.channelPath)},
          {"hasTeletext", l.hasTeletext},
          {"recording", l.recording},
          {"canRecord", l.canRecord},
          {"timeshift", l.timeshift}};
}

uint32_t CKodiPlayer::Send(PlayerCommandKind kind, int64_t value, float speed)
{
  return m_hub.SendPlayerCommand(kind, value, speed);
}

void CKodiPlayer::Hold(PlayerCommandKind kind, int64_t value, int64_t targetMs)
{
  if (!m_state.active || !m_state.canSeek)
    return;
  if (m_sample.totalMs > 0)
    targetMs = std::clamp<int64_t>(targetMs, 0, m_sample.totalMs);
  m_hold = {Send(kind, value), std::max<int64_t>(targetMs, 0), m_sample.jump, m_now};
  m_slewMs = 0;
  Advance(m_now);
}

void CKodiPlayer::playPause()
{
  Send(PlayerCommandKind::PlayPause);
}

void CKodiPlayer::stop()
{
  Send(PlayerCommandKind::Stop);
}

void CKodiPlayer::seekTo(qint64 ms)
{
  Hold(PlayerCommandKind::SeekTo, ms, ms);
}

void CKodiPlayer::seekBy(qint64 ms)
{
  Hold(PlayerCommandKind::SeekBy, ms, m_position + ms);
}

void CKodiPlayer::playChapter(int index)
{
  if (index < 0 || index >= static_cast<int>(m_details.chapters.size()))
    return;
  Hold(PlayerCommandKind::Chapter, index, m_details.chapters[index].startMs);
}

void CKodiPlayer::setAudioStream(int id)
{
  Send(PlayerCommandKind::AudioStream, id);
}

void CKodiPlayer::setSubtitle(int id)
{
  Send(PlayerCommandKind::Subtitle, id);
}

void CKodiPlayer::setSpeed(qreal speed)
{
  Send(PlayerCommandKind::Speed, 0, static_cast<float>(speed));
}

void CKodiPlayer::setSubtitleLimit(int y)
{
  Send(PlayerCommandKind::SubtitleLimit, y);
}

void CKodiPlayer::next()
{
  Send(PlayerCommandKind::Next);
}

void CKodiPlayer::previous()
{
  Send(PlayerCommandKind::Previous);
}

void CKodiPlayer::Apply(const PlayerState& state)
{
  m_state = state;
}

void CKodiPlayer::ApplySample(const PlaybackSample& sample, int64_t nowMs)
{
  const int64_t before = TimeAt(nowMs);
  const PlaybackSample old = std::exchange(m_sample, sample);
  m_slewMs = 0;
  // the same playback, a little off: ease into the new time instead of jumping
  if (sample.jump == old.jump && sample.rate == old.rate && sample.rate != 0.0 &&
      sample.totalMs == old.totalMs)
  {
    const int64_t delta = before - RawTimeAt(nowMs);
    if (std::abs(delta) < SLEW_LIMIT_MS)
    {
      m_slewMs = delta;
      m_slewAt = nowMs;
    }
  }
}

void CKodiPlayer::ApplyDetails(const PlayerDetails& details)
{
  if (details == m_details)
    return;
  m_details = details;
  m_detailsChanged = true;
}

int64_t CKodiPlayer::RawTimeAt(int64_t nowMs) const
{
  int64_t time = m_sample.timeMs;
  if (m_sample.rate != 0.0)
    time += std::llround(static_cast<double>(nowMs - m_sample.sampledAt) * m_sample.rate);
  if (m_sample.maxMs > m_sample.minMs)
    time = std::clamp(time, m_sample.minMs, m_sample.maxMs);
  return std::max<int64_t>(time, 0);
}

int64_t CKodiPlayer::TimeAt(int64_t nowMs) const
{
  if (m_hold.id != 0)
    return m_hold.targetMs;
  int64_t time = RawTimeAt(nowMs);
  if (m_slewMs != 0)
  {
    const double left = 1.0 - static_cast<double>(nowMs - m_slewAt) / SLEW_MS;
    if (left > 0.0)
      time = std::max<int64_t>(time + std::llround(static_cast<double>(m_slewMs) * left), 0);
  }
  return time;
}

void CKodiPlayer::Advance(int64_t nowMs)
{
  // frames of the main loop and pages drawn ahead of it take turns: time does not go back
  nowMs = std::max(nowMs, m_now);
  m_now = nowMs;
  if (m_slewMs != 0 && nowMs - m_slewAt >= SLEW_MS)
    m_slewMs = 0;
  // the player made the seek: it reported one since, after the command was applied
  if (m_hold.id != 0 &&
      ((static_cast<int32_t>(m_state.command - m_hold.id) >= 0 && m_sample.jump != m_hold.jump) ||
       !m_state.active || nowMs - m_hold.sentAt > HOLD_MS))
    m_hold = {};

  const int64_t position = TimeAt(nowMs);
  const int64_t total = m_sample.totalMs;
  int64_t target = -1;
  if (m_state.seeking && m_state.seekStep != 0)
  {
    target = position + static_cast<int64_t>(m_state.seekStep) * 1000;
    target = total > 0 ? std::clamp<int64_t>(target, 0, total) : std::max<int64_t>(target, 0);
  }
  int chapter = -1;
  for (size_t i = 0; i < m_details.chapters.size() && m_details.chapters[i].startMs <= position;
       ++i)
    chapter = static_cast<int>(i);
  const int64_t cached = std::max(m_sample.cachedMs, position);
  const bool pending = m_hold.id != 0;

  if (target != m_seekTarget)
  {
    m_seekTarget = target;
    Q_EMIT seekTargetChanged();
  }
  if (chapter != m_chapter)
  {
    m_chapter = chapter;
    Q_EMIT chapterChanged();
  }
  if (cached != m_cached)
  {
    m_cached = cached;
    Q_EMIT cachedChanged();
  }
  if (pending != m_oldPending)
  {
    m_oldPending = pending;
    Q_EMIT seekPendingChanged();
  }

  if (m_sample.originEpochMs != m_oldOrigin || m_sample.minMs != m_oldBufferStart)
  {
    m_oldOrigin = m_sample.originEpochMs;
    m_oldBufferStart = m_sample.minMs;
    ++m_windowChanges;
    Q_EMIT liveWindowChanged();
  }

  const bool totalChanged = total != m_oldTotal;
  if (position == m_position && !totalChanged)
    return;
  const int64_t old = std::exchange(m_position, position);
  m_oldTotal = total;
  if (totalChanged)
    Q_EMIT durationChanged();
  if (old != position)
  {
    Q_EMIT positionChanged();
    if (old / 1000 != position / 1000)
      Q_EMIT secondsChanged();
  }
  Q_EMIT progressChanged();
  Q_EMIT remainingChanged();
}

void CKodiPlayer::Notify()
{
  if (std::exchange(m_detailsChanged, false))
    Q_EMIT detailsChanged();
  if (m_old == m_state)
    return;
  const PlayerState old = std::exchange(m_old, m_state);
  QTUI_NOTIFY(active, activeChanged);
  if (Playing(old) != playing())
    Q_EMIT playingChanged();
  QTUI_NOTIFY(paused, pausedChanged);
  QTUI_NOTIFY(hasVideo, hasVideoChanged);
  QTUI_NOTIFY(hasAudio, hasAudioChanged);
  QTUI_NOTIFY(hasGame, hasGameChanged);
  QTUI_NOTIFY(isRemote, isRemoteChanged);
  QTUI_NOTIFY(isLive, isLiveChanged);
  QTUI_NOTIFY(caching, cachingChanged);
  QTUI_NOTIFY(canSeek, canSeekChanged);
  QTUI_NOTIFY(canPause, canPauseChanged);
  QTUI_NOTIFY(speed, speedChanged);
  QTUI_NOTIFY(tempo, tempoChanged);
  QTUI_NOTIFY(seeking, seekingChanged);
  QTUI_NOTIFY(seekStep, seekStepChanged);
  QTUI_NOTIFY(cacheLevel, cacheLevelChanged);
  QTUI_NOTIFY(endTime, endTimeChanged);
  QTUI_NOTIFY(showInfo, showInfoChanged);
  QTUI_NOTIFY(channelInput, channelInputChanged);
}

namespace
{
bool IsTimeSignal(const QMetaMethod& signal)
{
  return signal == QMetaMethod::fromSignal(&CKodiPlayer::positionChanged) ||
         signal == QMetaMethod::fromSignal(&CKodiPlayer::secondsChanged) ||
         signal == QMetaMethod::fromSignal(&CKodiPlayer::durationChanged) ||
         signal == QMetaMethod::fromSignal(&CKodiPlayer::liveWindowChanged) ||
         signal == QMetaMethod::fromSignal(&CKodiPlayer::progressChanged) ||
         signal == QMetaMethod::fromSignal(&CKodiPlayer::remainingChanged) ||
         signal == QMetaMethod::fromSignal(&CKodiPlayer::seekTargetChanged) ||
         signal == QMetaMethod::fromSignal(&CKodiPlayer::cachedChanged) ||
         signal == QMetaMethod::fromSignal(&CKodiPlayer::chapterChanged);
}
} // namespace

void CKodiPlayer::connectNotify(const QMetaMethod& signal)
{
  if (IsTimeSignal(signal))
    Subscription(signal, STATE_PLAYBACK_CLOCK, 1);
}

void CKodiPlayer::disconnectNotify(const QMetaMethod& signal)
{
  if (IsTimeSignal(signal))
    Subscription(signal, STATE_PLAYBACK_CLOCK, -1);
}

#undef QTUI_NOTIFY

// Watched values

CStateEntry::CStateEntry(CStateHub& hub, const StateKey& key, QObject* parent)
  : QObject(parent), m_hub(hub)
{
  m_value.key = key;
  m_old.key = key;
}

QVariant CStateEntry::value() const
{
  if (m_value.key.kind == StateKeyKind::SkinBool)
    return m_value.boolValue;
  if (m_value.key.kind == StateKeyKind::Setting)
  {
    switch (m_value.setting.kind)
    {
      case SettingKind::Bool:
        return m_value.boolValue;
      case SettingKind::Int:
        return Q(m_value.stringValue).toInt();
      case SettingKind::Number:
        return Q(m_value.stringValue).toDouble();
      case SettingKind::None:
        return {};
      default:
        break;
    }
  }
  return Q(m_value.stringValue);
}

bool CStateEntry::Apply(const StateValue& value)
{
  StateValue next = value;
  if (next.key.kind == StateKeyKind::Setting)
    next.exists = next.setting.kind != SettingKind::None;
  const bool changed = next.boolValue != m_value.boolValue ||
                       next.stringValue != m_value.stringValue || next.exists != m_value.exists ||
                       !(next.setting == m_value.setting);
  m_value.boolValue = next.boolValue;
  m_value.stringValue = next.stringValue;
  m_value.exists = next.exists;
  m_value.setting = next.setting;
  return changed;
}

void CStateEntry::Notify()
{
  const bool valueChange = m_old.boolValue != m_value.boolValue ||
                           m_old.stringValue != m_value.stringValue ||
                           m_old.setting.kind != m_value.setting.kind;
  const bool existsChange = m_old.exists != m_value.exists;
  const bool settingChange = m_old.setting.enabled != m_value.setting.enabled ||
                             m_old.setting.visible != m_value.setting.visible;
  m_old = m_value;
  if (valueChange)
    Q_EMIT valueChanged();
  if (existsChange)
    Q_EMIT existsChanged();
  if (settingChange)
    Q_EMIT settingChanged();
}

void CStateEntry::connectNotify(const QMetaMethod& signal)
{
  if (m_value.key.kind == StateKeyKind::WeatherData &&
      signal.enclosingMetaObject() == &CStateEntry::staticMetaObject)
    m_hub.Subscribe(STATE_WEATHER, 1);
}

void CStateEntry::disconnectNotify(const QMetaMethod& signal)
{
  if (m_value.key.kind == StateKeyKind::WeatherData &&
      signal.enclosingMetaObject() == &CStateEntry::staticMetaObject)
    m_hub.Subscribe(STATE_WEATHER, -1);
}

bool CWindowEntry::Apply(const StateValue& value)
{
  const bool changed = !(value.window == m_state);
  m_state = value.window;
  return changed;
}

void CWindowEntry::Notify()
{
  const WindowStatus old = std::exchange(m_old, m_state);
  if (old.active != m_state.active)
    Q_EMIT activeChanged();
  if (old.visible != m_state.visible)
    Q_EMIT visibleChanged();
  if (old.topmost != m_state.topmost)
    Q_EMIT topmostChanged();
}

bool CAddonEntry::Apply(const StateValue& value)
{
  const bool changed = !(value.addon == m_state);
  m_state = value.addon;
  return changed;
}

void CAddonEntry::Notify()
{
  const AddonStatus old = std::exchange(m_old, m_state);
  if (old.installed != m_state.installed)
    Q_EMIT installedChanged();
  if (old.enabled != m_state.enabled)
    Q_EMIT enabledChanged();
  if (old.name != m_state.name)
    Q_EMIT nameChanged();
  if (old.version != m_state.version)
    Q_EMIT versionChanged();
  if (old.icon != m_state.icon)
    Q_EMIT iconChanged();
}

// Hub

CStateHub::CStateHub(IBackend* backend)
  : m_backend(backend),
    m_windows(Owned(new CKodiWindows(*this, this))),
    m_skin(Owned(new CKodiSkin(*this, this))),
    m_library(Owned(new CKodiLibrary(*this, this))),
    m_clock(Owned(new CKodiClock(*this, this))),
    m_weather(Owned(new CKodiWeather(*this, this))),
    m_system(Owned(new CKodiSystem(*this, this))),
    m_addons(Owned(new CKodiAddons(*this, this))),
    m_volume(Owned(new CKodiVolume(*this, this))),
    m_player(Owned(new CKodiPlayer(*this, this))),
    m_settings(Owned(new CKodiSettings(*this, this))),
    m_objects{m_windows, m_skin,   m_library, m_clock,          m_weather,
              m_system,  m_volume, m_player,  m_player->Item()}
{
#ifdef HAVE_DEBUG_TOOLS
  m_statsEnabled = PollStatsEnabled();
#endif
  g_hub = this;
}

CStateHub::~CStateHub()
{
  g_hub = nullptr;
  // children unsubscribe as they go, while the counts still exist
  const QObjectList children = this->children();
  for (QObject* child : children)
    delete child;
}

CStateHub* CStateHub::Instance()
{
  return g_hub;
}

void CStateHub::Update(int64_t nowMs)
{
  if (m_inUpdate)
    return;
  m_inUpdate = true;
  const auto start = m_statsEnabled ? std::chrono::steady_clock::now()
                                    : std::chrono::steady_clock::time_point{};
  const bool frame = nowMs != m_now;
  m_now = nowMs;
  m_frames += frame;
  ++m_stats.frames;
  FlushSubscriptions();
  if (m_backend && m_backend->TakeStateChanges(m_batch))
  {
    ++m_stats.batches;
    ++m_statsBatches;
    Apply(m_batch);
  }
  m_batch.Clear();
  if (frame)
    ReadNextWaiting();
  m_player->Advance(nowMs);
  m_inUpdate = false;

  if (m_statsEnabled)
  {
    m_statsTime += std::chrono::steady_clock::now() - start;
    if (++m_statsFrames >= 600)
    {
      using Ms = std::chrono::duration<double, std::milli>;
      std::fprintf(stderr,
                   "QtUi state: frames=%d batches=%d samples=%d window=%d ms/frame=%.4f "
                   "entries=%zu elements=%zu lists=%zu conditions=%zu subscribed=0x%x\n",
                   m_statsFrames, m_statsBatches, m_statsSamples, m_player->TakeWindowChanges(),
                   Ms(m_statsTime).count() / m_statsFrames,
                   m_entries.size() + m_windowEntries.size() + m_addonEntries.size(),
                   m_stats.elements, m_lists.size(), m_stats.conditions, m_subscribed);
      m_statsFrames = 0;
      m_statsBatches = 0;
      m_statsSamples = 0;
      m_statsTime = {};
    }
  }
}

void CStateHub::Apply(const StateBatch& batch)
{
  const uint32_t changed = batch.changed;
  if (changed & STATE_WINDOWS)
    m_windows->Apply(batch.windows);
  if (changed & STATE_SKIN)
    m_skin->Apply(batch.skin);
  if (changed & STATE_LIBRARY)
    m_library->Apply(batch.library);
  if (changed & (STATE_CLOCK | STATE_CLOCK_SECONDS))
    m_clock->Apply(batch.clock);
  if (changed & STATE_WEATHER)
    m_weather->Apply(batch.weather);
  if (changed & STATE_SYSTEM)
    m_system->Apply(batch.system);
  if (changed & STATE_VOLUME)
    m_volume->Apply(batch.volume);
  if (changed & STATE_PLAYER)
    m_player->Apply(batch.player);
  if (changed & STATE_PLAYBACK_CLOCK)
  {
    m_player->ApplySample(batch.playback, m_now);
    ++m_statsSamples;
  }
  if (changed & STATE_PLAYING_ITEM)
    m_player->Item()->Apply(batch.playingItem);
  if (changed & STATE_PLAYER_DETAILS)
    m_player->ApplyDetails(batch.playerDetails);
  if (changed & STATE_SUBTITLES)
  {
    m_subtitles = batch.subtitles;
    ++m_subtitlesSequence;
  }

  m_changedEntries.clear();
  m_changedWindows.clear();
  m_changedAddons.clear();
  for (const StateValue& value : batch.values)
  {
    const StateKey key = Normalize(value.key);
    switch (key.kind)
    {
      case StateKeyKind::Window:
        if (auto it = m_windowEntries.find(key); it != m_windowEntries.end() && it->second->Apply(value))
          m_changedWindows.push_back(it->second);
        break;
      case StateKeyKind::Addon:
        if (auto it = m_addonEntries.find(key); it != m_addonEntries.end() && it->second->Apply(value))
          m_changedAddons.push_back(it->second);
        break;
      default:
        if (auto it = m_entries.find(key); it != m_entries.end() && it->second->Apply(value))
          m_changedEntries.push_back(it->second);
        break;
    }
  }

  // Everything is stored before anything notifies: bindings see the whole frame.
  for (CStateObject* object : m_objects)
    object->Notify();
  for (CStateEntry* entry : m_changedEntries)
    entry->Notify();
  for (CWindowEntry* entry : m_changedWindows)
    entry->Notify();
  for (CAddonEntry* entry : m_changedAddons)
    entry->Notify();

  for (const auto& [handle, state] : batch.lists)
  {
    auto it = m_lists.find(handle);
    if (it == m_lists.end() || !it->second)
      continue;
    if (auto waiting = m_waiting.find(handle); waiting != m_waiting.end())
      waiting->second.state = state;
    else if (it->second->Waits(state))
      m_waiting.emplace(handle, WaitingList{state, m_frames});
    else
      it->second->ApplyState(state);
  }
  for (const auto& [handle, state] : batch.mediaWindows)
  {
    auto it = m_mediaWindows.find(handle);
    if (it != m_mediaWindows.end() && it->second)
      it->second->Apply(state);
  }
  for (const auto& [handle, state] : batch.tv)
  {
    auto it = m_tvs.find(handle);
    if (it != m_tvs.end() && it->second)
      it->second->Apply(state);
  }
  for (const auto& [handle, guide] : batch.guides)
  {
    auto it = m_tvs.find(handle);
    if (it != m_tvs.end() && it->second)
      it->second->ApplyGuide(guide);
  }
  std::map<int, std::vector<const RowUpdate*>> rows;
  for (const RowUpdate& update : batch.rows)
    rows[update.handle].push_back(&update);
  for (const auto& [handle, updates] : rows)
  {
    auto it = m_lists.find(handle);
    if (it != m_lists.end() && it->second)
      it->second->ApplyRows(updates);
  }
  for (const auto& [request, details] : batch.details)
  {
    const auto it = m_detailRequests.find(request);
    if (it == m_detailRequests.end())
      continue;
    const QPointer<CMediaItem> item = it->second;
    m_detailRequests.erase(it);
    if (item)
      item->ApplyDetails(details);
  }

  if (changed & ~(STATE_PLAYBACK_CLOCK | STATE_CLOCK_SECONDS | STATE_LISTS | STATE_ITEMS |
                  STATE_MEDIA_WINDOW))
    ++m_revision;
}

void CStateHub::Subscribe(uint32_t domain, int delta)
{
  const int bit = std::countr_zero(domain);
  int& count = m_subscribers[bit];
  count = std::max(0, count + delta);
  if (count > 0)
    m_subscribed |= domain;
  else
    m_subscribed &= ~domain;
}

void CStateHub::FlushSubscriptions()
{
  if (m_subscribed == m_sentSubscribed)
    return;
  m_sentSubscribed = m_subscribed;
  if (m_backend)
    m_backend->SubscribeState(m_subscribed);
}

StateValue CStateHub::Watch(const StateKey& key)
{
  if (m_backend)
    return m_backend->WatchState(key);
  StateValue value;
  value.key = key;
  return value;
}

CStateEntry* CStateHub::Entry(const StateKey& raw)
{
  const StateKey key = Normalize(raw);
  if (key.key.empty())
    return nullptr;
  auto it = m_entries.find(key);
  if (it != m_entries.end())
    return it->second;
  auto* entry = Owned(new CStateEntry(*this, key, this));
  entry->Apply(Watch(key));
  entry->Notify();
  m_entries.emplace(key, entry);
  return entry;
}

CWindowEntry* CStateHub::WindowEntry(const QString& window)
{
  const StateKey key = Normalize({StateKeyKind::Window, {}, window.toStdString()});
  if (key.key.empty())
    return nullptr;
  auto it = m_windowEntries.find(key);
  if (it != m_windowEntries.end())
    return it->second;
  auto* entry = Owned(new CWindowEntry(key, this));
  entry->Apply(Watch(key));
  entry->Notify();
  m_windowEntries.emplace(key, entry);
  return entry;
}

CAddonEntry* CStateHub::AddonEntry(const QString& addonId, bool later)
{
  const StateKey key{StateKeyKind::Addon, {}, addonId.toStdString()};
  if (key.key.empty())
    return nullptr;
  const auto watch = [this, key](CAddonEntry* entry)
  {
    entry->Apply(Watch(key));
    entry->Notify();
  };
  auto it = m_addonEntries.find(key);
  if (it != m_addonEntries.end())
  {
    if (!later && std::erase(m_addonsLater, it->second))
      watch(it->second);
    return it->second;
  }
  auto* entry = Owned(new CAddonEntry(key, this));
  m_addonEntries.emplace(key, entry);
  if (later && m_backend &&
      m_backend->Later(
          [hub = QPointer<CStateHub>(this), entry, watch]
          {
            if (hub && std::erase(hub->m_addonsLater, entry))
              watch(entry);
          }))
    m_addonsLater.push_back(entry);
  else
    watch(entry);
  return entry;
}

void CStateHub::AddList(int handle, CItemListModel* model)
{
  m_lists[handle] = model;
}

void CStateHub::RemoveList(int handle)
{
  m_lists.erase(handle);
  m_waiting.erase(handle);
}

void CStateHub::ReadWaiting(int handle)
{
  auto waiting = m_waiting.extract(handle);
  if (!waiting)
    return;
  if (auto it = m_lists.find(handle); it != m_lists.end() && it->second)
    it->second->ApplyState(waiting.mapped().state);
}

void CStateHub::ReadNextWaiting()
{
  int next = -1;
  int order = 0;
  for (const auto& [handle, waiting] : m_waiting)
  {
    const auto it = m_lists.find(handle);
    const int its = it != m_lists.end() && it->second ? it->second->readOrder() : 0;
    if (waiting.since < m_frames && (next < 0 || its < order))
    {
      next = handle;
      order = its;
    }
  }
  if (next >= 0)
    ReadWaiting(next);
}

void CStateHub::AddMediaWindow(int handle, CMediaWindow* window)
{
  m_mediaWindows[handle] = window;
}

void CStateHub::RemoveMediaWindow(int handle)
{
  m_mediaWindows.erase(handle);
}

void CStateHub::AddTv(int handle, CTvModel* model)
{
  m_tvs[handle] = model;
}

void CStateHub::RemoveTv(int handle)
{
  m_tvs.erase(handle);
}

bool CStateHub::RequestDetails(CMediaItem* item, const std::string& mediaType, int dbId)
{
  if (!m_backend)
    return false;
  // between rendezvous the request goes out at the next one, the Qt thread not waiting for it
  if (m_backend->Later(
          [hub = QPointer<CStateHub>(this), item = QPointer<CMediaItem>(item), mediaType, dbId]
          {
            // also forgets the requests of items gone meanwhile
            if (hub && std::erase(hub->m_detailsLater, item) && item)
              hub->RequestDetails(item, mediaType, dbId);
          }))
  {
    m_detailsLater.emplace_back(item);
    return true;
  }
  const int request = m_backend->RequestItemDetails(mediaType, dbId);
  if (request == 0)
    return false;
  m_detailRequests[request] = item;
  return true;
}

void CStateHub::CancelDetails(CMediaItem* item)
{
  std::erase_if(m_detailRequests, [item](const auto& request) { return request.second == item; });
  std::erase(m_detailsLater, item);
}

void CStateHub::AdvanceClock(int64_t nowMs)
{
  if (!m_inUpdate)
    m_player->Advance(nowMs);
}

bool CStateHub::ClockRunning() const
{
  return (m_subscribed & STATE_PLAYBACK_CLOCK) && m_player->IsRunning();
}

uint32_t CStateHub::SendPlayerCommand(PlayerCommandKind kind, int64_t value, float speed)
{
  PlayerCommand command;
  command.id = ++m_command;
  command.kind = kind;
  command.value = value;
  command.speed = speed;
  if (m_backend)
    m_backend->SendPlayerCommand(command);
  return command.id;
}

void CStateHub::Execute(const std::string& builtin)
{
  if (m_backend)
    m_backend->ExecuteBuiltin(InputWindowId(), builtin);
}

void CStateHub::SetSetting(const std::string& id, const std::string& value)
{
  if (m_backend)
    m_backend->SetSetting(id, value);
}

std::string CStateHub::ExpandCondition(const std::string& condition) const
{
  return m_backend ? m_backend->ExpandCondition(condition) : condition;
}

// Kodi.settings

QObject* CKodiSettings::setting(const QString& id)
{
  return m_hub.Entry({StateKeyKind::Setting, {}, id.toStdString()});
}

void CKodiSettings::set(const QString& id, const QVariant& value)
{
  // as the settings write their values
  const QString text = value.typeId() == QMetaType::Bool ? (value.toBool() ? "true" : "false")
                                                          : value.toString();
  m_hub.SetSetting(id.toStdString(), text.toStdString());
}

SStateStats CStateHub::Stats() const
{
  SStateStats stats = m_stats;
  stats.entries = m_entries.size() + m_windowEntries.size() + m_addonEntries.size();
  stats.lists = m_lists.size();
  stats.subscribed = m_subscribed;
  return stats;
}

size_t CStateHub::SKeyHash::operator()(const StateKey& key) const
{
  const size_t h = std::hash<std::string>{}(key.key);
  return h ^ (std::hash<std::string>{}(key.window) << 1) ^ (static_cast<size_t>(key.kind) << 3);
}

// Elements

CStateElement::CStateElement(QObject* parent) : QObject(parent)
{
  if (CStateHub* hub = CStateHub::Instance())
    hub->CountElement(1);
}

CStateElement::~CStateElement()
{
  Disconnect();
  if (CStateHub* hub = CStateHub::Instance())
    hub->CountElement(-1);
}

void CStateElement::componentComplete()
{
  m_complete = true;
  Attach();
}

void CStateElement::KeyChanged()
{
  if (m_complete)
    Attach();
}

void CStateElement::Disconnect()
{
  for (QMetaObject::Connection& connection : m_connections)
    QObject::disconnect(connection);
}

// SkinSetting

void CSkinSettingElement::setName(const QString& name)
{
  if (m_name == name)
    return;
  m_name = name;
  Q_EMIT nameChanged();
  KeyChanged();
}

void CSkinSettingElement::setString(bool string)
{
  if (m_string == string)
    return;
  m_string = string;
  Q_EMIT stringChanged();
  KeyChanged();
}

QVariant CSkinSettingElement::value() const
{
  if (m_string)
    return m_entry ? Q(m_entry->StringValue()) : QString();
  return m_entry && m_entry->BoolValue();
}

void CSkinSettingElement::setValue(const QVariant& value)
{
  CStateHub* hub = CStateHub::Instance();
  if (!hub || m_name.isEmpty())
    return;
  if (m_string)
    hub->Skin()->setString(m_name, value.toString());
  else
    hub->Skin()->setBool(m_name, value.toBool());
}

bool CSkinSettingElement::isSet() const
{
  if (!m_entry)
    return false;
  return m_string ? !m_entry->StringValue().empty() : m_entry->BoolValue();
}

void CSkinSettingElement::Attach()
{
  const QVariant old = value();
  Disconnect();
  CStateHub* hub = CStateHub::Instance();
  m_entry = hub ? hub->Entry({m_string ? StateKeyKind::SkinString : StateKeyKind::SkinBool, {},
                              m_name.toStdString()})
                : nullptr;
  if (m_entry)
    m_connections[0] = connect(m_entry, &CStateEntry::valueChanged, this,
                               &CSkinSettingElement::valueChanged);
  if (value() != old)
    Q_EMIT valueChanged();
}

// WindowProperty

void CWindowPropertyElement::setWindow(const QString& window)
{
  if (m_window == window)
    return;
  m_window = window;
  Q_EMIT windowChanged();
  KeyChanged();
}

void CWindowPropertyElement::setName(const QString& name)
{
  if (m_name == name)
    return;
  m_name = name;
  Q_EMIT nameChanged();
  KeyChanged();
}

QString CWindowPropertyElement::value() const
{
  return m_entry ? Q(m_entry->StringValue()) : QString();
}

bool CWindowPropertyElement::exists() const
{
  return m_entry && m_entry->exists();
}

void CWindowPropertyElement::set(const QString& value)
{
  if (CStateHub* hub = CStateHub::Instance(); hub && !m_name.isEmpty())
    hub->Execute("SetProperty(" + QuoteBuiltinParam(m_name.toStdString()) + "," +
                 QuoteBuiltinParam(value.toStdString()) + "," +
                 QuoteBuiltinParam(m_window.toStdString()) + ")");
}

void CWindowPropertyElement::clear()
{
  if (CStateHub* hub = CStateHub::Instance(); hub && !m_name.isEmpty())
    hub->Execute("ClearProperty(" + QuoteBuiltinParam(m_name.toStdString()) + "," +
                 QuoteBuiltinParam(m_window.toStdString()) + ")");
}

void CWindowPropertyElement::Attach()
{
  const QString oldValue = value();
  const bool oldExists = exists();
  Disconnect();
  CStateHub* hub = CStateHub::Instance();
  m_entry = hub ? hub->Entry({StateKeyKind::WindowProperty, m_window.toStdString(),
                              m_name.toStdString()})
                : nullptr;
  if (m_entry)
  {
    m_connections[0] = connect(m_entry, &CStateEntry::valueChanged, this,
                               &CWindowPropertyElement::valueChanged);
    m_connections[1] = connect(m_entry, &CStateEntry::existsChanged, this,
                               &CWindowPropertyElement::existsChanged);
  }
  if (value() != oldValue)
    Q_EMIT valueChanged();
  if (exists() != oldExists)
    Q_EMIT existsChanged();
}

// AddonStatus

void CAddonStatusElement::setAddonId(const QString& id)
{
  if (m_addonId == id)
    return;
  m_addonId = id;
  Q_EMIT addonIdChanged();
  KeyChanged();
}

void CAddonStatusElement::Attach()
{
  const AddonStatus old{installed(), enabled(), name().toStdString(), version().toStdString(),
                        icon().toStdString()};
  Disconnect();
  CStateHub* hub = CStateHub::Instance();
  m_entry = hub ? hub->AddonEntry(m_addonId) : nullptr;
  if (m_entry)
  {
    m_connections[0] = connect(m_entry, &CAddonEntry::installedChanged, this,
                               &CAddonStatusElement::installedChanged);
    m_connections[1] = connect(m_entry, &CAddonEntry::enabledChanged, this,
                               &CAddonStatusElement::enabledChanged);
    m_connections[2] =
        connect(m_entry, &CAddonEntry::nameChanged, this, &CAddonStatusElement::nameChanged);
    m_connections[3] = connect(m_entry, &CAddonEntry::versionChanged, this,
                               &CAddonStatusElement::versionChanged);
    m_connections[4] =
        connect(m_entry, &CAddonEntry::iconChanged, this, &CAddonStatusElement::iconChanged);
  }
  if (old.installed != installed())
    Q_EMIT installedChanged();
  if (old.enabled != enabled())
    Q_EMIT enabledChanged();
  if (Q(old.name) != name())
    Q_EMIT nameChanged();
  if (Q(old.version) != version())
    Q_EMIT versionChanged();
  if (Q(old.icon) != icon())
    Q_EMIT iconChanged();
}

// WindowStatus

void CWindowStatusElement::setWindow(const QString& window)
{
  if (m_window == window)
    return;
  m_window = window;
  Q_EMIT windowChanged();
  KeyChanged();
}

void CWindowStatusElement::Attach()
{
  const WindowStatus old{active(), visible(), topmost()};
  Disconnect();
  CStateHub* hub = CStateHub::Instance();
  m_entry = hub ? hub->WindowEntry(m_window) : nullptr;
  if (m_entry)
  {
    m_connections[0] = connect(m_entry, &CWindowEntry::activeChanged, this,
                               &CWindowStatusElement::activeChanged);
    m_connections[1] = connect(m_entry, &CWindowEntry::visibleChanged, this,
                               &CWindowStatusElement::visibleChanged);
    m_connections[2] = connect(m_entry, &CWindowEntry::topmostChanged, this,
                               &CWindowStatusElement::topmostChanged);
  }
  if (old.active != active())
    Q_EMIT activeChanged();
  if (old.visible != visible())
    Q_EMIT visibleChanged();
  if (old.topmost != topmost())
    Q_EMIT topmostChanged();
}

// Setting

void CSettingElement::setSettingId(const QString& id)
{
  if (m_id == id)
    return;
  m_id = id;
  Q_EMIT settingIdChanged();
  KeyChanged();
}

void CSettingElement::setValue(const QVariant& value)
{
  if (CStateHub* hub = CStateHub::Instance(); hub && !m_id.isEmpty())
    hub->Settings()->set(m_id, value);
}

void CSettingElement::Attach()
{
  const QVariant oldValue = value();
  const bool oldExists = exists();
  const bool oldEnabled = enabled();
  const bool oldVisible = visible();
  Disconnect();
  CStateHub* hub = CStateHub::Instance();
  m_entry = hub ? hub->Entry({StateKeyKind::Setting, {}, m_id.toStdString()}) : nullptr;
  if (m_entry)
  {
    m_connections[0] =
        connect(m_entry, &CStateEntry::valueChanged, this, &CSettingElement::valueChanged);
    m_connections[1] =
        connect(m_entry, &CStateEntry::existsChanged, this, &CSettingElement::existsChanged);
    m_connections[2] =
        connect(m_entry, &CStateEntry::settingChanged, this, &CSettingElement::enabledChanged);
    m_connections[3] =
        connect(m_entry, &CStateEntry::settingChanged, this, &CSettingElement::visibleChanged);
  }
  if (value() != oldValue)
    Q_EMIT valueChanged();
  if (exists() != oldExists)
    Q_EMIT existsChanged();
  if (enabled() != oldEnabled)
    Q_EMIT enabledChanged();
  if (visible() != oldVisible)
    Q_EMIT visibleChanged();
}

void KODI::QTUI::RegisterStateTypes(const char* uri)
{
  qmlRegisterType<CSettingElement>(uri, 1, 0, "Setting");
  qmlRegisterType<CSkinSettingElement>(uri, 1, 0, "SkinSetting");
  qmlRegisterType<CWindowPropertyElement>(uri, 1, 0, "WindowProperty");
  qmlRegisterType<CAddonStatusElement>(uri, 1, 0, "AddonStatus");
  qmlRegisterType<CWindowStatusElement>(uri, 1, 0, "WindowStatus");
}

std::string KODI::QTUI::QuoteBuiltinParam(const std::string& param)
{
  std::string quoted = "\"";
  for (const char c : param)
  {
    if (c == '"' || c == '\\')
      quoted += '\\';
    quoted += c;
  }
  quoted += '"';
  return quoted;
}

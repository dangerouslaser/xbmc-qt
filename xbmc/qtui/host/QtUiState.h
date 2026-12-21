/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "QtUiBackend.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

#include <QtCore/QDateTime>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QVariant>
#include <QtQml/QQmlParserStatus>

namespace KODI::QTUI
{

class CStateHub;
class CItemListModel;
class CMediaWindow;
class CMediaItem;
class CTvModel;

/*!
 * \brief Base of the objects of Kodi's state singletons (Kodi.player, Kodi.clock, ...).
 *
 * The hub applies a frame's changes to all of them before any of them notifies, so that
 * bindings see one consistent frame of the application.
 */
class CStateObject : public QObject
{
  Q_OBJECT

public:
  CStateObject(CStateHub& hub, QObject* parent);

  //! Notify what changed since the last call.
  virtual void Notify() = 0;

protected:
  //! Count a binding to \p signal as a user of \p domain while it is connected.
  void Subscription(const QMetaMethod& signal, uint32_t domain, int delta);

  CStateHub& m_hub;
};

class CKodiWindows : public CStateObject
{
  Q_OBJECT
  Q_PROPERTY(int active READ active NOTIFY activeChanged)
  Q_PROPERTY(QString activeName READ activeName NOTIFY activeNameChanged)
  Q_PROPERTY(QVariantList dialogs READ dialogs NOTIFY dialogsChanged)
  Q_PROPERTY(bool modalDialog READ modalDialog NOTIFY modalDialogChanged)
  Q_PROPERTY(bool visibleModalDialog READ visibleModalDialog NOTIFY visibleModalDialogChanged)

public:
  using CStateObject::CStateObject;

  int active() const { return m_state.active; }
  QString activeName() const { return QString::fromStdString(m_state.activeName); }
  QVariantList dialogs() const;
  bool modalDialog() const { return m_state.modalDialog; }
  bool visibleModalDialog() const { return m_state.visibleModalDialog; }

  //! Window.IsActive(window) and friends, by name or id; the object stays for the process.
  Q_INVOKABLE QObject* status(const QString& window);
  //! Window(window).Property(name): value and exists.
  Q_INVOKABLE QObject* windowProperty(const QString& window, const QString& name);

  void Apply(const WindowsState& state);
  void Notify() override;

Q_SIGNALS:
  void activeChanged();
  void activeNameChanged();
  void dialogsChanged();
  void modalDialogChanged();
  void visibleModalDialogChanged();

private:
  WindowsState m_state;
  WindowsState m_old;
};

class CKodiSkin : public CStateObject
{
  Q_OBJECT
  Q_PROPERTY(QString theme READ theme NOTIFY themeChanged)
  Q_PROPERTY(QString colors READ colors NOTIFY colorsChanged)
  Q_PROPERTY(QString aspectRatio READ aspectRatio NOTIFY aspectRatioChanged)

public:
  using CStateObject::CStateObject;

  QString theme() const { return QString::fromStdString(m_state.theme); }
  QString colors() const { return QString::fromStdString(m_state.colors); }
  QString aspectRatio() const { return QString::fromStdString(m_state.aspectRatio); }

  //! Skin.HasSetting(name): its value is a bool.
  Q_INVOKABLE QObject* setting(const QString& name);
  //! Skin.String(name): its value is a string.
  Q_INVOKABLE QObject* string(const QString& name);
  Q_INVOKABLE void setBool(const QString& name, bool value);
  Q_INVOKABLE void setString(const QString& name, const QString& value);
  Q_INVOKABLE void reset(const QString& name);

  void Apply(const SkinState& state);
  void Notify() override;

Q_SIGNALS:
  void themeChanged();
  void colorsChanged();
  void aspectRatioChanged();

private:
  SkinState m_state;
  SkinState m_old;
};

class CKodiLibrary : public CStateObject
{
  Q_OBJECT
  Q_PROPERTY(bool known READ known NOTIFY knownChanged)
  Q_PROPERTY(bool hasMovies READ hasMovies NOTIFY hasMoviesChanged)
  Q_PROPERTY(bool hasMovieSets READ hasMovieSets NOTIFY hasMovieSetsChanged)
  Q_PROPERTY(bool hasTvShows READ hasTvShows NOTIFY hasTvShowsChanged)
  Q_PROPERTY(bool hasMusicVideos READ hasMusicVideos NOTIFY hasMusicVideosChanged)
  Q_PROPERTY(bool hasVideo READ hasVideo NOTIFY hasVideoChanged)
  Q_PROPERTY(bool hasMusic READ hasMusic NOTIFY hasMusicChanged)
  Q_PROPERTY(bool hasSingles READ hasSingles NOTIFY hasSinglesChanged)
  Q_PROPERTY(bool hasCompilations READ hasCompilations NOTIFY hasCompilationsChanged)
  Q_PROPERTY(bool hasBoxsets READ hasBoxsets NOTIFY hasBoxsetsChanged)
  Q_PROPERTY(bool scanningVideo READ scanningVideo NOTIFY scanningVideoChanged)
  Q_PROPERTY(bool scanningMusic READ scanningMusic NOTIFY scanningMusicChanged)
  Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged)

public:
  using CStateObject::CStateObject;

  bool known() const { return m_state.known; }
  bool hasMovies() const { return m_state.hasMovies; }
  bool hasMovieSets() const { return m_state.hasMovieSets; }
  bool hasTvShows() const { return m_state.hasTvShows; }
  bool hasMusicVideos() const { return m_state.hasMusicVideos; }
  bool hasVideo() const { return HasVideo(m_state); }
  bool hasMusic() const { return m_state.hasMusic; }
  bool hasSingles() const { return m_state.hasSingles; }
  bool hasCompilations() const { return m_state.hasCompilations; }
  bool hasBoxsets() const { return m_state.hasBoxsets; }
  bool scanningVideo() const { return m_state.scanningVideo; }
  bool scanningMusic() const { return m_state.scanningMusic; }
  bool scanning() const { return m_state.scanningVideo || m_state.scanningMusic; }

  void Apply(const LibraryState& state);
  void Notify() override;

Q_SIGNALS:
  void knownChanged();
  void hasMoviesChanged();
  void hasMovieSetsChanged();
  void hasTvShowsChanged();
  void hasMusicVideosChanged();
  void hasVideoChanged();
  void hasMusicChanged();
  void hasSinglesChanged();
  void hasCompilationsChanged();
  void hasBoxsetsChanged();
  void scanningVideoChanged();
  void scanningMusicChanged();
  void scanningChanged();

private:
  static bool HasVideo(const LibraryState& s)
  {
    return s.hasMovies || s.hasTvShows || s.hasMusicVideos;
  }

  LibraryState m_state;
  LibraryState m_old;
};

/*!
 * \brief Kodi.clock: the wall clock as Kodi formats it. It changes once a minute; a binding
 * to timeSeconds or seconds makes it change every second while the binding exists.
 */
class CKodiClock : public CStateObject
{
  Q_OBJECT
  Q_PROPERTY(QDateTime now READ now NOTIFY nowChanged)
  Q_PROPERTY(QString time READ time NOTIFY timeChanged)
  Q_PROPERTY(QString timeSeconds READ timeSeconds NOTIFY timeSecondsChanged)
  Q_PROPERTY(int seconds READ seconds NOTIFY secondsChanged)
  Q_PROPERTY(QString date READ date NOTIFY dateChanged)
  Q_PROPERTY(QString shortDate READ shortDate NOTIFY shortDateChanged)
  Q_PROPERTY(QString timeFormat READ timeFormat NOTIFY formatsChanged)
  Q_PROPERTY(QString dateFormat READ dateFormat NOTIFY formatsChanged)
  Q_PROPERTY(QString am READ am NOTIFY formatsChanged)
  Q_PROPERTY(QString pm READ pm NOTIFY formatsChanged)

public:
  using CStateObject::CStateObject;

  QDateTime now() const { return QDateTime::fromMSecsSinceEpoch(m_state.epochMs); }
  QString time() const { return QString::fromStdString(m_state.time); }
  QString timeSeconds() const { return QString::fromStdString(m_state.timeSeconds); }
  int seconds() const { return static_cast<int>((m_state.epochMs / 1000) % 60); }
  QString date() const { return QString::fromStdString(m_state.date); }
  QString shortDate() const { return QString::fromStdString(m_state.shortDate); }
  QString timeFormat() const { return QString::fromStdString(m_state.timeFormat); }
  QString dateFormat() const { return QString::fromStdString(m_state.dateFormat); }
  QString am() const { return QString::fromStdString(m_state.am); }
  QString pm() const { return QString::fromStdString(m_state.pm); }

  void Apply(const ClockState& state);
  void Notify() override;

Q_SIGNALS:
  void nowChanged();
  void timeChanged();
  void timeSecondsChanged();
  void secondsChanged();
  void dateChanged();
  void shortDateChanged();
  void formatsChanged();

protected:
  void connectNotify(const QMetaMethod& signal) override;
  void disconnectNotify(const QMetaMethod& signal) override;

private:
  ClockState m_state;
  ClockState m_old;
};

/*!
 * \brief Kodi.weather. Weather is fetched and refreshed only while a binding uses it
 * (provider aside, which is a setting).
 */
class CKodiWeather : public CStateObject
{
  Q_OBJECT
  Q_PROPERTY(bool fetched READ fetched NOTIFY fetchedChanged)
  Q_PROPERTY(bool updating READ updating NOTIFY updatingChanged)
  Q_PROPERTY(QString provider READ provider NOTIFY providerChanged)
  Q_PROPERTY(QString location READ location NOTIFY locationChanged)
  Q_PROPERTY(QString lastUpdated READ lastUpdated NOTIFY lastUpdatedChanged)
  Q_PROPERTY(QString condition READ condition NOTIFY conditionChanged)
  Q_PROPERTY(QString temperature READ temperature NOTIFY temperatureChanged)
  Q_PROPERTY(QString feelsLike READ feelsLike NOTIFY feelsLikeChanged)
  Q_PROPERTY(QString humidity READ humidity NOTIFY humidityChanged)
  Q_PROPERTY(QString wind READ wind NOTIFY windChanged)
  Q_PROPERTY(QString icon READ icon NOTIFY iconChanged)
  Q_PROPERTY(QString fanartCode READ fanartCode NOTIFY fanartCodeChanged)

public:
  using CStateObject::CStateObject;

#define QTUI_WEATHER_STRING(name) \
  QString name() const { return QString::fromStdString(m_state.name); }
  bool fetched() const { return m_state.fetched; }
  bool updating() const { return m_state.updating; }
  QTUI_WEATHER_STRING(provider)
  QTUI_WEATHER_STRING(location)
  QTUI_WEATHER_STRING(lastUpdated)
  QTUI_WEATHER_STRING(condition)
  QTUI_WEATHER_STRING(temperature)
  QTUI_WEATHER_STRING(feelsLike)
  QTUI_WEATHER_STRING(humidity)
  QTUI_WEATHER_STRING(wind)
  QTUI_WEATHER_STRING(icon)
  QTUI_WEATHER_STRING(fanartCode)
#undef QTUI_WEATHER_STRING

  //! Weather.Data(key), e.g. "Daily.1.HighTemperature"; its value is a string.
  Q_INVOKABLE QObject* data(const QString& key);

  void Apply(const WeatherState& state);
  void Notify() override;

Q_SIGNALS:
  void fetchedChanged();
  void updatingChanged();
  void providerChanged();
  void locationChanged();
  void lastUpdatedChanged();
  void conditionChanged();
  void temperatureChanged();
  void feelsLikeChanged();
  void humidityChanged();
  void windChanged();
  void iconChanged();
  void fanartCodeChanged();

protected:
  void connectNotify(const QMetaMethod& signal) override;
  void disconnectNotify(const QMetaMethod& signal) override;

private:
  WeatherState m_state;
  WeatherState m_old;
};

class CKodiSystem : public CStateObject
{
  Q_OBJECT
  Q_PROPERTY(QString profileName READ profileName NOTIFY profileNameChanged)
  Q_PROPERTY(QString profileThumb READ profileThumb NOTIFY profileThumbChanged)
  Q_PROPERTY(bool hasPvrClient READ hasPvrClient NOTIFY hasPvrClientChanged)
  Q_PROPERTY(bool discPresent READ discPresent NOTIFY discPresentChanged)
  Q_PROPERTY(QString discLabel READ discLabel NOTIFY discLabelChanged)

public:
  using CStateObject::CStateObject;

  QString profileName() const { return QString::fromStdString(m_state.profileName); }
  QString profileThumb() const { return QString::fromStdString(m_state.profileThumb); }
  bool hasPvrClient() const { return m_state.hasPvrClient; }
  bool discPresent() const { return m_state.discPresent; }
  QString discLabel() const { return QString::fromStdString(m_state.discLabel); }

  void Apply(const SystemState& state);
  void Notify() override;

Q_SIGNALS:
  void profileNameChanged();
  void profileThumbChanged();
  void hasPvrClientChanged();
  void discPresentChanged();
  void discLabelChanged();

private:
  SystemState m_state;
  SystemState m_old;
};

class CKodiAddons : public CStateObject
{
  Q_OBJECT

public:
  using CStateObject::CStateObject;

  //! System.HasAddon(id) and friends: installed, enabled, name, version, icon.
  Q_INVOKABLE QObject* status(const QString& addonId);

  void Notify() override {}
};

class CKodiVolume : public CStateObject
{
  Q_OBJECT
  Q_PROPERTY(qreal level READ level NOTIFY levelChanged)
  Q_PROPERTY(int percent READ percent NOTIFY percentChanged)
  Q_PROPERTY(bool muted READ muted NOTIFY mutedChanged)

public:
  using CStateObject::CStateObject;

  qreal level() const { return m_state.level; }
  int percent() const { return Percent(m_state); }
  bool muted() const { return m_state.muted; }

  //! \param level 0..1
  Q_INVOKABLE void setLevel(qreal level);
  Q_INVOKABLE void toggleMute();

  void Apply(const VolumeState& state);
  void Notify() override;

Q_SIGNALS:
  void levelChanged();
  void percentChanged();
  void mutedChanged();

private:
  static int Percent(const VolumeState& s) { return qRound(s.level * 100); }

  VolumeState m_state;
  VolumeState m_old;
};

//! Kodi.player.item, a MediaItem: holds the playing item until the hub notifies.
class CKodiPlayingItem : public CStateObject
{
  Q_OBJECT

public:
  CKodiPlayingItem(CStateHub& hub, QObject* parent);

  CMediaItem* Item() const { return m_item; }
  void Apply(const ItemData& state) { m_state = state; }
  void Notify() override;

private:
  ItemData m_state;
  CMediaItem* m_item;
};

/*!
 * \brief Kodi.player. Playback time is derived from a sample with the frame's clock; it
 * changes every frame while playing and a binding uses position, progress or remaining,
 * and once a second for seconds. A new sample close to the derived time is eased into over
 * half a second, so that time never goes back while playing. Commands go to the backend's
 * queue; a seek's target is the position until the player has made it.
 */
class CKodiPlayer : public CStateObject
{
  Q_OBJECT
  Q_PROPERTY(bool active READ active NOTIFY activeChanged)
  Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)
  Q_PROPERTY(bool paused READ paused NOTIFY pausedChanged)
  Q_PROPERTY(bool hasVideo READ hasVideo NOTIFY hasVideoChanged)
  Q_PROPERTY(bool hasAudio READ hasAudio NOTIFY hasAudioChanged)
  Q_PROPERTY(bool hasGame READ hasGame NOTIFY hasGameChanged)
  Q_PROPERTY(bool isRemote READ isRemote NOTIFY isRemoteChanged)
  Q_PROPERTY(bool isLive READ isLive NOTIFY isLiveChanged)
  Q_PROPERTY(bool caching READ caching NOTIFY cachingChanged)
  Q_PROPERTY(bool canSeek READ canSeek NOTIFY canSeekChanged)
  Q_PROPERTY(bool canPause READ canPause NOTIFY canPauseChanged)
  Q_PROPERTY(qreal speed READ speed NOTIFY speedChanged)
  Q_PROPERTY(qreal tempo READ tempo NOTIFY tempoChanged)
  Q_PROPERTY(bool seeking READ seeking NOTIFY seekingChanged)
  Q_PROPERTY(int seekStep READ seekStep NOTIFY seekStepChanged)
  Q_PROPERTY(int cacheLevel READ cacheLevel NOTIFY cacheLevelChanged)
  Q_PROPERTY(QString endTime READ endTime NOTIFY endTimeChanged)
  Q_PROPERTY(bool showInfo READ showInfo NOTIFY showInfoChanged)
  Q_PROPERTY(QString channelInput READ channelInput NOTIFY channelInputChanged)
  Q_PROPERTY(int position READ position NOTIFY positionChanged)
  Q_PROPERTY(int seconds READ seconds NOTIFY secondsChanged)
  Q_PROPERTY(int duration READ duration NOTIFY durationChanged)
  //! Live TV: position 0 on the wall clock (epoch ms; 0 if the stream has none), and where
  //! the timeshift buffer begins (a position); duration is the live edge
  Q_PROPERTY(qreal liveOrigin READ liveOrigin NOTIFY liveWindowChanged)
  Q_PROPERTY(int bufferStart READ bufferStart NOTIFY liveWindowChanged)
  Q_PROPERTY(qreal progress READ progress NOTIFY progressChanged)
  Q_PROPERTY(int remaining READ remaining NOTIFY remainingChanged)
  Q_PROPERTY(int seekTarget READ seekTarget NOTIFY seekTargetChanged)
  Q_PROPERTY(int cached READ cached NOTIFY cachedChanged)
  Q_PROPERTY(bool seekPending READ seekPending NOTIFY seekPendingChanged)
  Q_PROPERTY(int chapter READ chapter NOTIFY chapterChanged)
  Q_PROPERTY(QVariantList chapters READ chapters NOTIFY detailsChanged)
  Q_PROPERTY(QVariantList audioStreams READ audioStreams NOTIFY detailsChanged)
  Q_PROPERTY(int audioStream READ audioStream NOTIFY detailsChanged)
  Q_PROPERTY(QVariantList subtitleStreams READ subtitleStreams NOTIFY detailsChanged)
  Q_PROPERTY(int subtitleStream READ subtitleStream NOTIFY detailsChanged)
  Q_PROPERTY(bool subtitlesOn READ subtitlesOn NOTIFY detailsChanged)
  Q_PROPERTY(QVariantMap video READ video NOTIFY detailsChanged)
  Q_PROPERTY(bool hasMenu READ hasMenu NOTIFY detailsChanged)
  Q_PROPERTY(int playlistPosition READ playlistPosition NOTIFY detailsChanged)
  Q_PROPERTY(int playlistLength READ playlistLength NOTIFY detailsChanged)
  Q_PROPERTY(QVariantMap live READ live NOTIFY detailsChanged)
  Q_PROPERTY(QObject* item READ item CONSTANT)

public:
  CKodiPlayer(CStateHub& hub, QObject* parent);

  bool active() const { return m_state.active; }
  bool playing() const { return Playing(m_state); }
  bool paused() const { return m_state.paused; }
  bool hasVideo() const { return m_state.hasVideo; }
  bool hasAudio() const { return m_state.hasAudio; }
  bool hasGame() const { return m_state.hasGame; }
  bool isRemote() const { return m_state.isRemote; }
  bool isLive() const { return m_state.isLive; }
  bool caching() const { return m_state.caching; }
  bool canSeek() const { return m_state.canSeek; }
  bool canPause() const { return m_state.canPause; }
  qreal speed() const { return m_state.speed; }
  qreal tempo() const { return m_state.tempo; }
  bool seeking() const { return m_state.seeking; }
  int seekStep() const { return m_state.seekStep; }
  int cacheLevel() const { return m_state.cacheLevel; }
  QString endTime() const { return QString::fromStdString(m_state.endTime); }
  bool showInfo() const { return m_state.showInfo; }
  QString channelInput() const { return QString::fromStdString(m_state.channelInput); }
  int position() const { return static_cast<int>(m_position); }
  int seconds() const { return static_cast<int>(m_position / 1000); }
  int duration() const { return static_cast<int>(m_sample.totalMs); }
  qreal liveOrigin() const { return static_cast<qreal>(m_sample.originEpochMs); }
  int bufferStart() const { return static_cast<int>(m_sample.minMs); }
  qreal progress() const;
  int remaining() const { return static_cast<int>(std::max<int64_t>(0, m_sample.totalMs - m_position)); }
  int seekTarget() const { return static_cast<int>(m_seekTarget); }
  int cached() const { return static_cast<int>(m_cached); }
  bool seekPending() const { return m_hold.id != 0; }
  int chapter() const { return m_chapter; }
  QVariantList chapters() const;
  QVariantList audioStreams() const;
  int audioStream() const { return m_details.audioStream; }
  QVariantList subtitleStreams() const;
  int subtitleStream() const { return m_details.subtitleStream; }
  bool subtitlesOn() const { return m_details.subtitlesOn; }
  QVariantMap video() const;
  bool hasMenu() const { return m_details.hasMenu; }
  int playlistPosition() const { return m_details.playlistPosition; }
  int playlistLength() const { return m_details.playlistLength; }
  QVariantMap live() const;
  QObject* item() const;
  CKodiPlayingItem* Item() const { return m_item; }

  Q_INVOKABLE void playPause();
  Q_INVOKABLE void stop();
  //! To \p ms; the position is \p ms from now until the player has seeked.
  Q_INVOKABLE void seekTo(qint64 ms);
  Q_INVOKABLE void seekBy(qint64 ms);
  //! To the start of chapter \p index, of chapters.
  Q_INVOKABLE void playChapter(int index);
  Q_INVOKABLE void setAudioStream(int id);
  //! The subtitle stream of \p id; -1 hides subtitles.
  Q_INVOKABLE void setSubtitle(int id);
  Q_INVOKABLE void setSpeed(qreal speed);
  //! Subtitles kept above scene \p y while the OSD or the seek bar is up; -1 when nothing covers
  //! them.
  Q_INVOKABLE void setSubtitleLimit(int y);
  Q_INVOKABLE void next();
  Q_INVOKABLE void previous();

  void Apply(const PlayerState& state);
  void ApplySample(const PlaybackSample& sample, int64_t nowMs);
  //! liveWindowChanged emissions since the last call, for the statistics
  int TakeWindowChanges() { return std::exchange(m_windowChanges, 0); }
  void ApplyDetails(const PlayerDetails& details);
  //! Derive the time of the frame at \p nowMs; an earlier time than the last is not taken.
  void Advance(int64_t nowMs);
  void Notify() override;
  bool IsRunning() const { return m_sample.rate != 0.0 && m_hold.id == 0; }

Q_SIGNALS:
  void activeChanged();
  void playingChanged();
  void pausedChanged();
  void hasVideoChanged();
  void hasAudioChanged();
  void hasGameChanged();
  void isRemoteChanged();
  void isLiveChanged();
  void cachingChanged();
  void canSeekChanged();
  void canPauseChanged();
  void speedChanged();
  void tempoChanged();
  void seekingChanged();
  void seekStepChanged();
  void cacheLevelChanged();
  void endTimeChanged();
  void showInfoChanged();
  void channelInputChanged();
  void positionChanged();
  void secondsChanged();
  void durationChanged();
  void liveWindowChanged();
  void progressChanged();
  void remainingChanged();
  void seekTargetChanged();
  void cachedChanged();
  void seekPendingChanged();
  void chapterChanged();
  void detailsChanged();

protected:
  void connectNotify(const QMetaMethod& signal) override;
  void disconnectNotify(const QMetaMethod& signal) override;

private:
  //! A seek sent and not yet made: its target stands for the position.
  struct SHold
  {
    uint32_t id{0}; //!< the command's; 0 for none
    int64_t targetMs{0};
    uint32_t jump{0}; //!< the sample's jump when it was sent
    int64_t sentAt{0};
  };

  static bool Playing(const PlayerState& s) { return s.active && s.speed == 1.0f; }
  int64_t TimeAt(int64_t nowMs) const;
  int64_t RawTimeAt(int64_t nowMs) const;
  void Hold(PlayerCommandKind kind, int64_t value, int64_t targetMs);
  uint32_t Send(PlayerCommandKind kind, int64_t value = 0, float speed = 1.0f);

  PlayerState m_state;
  PlayerState m_old;
  PlaybackSample m_sample;
  PlayerDetails m_details;
  bool m_detailsChanged{false};
  SHold m_hold;
  int64_t m_slewMs{0}; //!< what the last sample moved the time by, eased away from slewAt
  int64_t m_slewAt{0};
  int64_t m_now{0};
  int64_t m_oldTotal{0};
  int64_t m_oldOrigin{0};
  int64_t m_oldBufferStart{0};
  int m_windowChanges{0};
  int64_t m_position{0};
  int64_t m_seekTarget{-1};
  int64_t m_cached{0};
  int m_chapter{-1};
  bool m_oldPending{false};
  CKodiPlayingItem* m_item;
};

class CKodiSettings : public CStateObject
{
  Q_OBJECT

public:
  using CStateObject::CStateObject;

  //! A setting by id, as System.GetBool(id) takes it: value, enabled, visible.
  Q_INVOKABLE QObject* setting(const QString& id);
  //! Sets the setting in Kodi; its value follows once Kodi has it.
  Q_INVOKABLE void set(const QString& id, const QVariant& value);

  void Notify() override {}
};

//! A watched value: a skin setting, a window property, a weather datum or a setting.
class CStateEntry : public QObject
{
  Q_OBJECT
  Q_PROPERTY(QVariant value READ value NOTIFY valueChanged)
  Q_PROPERTY(bool exists READ exists NOTIFY existsChanged)
  //! Settings only
  Q_PROPERTY(bool enabled READ enabled NOTIFY settingChanged)
  Q_PROPERTY(bool visible READ visible NOTIFY settingChanged)

public:
  CStateEntry(CStateHub& hub, const StateKey& key, QObject* parent);

  //! A setting's value is of its type: bool, int, real or string.
  QVariant value() const;
  bool exists() const { return m_value.exists; }
  bool enabled() const { return m_value.setting.enabled; }
  bool visible() const { return m_value.setting.visible; }
  bool BoolValue() const { return m_value.boolValue; }
  const std::string& StringValue() const { return m_value.stringValue; }
  const StateKey& Key() const { return m_value.key; }
  //! Set what the backend reports. \return true if it differs, to notify later
  bool Apply(const StateValue& value);
  void Notify();

Q_SIGNALS:
  void valueChanged();
  void existsChanged();
  void settingChanged();

protected:
  void connectNotify(const QMetaMethod& signal) override;
  void disconnectNotify(const QMetaMethod& signal) override;

private:
  CStateHub& m_hub;
  StateValue m_value;
  StateValue m_old;
};

class CWindowEntry : public QObject
{
  Q_OBJECT
  Q_PROPERTY(bool active READ active NOTIFY activeChanged)
  Q_PROPERTY(bool visible READ visible NOTIFY visibleChanged)
  Q_PROPERTY(bool topmost READ topmost NOTIFY topmostChanged)

public:
  CWindowEntry(const StateKey& key, QObject* parent) : QObject(parent), m_key(key) {}

  bool active() const { return m_state.active; }
  bool visible() const { return m_state.visible; }
  bool topmost() const { return m_state.topmost; }
  bool Apply(const StateValue& value);
  void Notify();

Q_SIGNALS:
  void activeChanged();
  void visibleChanged();
  void topmostChanged();

private:
  StateKey m_key;
  WindowStatus m_state;
  WindowStatus m_old;
};

class CAddonEntry : public QObject
{
  Q_OBJECT
  Q_PROPERTY(bool installed READ installed NOTIFY installedChanged)
  Q_PROPERTY(bool enabled READ enabled NOTIFY enabledChanged)
  Q_PROPERTY(QString name READ name NOTIFY nameChanged)
  Q_PROPERTY(QString version READ version NOTIFY versionChanged)
  Q_PROPERTY(QString icon READ icon NOTIFY iconChanged)

public:
  CAddonEntry(const StateKey& key, QObject* parent) : QObject(parent), m_key(key) {}

  bool installed() const { return m_state.installed; }
  bool enabled() const { return m_state.enabled; }
  QString name() const { return QString::fromStdString(m_state.name); }
  QString version() const { return QString::fromStdString(m_state.version); }
  QString icon() const { return QString::fromStdString(m_state.icon); }
  bool Apply(const StateValue& value);
  void Notify();

Q_SIGNALS:
  void installedChanged();
  void enabledChanged();
  void nameChanged();
  void versionChanged();
  void iconChanged();

private:
  StateKey m_key;
  AddonStatus m_state;
  AddonStatus m_old;
};

//! What the hub counts, for tests and statistics.
struct SStateStats
{
  size_t entries{0};
  size_t elements{0}; //!< SkinSetting, WindowProperty, AddonStatus, WindowStatus alive
  size_t lists{0}; //!< DirectoryModels registered
  size_t conditions{0}; //!< InfoBool and InfoLabel evaluated from state, alive
  uint32_t subscribed{0};
  uint64_t batches{0}; //!< frames whose batch carried a change
  uint64_t frames{0};
};

/*!
 * \brief Applies the backend's state changes to the QML objects, once per frame.
 *
 * Owns Kodi.player, Kodi.clock and the other state objects, and the watched values, which
 * stay for the host's lifetime: they are shared by every window that asks for them, and only
 * notify when they change.
 */
class CStateHub : public QObject
{
  Q_OBJECT

public:
  explicit CStateHub(IBackend* backend);
  ~CStateHub() override;

  //! null while no host exists
  static CStateHub* Instance();

  /*!
   * \brief Take the backend's changes and apply them; then derive the clock-driven values
   * for \p nowMs. Called first thing in a frame, and before a window is created so that its
   * objects start from the current state.
   */
  void Update(int64_t nowMs);
  //! As Update() with the last frame's time.
  void Update() { Update(m_now); }

  CKodiWindows* Windows() const { return m_windows; }
  CKodiSkin* Skin() const { return m_skin; }
  CKodiLibrary* Library() const { return m_library; }
  CKodiClock* Clock() const { return m_clock; }
  CKodiWeather* Weather() const { return m_weather; }
  CKodiSystem* System() const { return m_system; }
  CKodiAddons* Addons() const { return m_addons; }
  CKodiVolume* Volume() const { return m_volume; }
  CKodiPlayer* Player() const { return m_player; }
  //! Derive the playback time for \p nowMs, between the frames that take the backend's changes.
  void AdvanceClock(int64_t nowMs);
  //! Playback time moves and is used: the scene changes with every frame.
  bool ClockRunning() const;
  //! Queue a player command. \return its id
  uint32_t SendPlayerCommand(PlayerCommandKind kind, int64_t value, float speed);
  CKodiSettings* Settings() const { return m_settings; }

  //! The entry of a watched value, made and watched on first use.
  CStateEntry* Entry(const StateKey& key);
  CWindowEntry* WindowEntry(const QString& window);
  //! \param later between rendezvous, the watch starts at the next one; until then the entry
  //!        is not installed and not enabled
  CAddonEntry* AddonEntry(const QString& addonId, bool later = false);

  //! Count a user of a domain that is read only while used.
  void Subscribe(uint32_t domain, int delta);

  void AddList(int handle, CItemListModel* model);
  void RemoveList(int handle);
  //! Read list \p handle now if it waits (CItemListModel::readOrder).
  void ReadWaiting(int handle);
  void AddMediaWindow(int handle, CMediaWindow* window);
  void RemoveMediaWindow(int handle);
  void AddTv(int handle, CTvModel* model);
  void RemoveTv(int handle);
  //! Ask for an item's details, given to the item when they arrive. \return false if there are none
  //! (known at once only inside a rendezvous: between them the request waits for the next)
  bool RequestDetails(CMediaItem* item, const std::string& mediaType, int dbId);
  void CancelDetails(CMediaItem* item);

  //! Changes with every frame whose batch changed something other than playback time.
  uint64_t Revision() const { return m_revision; }

  const SubtitleState& Subtitles() const { return m_subtitles; }
  //! Changes whenever Subtitles() does.
  uint32_t SubtitlesSequence() const { return m_subtitlesSequence; }

  //! Run a built-in for the input window.
  void Execute(const std::string& builtin);
  void SetSetting(const std::string& id, const std::string& value);
  //! The condition with the skin's expressions put in.
  std::string ExpandCondition(const std::string& condition) const;

  void CountElement(int delta) { m_stats.elements += delta; }
  void CountCondition(int delta) { m_stats.conditions += delta; }
  SStateStats Stats() const;

private:
  void Apply(const StateBatch& batch);
  //! Of the lists that waited since an earlier frame, read the one of lowest order.
  void ReadNextWaiting();
  void FlushSubscriptions();
  StateValue Watch(const StateKey& key);

  IBackend* m_backend;
  StateBatch m_batch;
  int64_t m_now{0};
  uint64_t m_revision{0};
  uint32_t m_command{0};
  bool m_inUpdate{false};
  SubtitleState m_subtitles;
  uint32_t m_subtitlesSequence{0};

  CKodiWindows* m_windows;
  CKodiSkin* m_skin;
  CKodiLibrary* m_library;
  CKodiClock* m_clock;
  CKodiWeather* m_weather;
  CKodiSystem* m_system;
  CKodiAddons* m_addons;
  CKodiVolume* m_volume;
  CKodiPlayer* m_player;
  CKodiSettings* m_settings;
  std::vector<CStateObject*> m_objects;

  struct SKeyHash
  {
    size_t operator()(const StateKey& key) const;
  };
  std::unordered_map<StateKey, CStateEntry*, SKeyHash> m_entries;
  std::unordered_map<StateKey, CWindowEntry*, SKeyHash> m_windowEntries;
  std::unordered_map<StateKey, CAddonEntry*, SKeyHash> m_addonEntries;
  std::vector<CStateEntry*> m_changedEntries;
  std::vector<CWindowEntry*> m_changedWindows;
  std::vector<CAddonEntry*> m_changedAddons;
  std::vector<CAddonEntry*> m_addonsLater; //!< made between rendezvous, watched at the next

  std::map<int, QPointer<CTvModel>> m_tvs;
  std::map<int, QPointer<CItemListModel>> m_lists;
  struct WaitingList
  {
    ListState state; //!< the newest
    uint64_t since; //!< m_frames when it began to wait
  };
  std::map<int, WaitingList> m_waiting;
  uint64_t m_frames{0};
  std::map<int, QPointer<CMediaWindow>> m_mediaWindows;
  std::map<int, QPointer<CMediaItem>> m_detailRequests;
  std::vector<QPointer<CMediaItem>> m_detailsLater; //!< asked between rendezvous, for the next

  std::array<int, 32> m_subscribers{};
  uint32_t m_subscribed{0};
  uint32_t m_sentSubscribed{0};

  SStateStats m_stats;
#ifdef HAVE_DEBUG_TOOLS
  bool m_statsEnabled{false};
#else
  static constexpr bool m_statsEnabled{false};
#endif
  std::chrono::steady_clock::duration m_statsTime{};
  int m_statsFrames{0};
  int m_statsBatches{0};
  int m_statsSamples{0};
};

/*!
 * \brief Base of the element types over watched values: SkinSetting, WindowProperty,
 * AddonStatus, WindowStatus. They follow the hub's shared entry of their key.
 */
class CStateElement : public QObject, public QQmlParserStatus
{
  Q_OBJECT
  Q_INTERFACES(QQmlParserStatus)

public:
  explicit CStateElement(QObject* parent = nullptr);
  ~CStateElement() override;

  void classBegin() override {}
  void componentComplete() override;

protected:
  //! The key changed: follow the entry of the new one.
  virtual void Attach() = 0;
  void KeyChanged();

  bool m_complete{false};
  QMetaObject::Connection m_connections[5];
  void Disconnect();
};

class CSkinSettingElement : public CStateElement
{
  Q_OBJECT
  Q_PROPERTY(QString name READ name WRITE setName NOTIFY nameChanged)
  //! true: Skin.String(name), a string; false (default): Skin.HasSetting(name), a bool
  Q_PROPERTY(bool string READ string WRITE setString NOTIFY stringChanged)
  Q_PROPERTY(QVariant value READ value WRITE setValue NOTIFY valueChanged)
  Q_PROPERTY(bool isSet READ isSet NOTIFY valueChanged)

public:
  using CStateElement::CStateElement;

  QString name() const { return m_name; }
  void setName(const QString& name);
  bool string() const { return m_string; }
  void setString(bool string);
  QVariant value() const;
  //! Sets the skin setting in Kodi; the value follows once Kodi has it.
  void setValue(const QVariant& value);
  bool isSet() const;

Q_SIGNALS:
  void nameChanged();
  void stringChanged();
  void valueChanged();

protected:
  void Attach() override;

private:
  QString m_name;
  bool m_string{false};
  QPointer<CStateEntry> m_entry;
};

class CWindowPropertyElement : public CStateElement
{
  Q_OBJECT
  Q_PROPERTY(QString window READ window WRITE setWindow NOTIFY windowChanged)
  Q_PROPERTY(QString name READ name WRITE setName NOTIFY nameChanged)
  Q_PROPERTY(QString value READ value NOTIFY valueChanged)
  Q_PROPERTY(bool exists READ exists NOTIFY existsChanged)

public:
  using CStateElement::CStateElement;

  QString window() const { return m_window; }
  void setWindow(const QString& window);
  QString name() const { return m_name; }
  void setName(const QString& name);
  QString value() const;
  bool exists() const;

  //! Sets the property in Kodi; the value follows once Kodi has it.
  Q_INVOKABLE void set(const QString& value);
  Q_INVOKABLE void clear();

Q_SIGNALS:
  void windowChanged();
  void nameChanged();
  void valueChanged();
  void existsChanged();

protected:
  void Attach() override;

private:
  QString m_window{QStringLiteral("home")};
  QString m_name;
  QPointer<CStateEntry> m_entry;
};

class CAddonStatusElement : public CStateElement
{
  Q_OBJECT
  Q_PROPERTY(QString addonId READ addonId WRITE setAddonId NOTIFY addonIdChanged)
  Q_PROPERTY(bool installed READ installed NOTIFY installedChanged)
  Q_PROPERTY(bool enabled READ enabled NOTIFY enabledChanged)
  Q_PROPERTY(QString name READ name NOTIFY nameChanged)
  Q_PROPERTY(QString version READ version NOTIFY versionChanged)
  Q_PROPERTY(QString icon READ icon NOTIFY iconChanged)

public:
  using CStateElement::CStateElement;

  QString addonId() const { return m_addonId; }
  void setAddonId(const QString& id);
  bool installed() const { return m_entry && m_entry->installed(); }
  bool enabled() const { return m_entry && m_entry->enabled(); }
  QString name() const { return m_entry ? m_entry->name() : QString(); }
  QString version() const { return m_entry ? m_entry->version() : QString(); }
  QString icon() const { return m_entry ? m_entry->icon() : QString(); }

Q_SIGNALS:
  void addonIdChanged();
  void installedChanged();
  void enabledChanged();
  void nameChanged();
  void versionChanged();
  void iconChanged();

protected:
  void Attach() override;

private:
  QString m_addonId;
  QPointer<CAddonEntry> m_entry;
};

class CWindowStatusElement : public CStateElement
{
  Q_OBJECT
  Q_PROPERTY(QString window READ window WRITE setWindow NOTIFY windowChanged)
  Q_PROPERTY(bool active READ active NOTIFY activeChanged)
  Q_PROPERTY(bool visible READ visible NOTIFY visibleChanged)
  Q_PROPERTY(bool topmost READ topmost NOTIFY topmostChanged)

public:
  using CStateElement::CStateElement;

  QString window() const { return m_window; }
  void setWindow(const QString& window);
  bool active() const { return m_entry && m_entry->active(); }
  bool visible() const { return m_entry && m_entry->visible(); }
  bool topmost() const { return m_entry && m_entry->topmost(); }

Q_SIGNALS:
  void windowChanged();
  void activeChanged();
  void visibleChanged();
  void topmostChanged();

protected:
  void Attach() override;

private:
  QString m_window;
  QPointer<CWindowEntry> m_entry;
};

class CSettingElement : public CStateElement
{
  Q_OBJECT
  Q_PROPERTY(QString settingId READ settingId WRITE setSettingId NOTIFY settingIdChanged)
  Q_PROPERTY(QVariant value READ value WRITE setValue NOTIFY valueChanged)
  Q_PROPERTY(bool exists READ exists NOTIFY existsChanged)
  Q_PROPERTY(bool enabled READ enabled NOTIFY enabledChanged)
  Q_PROPERTY(bool visible READ visible NOTIFY visibleChanged)

public:
  using CStateElement::CStateElement;

  QString settingId() const { return m_id; }
  void setSettingId(const QString& id);
  QVariant value() const { return m_entry ? m_entry->value() : QVariant(); }
  //! Sets the setting in Kodi; the value follows once Kodi has it.
  void setValue(const QVariant& value);
  bool exists() const { return m_entry && m_entry->exists(); }
  bool enabled() const { return m_entry && m_entry->enabled(); }
  bool visible() const { return m_entry && m_entry->visible(); }

Q_SIGNALS:
  void settingIdChanged();
  void valueChanged();
  void existsChanged();
  void enabledChanged();
  void visibleChanged();

protected:
  void Attach() override;

private:
  QString m_id;
  QPointer<CStateEntry> m_entry;
};

//! Registers the state types of the QML module Kodi.
void RegisterStateTypes(const char* uri);

//! A built-in's parameter, quoted for Kodi's parser.
std::string QuoteBuiltinParam(const std::string& param);

} // namespace KODI::QTUI

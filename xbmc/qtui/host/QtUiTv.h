/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "QtUiBackend.h"

#include <cstdint>
#include <unordered_map>
#include <vector>

#include <QtCore/QAbstractListModel>
#include <QtCore/QVariantList>
#include <QtQml/QQmlParserStatus>

namespace KODI::QTUI
{

/*!
 * \brief QML type TvModel: the channels of a TV (or radio) channel group, one row each, and the
 * groups there are.
 *
 * A row's programmes are there once want() has asked for its channel, for the time asked;
 * they are kept when it asks for others, and change in place when Kodi's guide changes.
 */
class CTvModel : public QAbstractListModel, public QQmlParserStatus
{
  Q_OBJECT
  Q_INTERFACES(QQmlParserStatus)
  Q_PROPERTY(bool radio READ radio WRITE setRadio NOTIFY radioChanged)
  Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)
  //! { id, name, count } of each group, in Kodi's order
  Q_PROPERTY(QVariantList groups READ groups NOTIFY groupsChanged)
  //! The id of the group shown; setting it shows that group's channels.
  Q_PROPERTY(int group READ group WRITE setGroup NOTIFY groupChanged)
  Q_PROPERTY(QString groupName READ groupName NOTIFY groupChanged)
  //! The row of the channel that plays; -1 if none of them does
  Q_PROPERTY(int playing READ playing NOTIFY playingChanged)
  //! An enabled client has recordings, timers: their windows are there.
  Q_PROPERTY(bool recordings READ recordings NOTIFY sectionsChanged)
  Q_PROPERTY(bool timers READ timers NOTIFY sectionsChanged)
  Q_PROPERTY(int count READ count NOTIFY countChanged)
  //! The time Kodi's guide window spans, ms since the epoch: its programmes', within the days it
  //! shows before and after now; 0 until a guide has been read
  Q_PROPERTY(double guideStart READ guideStart NOTIFY guideRangeChanged)
  Q_PROPERTY(double guideEnd READ guideEnd NOTIFY guideRangeChanged)

public:
  enum Role
  {
    NumberRole = Qt::UserRole + 1,
    NameRole,
    IconRole,
    ArchiveRole,
    RecordingRole,
    //! { id, start, end (ms since the epoch), title, episode, plot, genre, playable, timer }
    ProgrammesRole,
    //! A count that changes with the row's programmes, for a view that reads them with
    //! programmesOf() when it has the time to; 0 until Kodi has answered for the row
    GuideRole,
  };

  explicit CTvModel(QObject* parent = nullptr);
  ~CTvModel() override;

  int rowCount(const QModelIndex& parent = {}) const override;
  QVariant data(const QModelIndex& index, int role) const override;
  QHash<int, QByteArray> roleNames() const override;

  void classBegin() override {}
  void componentComplete() override;

  bool radio() const { return m_radio; }
  void setRadio(bool radio);
  bool ready() const { return m_ready; }
  QVariantList groups() const;
  int group() const { return m_state.group; }
  void setGroup(int group);
  QString groupName() const;
  int playing() const { return m_playing; }
  bool recordings() const { return m_state.recordings; }
  bool timers() const { return m_state.timers; }
  int count() const { return static_cast<int>(m_state.channels.size()); }
  double guideStart() const { return static_cast<double>(m_state.guideStart); }
  double guideEnd() const { return static_cast<double>(m_state.guideEnd); }

  //! Programmes of the channels of rows first..last, between from and to (ms since the epoch).
  Q_INVOKABLE void want(int first, int last, double from, double to);
  /*!
   * \brief Have Kodi act on the row's channel, or on its programme \p programme (0: none):
   * "select" as Kodi's guide does (epg.selectaction), "switch", "info", "menu"; "guidemenu", the
   * menu as Kodi's guide window has it, whose Navigate... emits navigate(); "pickdate", Kodi's
   * date input from the programme's start (now for none), emitting datePicked() when given;
   * "record", "timerrule" and "hide" as Kodi's guide and channels windows do on their actions.
   */
  Q_INVOKABLE void act(int row, int programme, const QString& action);
  //! The row of the channel with that number; -1 if none
  Q_INVOKABLE int indexOfNumber(const QString& number) const;
  //! The row's programmes, as its programmes role has them
  Q_INVOKABLE QVariantList programmesOf(int row) const;

  /*!
   * \name The row's programmes one field at a time, by index (0..programmeCount()-1), in start
   * order: for a view that reads them often, as they make no list and no map. Out of range:
   * 0, -1 or empty.
   * @{
   */
  Q_INVOKABLE int programmeCount(int row) const;
  //! The first programme that ends after \p time; programmeCount() if none does
  Q_INVOKABLE int programmeAt(int row, double time) const;
  //! The index of the programme with that id; -1 if none
  Q_INVOKABLE int programmeIndex(int row, int id) const;
  Q_INVOKABLE int programmeId(int row, int i) const;
  Q_INVOKABLE double programmeStart(int row, int i) const;
  Q_INVOKABLE double programmeEnd(int row, int i) const;
  Q_INVOKABLE QString programmeTitle(int row, int i) const;
  Q_INVOKABLE QString programmeEpisode(int row, int i) const;
  Q_INVOKABLE QString programmePlot(int row, int i) const;
  Q_INVOKABLE bool programmePlayable(int row, int i) const;
  Q_INVOKABLE bool programmeTimer(int row, int i) const;
  //! A number that changes with the programme's times, title, playable and timer
  Q_INVOKABLE double programmeStamp(int row, int i) const;
  //! @}

  void Apply(const TvState& state);
  void ApplyGuide(const TvGuide& guide);

Q_SIGNALS:
  void radioChanged();
  void readyChanged();
  void groupsChanged();
  void groupChanged();
  void playingChanged();
  void sectionsChanged();
  void countChanged();
  void guideRangeChanged();
  //! Navigate... was chosen in the menu act() "guidemenu" opened.
  void navigate();
  //! A date was given in the input act() "pickdate" opened: \p time, ms since the epoch, is on
  //! it at the programme's time of day.
  void datePicked(double time);
  //! The rows are another group's, or the group's channels changed: rows are not where they were.
  //! Emitted after the other properties have changed.
  void channelsReset();

private:
  int RowOf(int64_t key) const;
  const std::vector<TvProgramme>* ProgrammesOfRow(int row) const;
  const TvProgramme* ProgrammeOf(int row, int i) const;

  bool m_radio{false};
  bool m_ready{false};
  int m_handle{-1};
  TvState m_state;
  int m_playing{-1};
  std::unordered_map<int64_t, std::vector<TvProgramme>> m_programmes; //!< by channel key
  std::unordered_map<int64_t, int> m_guideCounts; //!< by channel key
};

} // namespace KODI::QTUI

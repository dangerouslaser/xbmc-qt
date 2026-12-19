/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "QtUiBackend.h"
#include "QtUiContext.h"

#include <vector>

#include <QtCore/QAbstractListModel>
#include <QtCore/QVariantMap>
#include <QtQml/QQmlParserStatus>

namespace KODI::QTUI
{

/*!
 * \brief QML type DirectoryModel: a directory of the application as a list model.
 *
 * The list is open in the backend while the model is active and has a path;
 * its state comes with the state model's batches, and the items are fetched
 * when it changes. Rows that stay keep their identity (by path): changes arrive
 * as inserts, removals, moves and data changes, so a view keeps its current
 * item.
 */
class CDirectoryModel : public QAbstractListModel, public QQmlParserStatus
{
  Q_OBJECT
  Q_INTERFACES(QQmlParserStatus)
  Q_PROPERTY(QString path READ path WRITE setPath NOTIFY pathChanged)
  Q_PROPERTY(int limit READ limit WRITE setLimit NOTIFY limitChanged)
  Q_PROPERTY(QString sortBy READ sortBy WRITE setSortBy NOTIFY sortByChanged)
  Q_PROPERTY(QString sortOrder READ sortOrder WRITE setSortOrder NOTIFY sortOrderChanged)
  Q_PROPERTY(QString target READ target WRITE setTarget NOTIFY targetChanged)
  Q_PROPERTY(QString browse READ browse WRITE setBrowse NOTIFY browseChanged)
  Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
  Q_PROPERTY(Status status READ status NOTIFY statusChanged)
  Q_PROPERTY(bool updating READ updating NOTIFY updatingChanged)
  Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
  enum Status
  {
    Null, //!< no path, or never active
    Loading, //!< open, first fetch not done
    Ready,
    Error, //!< the backend cannot show the path
  };
  Q_ENUM(Status)

  enum Role
  {
    LabelRole = Qt::UserRole + 1,
    Label2Role,
    PathRole,
    IsFolderRole,
    MediaTypeRole,
    ArtRole,
    TitleRole,
    YearRole,
    RatingRole,
    PlotRole,
    DurationRole,
    PlayCountRole,
    ResumePercentRole,
    SeasonRole,
    EpisodeRole,
    ShowTitleRole,
  };

  explicit CDirectoryModel(QObject* parent = nullptr);
  ~CDirectoryModel() override;

  void classBegin() override {}
  void componentComplete() override;

  int rowCount(const QModelIndex& parent = QModelIndex()) const override;
  QVariant data(const QModelIndex& index, int role) const override;
  QHash<int, QByteArray> roleNames() const override;

  QString path() const { return QString::fromStdString(m_spec.path); }
  void setPath(const QString& path);
  int limit() const { return m_spec.limit; }
  void setLimit(int limit);
  QString sortBy() const { return QString::fromStdString(m_spec.sortBy); }
  void setSortBy(const QString& sortBy);
  QString sortOrder() const { return QString::fromStdString(m_spec.sortOrder); }
  void setSortOrder(const QString& sortOrder);
  QString target() const { return QString::fromStdString(m_spec.target); }
  void setTarget(const QString& target);
  QString browse() const { return QString::fromStdString(m_spec.browse); }
  void setBrowse(const QString& browse);
  bool active() const { return m_active; }
  void setActive(bool active);
  Status status() const { return m_status; }
  bool updating() const { return m_state.updating; }
  int count() const { return static_cast<int>(m_items.size()); }

  //! Any info label of the row's item, e.g. "ListItem.Studio"; empty while the list is closed.
  Q_INVOKABLE QString info(int row, const QString& label);
  Q_INVOKABLE bool activate(int row) { return Act(row, ItemAction::Activate); }
  Q_INVOKABLE bool play(int row) { return Act(row, ItemAction::Play); }
  Q_INVOKABLE bool showInfo(int row) { return Act(row, ItemAction::Info); }
  Q_INVOKABLE bool contextMenu(int row) { return Act(row, ItemAction::ContextMenu); }
  //! The row's roles by name; empty for a row out of range.
  Q_INVOKABLE QVariantMap get(int row) const;
  //! \return the first row with that path, or -1
  Q_INVOKABLE int indexOf(const QString& path) const;

  //! The list's state, as the backend's batch carries it.
  void ApplyState(const ListState& state);

Q_SIGNALS:
  void pathChanged();
  void limitChanged();
  void sortByChanged();
  void sortOrderChanged();
  void targetChanged();
  void browseChanged();
  void activeChanged();
  void statusChanged();
  void updatingChanged();
  void countChanged();

private:
  void SpecChanged();
  void Open();
  void Close();
  void Apply(std::vector<ListItem>&& items);
  void UpdateStatus();
  bool Act(int row, ItemAction action);

  ListSpec m_spec;
  bool m_active{true};
  bool m_complete{false};
  bool m_error{false};
  bool m_loaded{false}; //!< the rows are a fetch of the current spec
  int m_windowId{0};
  int m_handle{-1};
  ListState m_state;
  Status m_status{Null};
  std::vector<ListItem> m_items;
};

} // namespace KODI::QTUI

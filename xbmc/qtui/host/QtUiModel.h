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

#include <algorithm>
#include <string>
#include <unordered_map>
#include <vector>

#include <QtCore/QAbstractListModel>
#include <QtCore/QHash>
#include <QtCore/QStringList>
#include <QtCore/QPointer>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>
#include <QtQml/QQmlParserStatus>

namespace KODI::QTUI
{

class CMediaItem;

/*!
 * \brief Rows of one of the backend's lists, with the row fields of the field table as roles.
 *
 * Rows that stay keep their identity (by key): a new fetch arrives as inserts, removals,
 * moves and data changes, so a view keeps its current item; when the list changed too much
 * for that to be cheaper (a re-sort of a long list), as a reset. Rows also change in place,
 * as the backend's row updates say.
 */
class CItemListModel : public QAbstractListModel
{
  Q_OBJECT
  Q_PROPERTY(int count READ count NOTIFY countChanged)
  //! Changes when infoLater() has new answers.
  Q_PROPERTY(int infoRevision READ infoRevision NOTIFY infoRevisionChanged)
  /*!
   * While above 0, the list changed is read in a later update, one list an update, those of
   * lower order first; at 0 (the default) it is read in the update it changed. Set back to 0,
   * a list still waiting is read at once.
   */
  Q_PROPERTY(int readOrder READ readOrder WRITE setReadOrder NOTIFY readOrderChanged)

public:
  enum Role
  {
    KeyRole = Qt::UserRole + 1,
    ArtRole,
    FirstFieldRole, //!< then each row field, in the field table's order
  };

  explicit CItemListModel(QObject* parent = nullptr);
  ~CItemListModel() override;

  int rowCount(const QModelIndex& parent = QModelIndex()) const override;
  QVariant data(const QModelIndex& index, int role) const override;
  QHash<int, QByteArray> roleNames() const override;

  int count() const { return static_cast<int>(m_rows.size()); }

  //! The row's roles by name; empty for a row out of range.
  Q_INVOKABLE QVariantMap get(int row) const;
  //! \return the first row with that path, or -1
  Q_INVOKABLE int indexOf(const QString& path) const;
  //! The row's key role; empty for a row out of range.
  Q_INVOKABLE QString keyAt(int row) const;
  //! The row's item with every field (a MediaItem), kept up to date while it is referenced.
  Q_INVOKABLE QObject* itemAt(int row);
  //! Any info label of the row's item, e.g. "ListItem.Studio"; empty while the list is closed.
  Q_INVOKABLE QString info(int row, const QString& label);
  /*!
   * \brief info() without waiting for Kodi: what it answered before, empty at first; asked
   * between two rendezvous, the answer comes at the next one and infoRevision changes.
   * Answers are kept until the rows change, and asked again once the minute changed (the
   * EPG's labels and ListItem.Progress move with the clock).
   */
  Q_INVOKABLE QString infoLater(int row, const QString& label);
  int infoRevision() const { return m_infoRevision; }
  int readOrder() const { return m_readOrder; }
  void setReadOrder(int order);
  /*!
   * \brief Do what an action does to the row's item.
   * \param action an action's name in Kodi's keymaps ("select", "play", "info",
   * "contextmenu", "queue", ...) or its id
   */
  Q_INVOKABLE bool act(int row, const QVariant& action);
  Q_INVOKABLE bool activate(int row) { return act(row, QStringLiteral("select")); }
  Q_INVOKABLE bool play(int row) { return act(row, QStringLiteral("play")); }
  Q_INVOKABLE bool showInfo(int row) { return act(row, QStringLiteral("info")); }
  Q_INVOKABLE bool contextMenu(int row) { return act(row, QStringLiteral("contextmenu")); }

  //! The list's state, as the backend's batch carries it: the rows are fetched when they changed.
  virtual void ApplyState(const ListState& state);
  //! Whether \p state waits for a later update (readOrder())
  bool Waits(const ListState& state) const
  {
    return m_readOrder > 0 && state.generation != 0 && state.generation != m_state.generation;
  }
  /*!
   * \brief Rows changed in place, in the order they came: one dataChanged() per run of adjacent
   * rows, and the items and the current row brought up to date once.
   */
  void ApplyRows(const std::vector<const RowUpdate*>& updates);

  /*!
   * \brief Rows are applied as one reset (ResetsRows()), or as one layout change if they are the
   * same rows in another order, above this many rows moved, inserted or removed: a view fills
   * again, delegate by delegate, the rows that shifted past it.
   */
  static size_t ResetThreshold(size_t rows) { return std::max<size_t>(64, rows / 20); }

Q_SIGNALS:
  void countChanged();
  void infoRevisionChanged();
  void readOrderChanged();

protected:
  //! The rows are those of the backend's list \p handle from now on (-1: none); kept until fetched.
  void Attach(int handle);
  void ClearRows();
  int Handle() const { return m_handle; }
  const ListState& State() const { return m_state; }
  const std::vector<ItemRow>& Rows() const { return m_rows; }
  //! ApplyState() for a new generation whose rows were already fetched
  void ApplyFetched(const ListState& state, std::vector<ItemRow>&& rows);
  //! Whether \p rows are the model's rows, in the same order
  bool SameRows(const std::vector<ItemRow>& rows) const;
  //! Called after the rows changed, before countChanged.
  virtual void RowsChanged() {}
  //! act() and the like do nothing while this is false.
  virtual bool AcceptsActions() const { return true; }
  //! Rows that changed past ResetThreshold() may come as a reset.
  virtual bool ResetsRows() const { return true; }
  //! Remove the rows as rows removed, not as a reset: a view keeps their delegates for reuse.
  void RemoveRows();

private:
  void Apply(std::vector<ItemRow>&& rows);
  //! dataChanged() for each run of rows with roles, with the roles that changed in any of them
  void EmitChanged(const std::vector<QList<int>>& roles);
  int RowOf(const std::string& key) const;
  //! The backend's row of \p row, -1 if it has none: they differ while Apply() changes the rows.
  int BackendRow(int row) const;
  void RefreshItems();
  void AnswerInfo(IBackend& backend);
  void ForgetInfo();

  struct SInfo
  {
    QString value;
    int64_t minute{0};
  };

  int m_handle{-1};
  ListState m_state;
  std::vector<ItemRow> m_rows;
  std::vector<std::string> m_keys; //!< each row's key and which occurrence of it the row is
  std::unordered_map<std::string, QPointer<CMediaItem>> m_items; //!< by m_keys
  std::unordered_map<std::string, QHash<QString, SInfo>> m_info; //!< infoLater()'s, by m_keys
  std::unordered_map<std::string, QStringList> m_infoAsked; //!< by m_keys
  //! While Apply() changes the rows: the backend's row of each key.
  const std::unordered_map<std::string, int>* m_backendRow{nullptr};
  bool m_infoScheduled{false};
  int m_infoRevision{0};
  int m_readOrder{0};
};

/*!
 * \brief QML type DirectoryModel: a directory of the application as a list model.
 *
 * The list is open in the backend while the model is active and has a path;
 * its state comes with the state model's batches, and the items are fetched
 * when it changes.
 */
class CDirectoryModel : public CItemListModel, public QQmlParserStatus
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

public:
  enum Status
  {
    Null, //!< no path, or never active
    Loading, //!< open, first fetch not done
    Ready,
    Error, //!< the backend cannot show the path
  };
  Q_ENUM(Status)

  explicit CDirectoryModel(QObject* parent = nullptr);
  ~CDirectoryModel() override;

  void classBegin() override {}
  void componentComplete() override;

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
  bool updating() const { return State().updating; }

  void ApplyState(const ListState& state) override;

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

private:
  void SpecChanged();
  void Open();
  void Close();
  void UpdateStatus();

  ListSpec m_spec;
  bool m_active{true};
  bool m_complete{false};
  bool m_error{false};
  bool m_loaded{false}; //!< the rows are a fetch of the current spec
  int m_windowId{0};
  Status m_status{Null};
};

class CMediaWindow;

/*!
 * \brief QML type MediaLevel: one directory of a MediaWindow, with its own rows, so that a view
 * of it can stay as it is while the window shows another.
 *
 * The level the window shows is live: its rows are the window's, and act() acts on them. A
 * level the window can go back to (depth >= 0, below the live one) keeps the rows it had when
 * the window left it; they are the window's again, changed as a diff, when it comes back. A
 * level Kodi's history dropped is pooled (depth -1), rows and all, for the next directory of
 * its kind, which arrives as a diff of the same directory or as rows removed and inserted.
 */
class CMediaLevel : public CItemListModel
{
  Q_OBJECT
  Q_PROPERTY(QString path READ path NOTIFY directoryChanged)
  Q_PROPERTY(QString label READ label NOTIFY directoryChanged)
  Q_PROPERTY(QString content READ content NOTIFY directoryChanged)
  Q_PROPERTY(QVariantMap art READ art NOTIFY directoryChanged)
  Q_PROPERTY(QVariantMap properties READ properties NOTIFY directoryChanged)
  Q_PROPERTY(QVariantMap view READ view NOTIFY directoryChanged)
  Q_PROPERTY(bool live READ live NOTIFY liveChanged)
  Q_PROPERTY(int depth READ depth NOTIFY depthChanged)
  Q_PROPERTY(int currentIndex READ currentIndex NOTIFY currentIndexChanged)

public:
  explicit CMediaLevel(CMediaWindow* window);

  //! The directory, without options
  QString path() const { return QString::fromStdString(m_directory); }
  QString label() const { return QString::fromStdString(m_label); }
  QString content() const { return QString::fromStdString(m_content); }
  QVariantMap art() const;
  QVariantMap properties() const;
  //! { id, type, label } of the view the window showed it in
  QVariantMap view() const;
  bool live() const { return Handle() >= 0; }
  //! Its place in the window's history, 0 the first; the live level is the last. -1: pooled
  int depth() const { return m_depth; }
  //! The window's selection while live; the row it was left at otherwise
  int currentIndex() const { return m_currentIndex; }

Q_SIGNALS:
  void directoryChanged();
  void liveChanged();
  void depthChanged();
  void currentIndexChanged();

protected:
  void RowsChanged() override;
  bool AcceptsActions() const override;
  bool ResetsRows() const override { return false; }

private:
  friend class CMediaWindow;

  //! The level's directory and what goes with it; \return whether they changed
  bool SetDirectory(const MediaWindowState& state);
  void SetDepth(int depth);
  void SetLive(int handle);
  //! The kind of directory a pooled level is kept for
  bool SameKind(const MediaWindowState& state) const;

  CMediaWindow* m_window;
  std::string m_directory;
  std::string m_label;
  std::string m_content;
  ItemArt m_art;
  std::vector<std::pair<std::string, std::string>> m_properties;
  ViewInfo m_view;
  int m_depth{-1};
  int m_currentIndex{-1};
  uint64_t m_liveAt{0}; //!< when it was made live, of the window's levels
};

//! A MediaWindow's levels as a list model, role "level": live, kept and pooled, as made.
class CMediaLevels : public QAbstractListModel
{
  Q_OBJECT

public:
  using QAbstractListModel::QAbstractListModel;

  int rowCount(const QModelIndex& parent = QModelIndex()) const override;
  QVariant data(const QModelIndex& index, int role) const override;
  QHash<int, QByteArray> roleNames() const override;

  const std::vector<CMediaLevel*>& Levels() const { return m_levels; }
  void Add(CMediaLevel* level);
  void Remove(CMediaLevel* level);

private:
  std::vector<CMediaLevel*> m_levels;
};

/*!
 * \brief QML type MediaWindow: the media window (videos, music, ...) the native window shows:
 * its current directory, the levels it can go back to (MediaLevel), its options.
 *
 * Kodi's window stays the controller: it fetches, sorts and filters, keeps the history, and
 * acts on the items. currentIndex is the selection of the window's view, set by the window
 * (windowSelected() follows) or by QML; act() does what the window's view does for an action.
 * The rows, and the model functions, are those of the live level. Back is the window's: a
 * native window declines it.
 */
class CMediaWindow : public QObject, public QQmlParserStatus
{
  Q_OBJECT
  Q_INTERFACES(QQmlParserStatus)
  Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)
  Q_PROPERTY(QString path READ path NOTIFY directoryChanged)
  Q_PROPERTY(QString label READ label NOTIFY directoryChanged)
  Q_PROPERTY(QString content READ content NOTIFY directoryChanged)
  Q_PROPERTY(QVariantMap art READ art NOTIFY directoryChanged)
  Q_PROPERTY(QVariantMap properties READ properties NOTIFY directoryChanged)
  Q_PROPERTY(int count READ count NOTIFY countChanged)
  Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY currentIndexChanged)
  Q_PROPERTY(QObject* current READ current CONSTANT)
  Q_PROPERTY(QVariantMap view READ view NOTIFY viewChanged)
  Q_PROPERTY(QVariantList views READ views NOTIFY viewChanged)
  Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
  Q_PROPERTY(QString loadingPath READ loadingPath NOTIFY loadingChanged)
  Q_PROPERTY(Navigation loadingNavigation READ loadingNavigation NOTIFY loadingChanged)
  Q_PROPERTY(QObject* loadingLevel READ loadingLevel NOTIFY loadingChanged)
  Q_PROPERTY(Navigation navigation READ navigation NOTIFY directoryChanged)
  Q_PROPERTY(QObject* level READ level NOTIFY levelChanged)
  Q_PROPERTY(QAbstractItemModel* levels READ levels CONSTANT)
  Q_PROPERTY(QVariantList letters READ letters NOTIFY lettersChanged)
  Q_PROPERTY(QStringList sorts READ sorts NOTIFY optionsChanged)
  Q_PROPERTY(int sort READ sort NOTIFY optionsChanged)
  Q_PROPERTY(QString order READ order NOTIFY optionsChanged)
  Q_PROPERTY(QString watched READ watched NOTIFY optionsChanged)
  Q_PROPERTY(QString filter READ filter NOTIFY optionsChanged)

public:
  //! Where the window went to show the directory it shows.
  enum Navigation
  {
    Jump,
    Down, //!< into a folder of the last one
    Up, //!< to a parent of the last one
  };
  Q_ENUM(Navigation)
  //! A guide search's options, the SEARCH_* bits
  enum SearchOption
  {
    SearchDescription = SEARCH_DESCRIPTION,
    SearchIgnoreFinished = SEARCH_IGNORE_FINISHED,
    SearchIgnoreRecordings = SEARCH_IGNORE_RECORDINGS,
  };
  Q_ENUM(SearchOption)

  explicit CMediaWindow(QObject* parent = nullptr);
  ~CMediaWindow() override;

  void classBegin() override {}
  void componentComplete() override;

  //! The rows were given at least once.
  bool ready() const { return m_ready; }
  QString path() const { return QString::fromStdString(m_state.path); }
  QString label() const { return QString::fromStdString(m_state.label); }
  QString content() const { return QString::fromStdString(m_state.content); }
  QVariantMap art() const;
  QVariantMap properties() const;
  int count() const { return m_live ? m_live->count() : 0; }
  int currentIndex() const { return m_live ? m_live->m_currentIndex : -1; }
  //! Moves the window's selection too.
  void setCurrentIndex(int row);
  //! The item at currentIndex, a MediaItem that stays the same object.
  QObject* current() const;
  //! { id, type, label } of the view shown
  QVariantMap view() const;
  QVariantList views() const;
  //! The window fetches a directory; it shows the last one meanwhile, and acts on none.
  bool loading() const { return m_state.loading; }
  //! The directory the window fetches, without options; empty while it fetches the one shown
  QString loadingPath() const { return QString::fromStdString(m_state.loadingPath); }
  //! Where loadingPath is from the directory shown
  Navigation loadingNavigation() const
  {
    return static_cast<Navigation>(m_state.loadingNavigation);
  }
  //! The level of loadingPath, if one has rows of it: the one that will be live
  QObject* loadingLevel() const;
  Navigation navigation() const { return static_cast<Navigation>(m_state.navigation); }
  //! The live level
  QObject* level() const;
  QAbstractItemModel* levels() const;
  //! [{letter, row}]: the first row of each run of rows whose sort label starts alike
  QVariantList letters() const;
  //! The names of the ways the directory can be sorted; sort is the one it is sorted by
  QStringList sorts() const;
  int sort() const { return m_state.sort; }
  //! "ascending", "descending", or empty if the sort has no order
  QString order() const;
  //! The watched mode's name, empty if the window has none
  QString watched() const { return QString::fromStdString(m_state.watched); }
  QString filter() const { return QString::fromStdString(m_state.filter); }

  // The live level's, as ItemListModel's.
  Q_INVOKABLE QVariantMap get(int row) const;
  Q_INVOKABLE int indexOf(const QString& path) const;
  Q_INVOKABLE QString keyAt(int row) const;
  Q_INVOKABLE QObject* itemAt(int row);
  Q_INVOKABLE QString info(int row, const QString& label);
  Q_INVOKABLE bool act(int row, const QVariant& action);
  Q_INVOKABLE bool activate(int row) { return act(row, QStringLiteral("select")); }
  Q_INVOKABLE bool play(int row) { return act(row, QStringLiteral("play")); }
  Q_INVOKABLE bool showInfo(int row) { return act(row, QStringLiteral("info")); }
  Q_INVOKABLE bool contextMenu(int row) { return act(row, QStringLiteral("contextmenu")); }

  //! Stop the window's directory fetch; it stays where it is.
  Q_INVOKABLE void cancelLoad();
  /*!
   * \brief Let the window's view handle an action on its list as it would: next and previous
   * letter, the SMS jumps, a typed character (\p text). The selection moves, as windowSelected().
   */
  Q_INVOKABLE void sendAction(int action, const QString& text = QString());

  // As the window's side menu does; the rows change in place (rearranging()).
  Q_INVOKABLE void setSort(int index);
  Q_INVOKABLE void toggleOrder();
  //! Show the view of \p id, one of views; the window keeps it for the content.
  Q_INVOKABLE void setView(int id);
  Q_INVOKABLE void nextWatched();
  Q_INVOKABLE void setFilter(const QString& text);
  //! The window's filter dialog where it has one, else the keyboard to filter by text
  Q_INVOKABLE void openFilter();
  Q_INVOKABLE void search();
  //! A PVR search window's guide search for \p text with \p options (SearchOption bits); with
  //! no text the keyboard asks for it. properties.searchterm and .searchoptions show the search.
  Q_INVOKABLE void searchGuide(const QString& text, int options);

  void Apply(const MediaWindowState& state);

  //! Pooled levels kept, at most, of all kinds
  static constexpr size_t POOLED = 3;

Q_SIGNALS:
  void readyChanged();
  void directoryChanged();
  void countChanged();
  void currentIndexChanged();
  //! The window set the selection (a new directory, a restored or a found item).
  void windowSelected();
  void viewChanged();
  void loadingChanged();
  void lettersChanged();
  //! Another directory is shown right after this; level is still the one it leaves.
  void navigating(KODI::QTUI::CMediaWindow::Navigation navigation);
  //! Another level is live: the one of the directory shown.
  void levelChanged();
  void optionsChanged();
  /*!
   * \brief The rows of the directory shown change, right after this: sorted, filtered, items
   * added or gone. rearranged() follows once the rows are the new ones.
   */
  void rearranging();
  void rearranged();

private:
  friend class CMediaLevel;

  //! The level that shows the directory of \p state: kept, pooled, or new.
  CMediaLevel* LevelFor(const MediaWindowState& state);
  //! Levels in Kodi's history keep their place, the others are pooled.
  void Arrange(const std::vector<std::string>& history);
  //! \p previous: the level's currentIndex before
  void LevelRowsChanged(CMediaLevel* level, int previous);
  void UpdateCurrent();
  void Command(MediaCommand command, int value = 0, const QString& text = QString());

  MediaWindowState m_state;
  int m_handle{-1};
  bool m_ready{false};
  uint32_t m_sequence{0};
  bool m_applying{false};
  CMediaLevels* m_levels;
  CMediaLevel* m_live{nullptr};
  uint64_t m_liveCount{0};
  CMediaItem* m_current{nullptr};
};

/*!
 * \brief QML type WindowItems: items of the window the QML is for, as the window keeps them:
 * its own item (control 0: what ListItem means in it, a dialog's item), or the items one of
 * its containers was given (control: the container's id, a dialog's cast).
 *
 * The window stays the controller: act() does what the container does with an action on the
 * row, click() what a click on one of the window's controls does. Rows changed in place,
 * and the window giving other items, arrive as for DirectoryModel.
 */
class CWindowItems : public CItemListModel, public QQmlParserStatus
{
  Q_OBJECT
  Q_INTERFACES(QQmlParserStatus)
  Q_PROPERTY(int control READ control WRITE setControl NOTIFY controlChanged)
  Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
  Q_PROPERTY(QObject* item READ item CONSTANT)

public:
  explicit CWindowItems(QObject* parent = nullptr);
  ~CWindowItems() override;

  void classBegin() override {}
  void componentComplete() override;

  int control() const { return m_control; }
  void setControl(int control);
  //! While false the rows stay as they are, and do not follow the window.
  bool active() const { return m_active; }
  void setActive(bool active);
  //! The first row's MediaItem, one object that follows it: for control 0, the window's item.
  QObject* item() const;

  //! Click the window's control, as guilib clicks it; a disabled control does not click.
  Q_INVOKABLE void click(int controlId);

Q_SIGNALS:
  void controlChanged();
  void activeChanged();

protected:
  void RowsChanged() override;

private:
  void Open();
  void Close();

  int m_control{0};
  bool m_active{true};
  bool m_complete{false};
  int m_windowId{0};
  CMediaItem* m_item{nullptr};
};

} // namespace KODI::QTUI

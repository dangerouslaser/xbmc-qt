/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiModel.h"

#include "QtUiItem.h"
#include "QtUiState.h"

#include <algorithm>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>

#include <QtCore/QDateTime>
#include <QtQml/QQmlEngine>

using namespace KODI::QTUI;

namespace
{

QVariantMap ViewMap(const ViewInfo& view)
{
  return {{QStringLiteral("id"), view.id},
          {QStringLiteral("type"), QString::fromStdString(view.type)},
          {QStringLiteral("label"), QString::fromStdString(view.label)}};
}

IBackend* Backend()
{
  SHostContext* context = HostContext();
  return context ? context->backend : nullptr;
}

// Identity of each row: its key, and which occurrence of that key it is.
std::vector<std::string> Keys(const std::vector<ItemRow>& rows)
{
  std::vector<std::string> keys;
  keys.reserve(rows.size());
  std::unordered_map<std::string, int> seen;
  for (const ItemRow& row : rows)
    keys.push_back(row.key + '\n' + std::to_string(seen[row.key]++));
  return keys;
}

//! Positions in \p values of a longest strictly increasing subsequence.
std::vector<bool> LongestIncreasing(const std::vector<int>& values)
{
  std::vector<int> tails; // position in values of the last element of each length's best run
  std::vector<int> previous(values.size(), -1);
  for (size_t i = 0; i < values.size(); ++i)
  {
    const auto it = std::lower_bound(tails.begin(), tails.end(), values[i],
                                     [&values](int pos, int value) { return values[pos] < value; });
    if (it != tails.begin())
      previous[i] = *(it - 1);
    if (it == tails.end())
      tails.push_back(static_cast<int>(i));
    else
      *it = static_cast<int>(i);
  }
  std::vector<bool> in(values.size(), false);
  for (int i = tails.empty() ? -1 : tails.back(); i >= 0; i = previous[i])
    in[i] = true;
  return in;
}

size_t Marked(const std::vector<bool>& marks)
{
  return static_cast<size_t>(std::count(marks.begin(), marks.end(), true));
}

// The roles of a row that differ between \p a and \p b.
QList<int> ChangedRoles(const ItemRow& a, const ItemRow& b)
{
  QList<int> roles;
  if (a.label != b.label)
    roles.push_back(Qt::DisplayRole);
  if (a.key != b.key)
    roles.push_back(CItemListModel::KeyRole);
  if (a.art != b.art)
    roles.push_back(CItemListModel::ArtRole);
  int role = CItemListModel::FirstFieldRole;
#define QTUI_FIELD_ROLE(name, type, init) \
  if (a.name != b.name) \
    roles.push_back(role); \
  ++role;
  QTUI_ROW_FIELDS(QTUI_FIELD_ROLE)
#undef QTUI_FIELD_ROLE
  return roles;
}

// Between rendezvous the list is closed at the next one, the Qt thread not waiting for it.
void CloseList(IBackend& backend, int handle)
{
  if (!backend.Later([&backend, handle] { backend.CloseList(handle); }))
    backend.CloseList(handle);
}

} // namespace

CItemListModel::CItemListModel(QObject* parent) : QAbstractListModel(parent)
{
}

CItemListModel::~CItemListModel()
{
  Attach(-1);
}

int CItemListModel::rowCount(const QModelIndex& parent) const
{
  return parent.isValid() ? 0 : count();
}

QVariant CItemListModel::data(const QModelIndex& index, int role) const
{
  if (!index.isValid() || index.row() >= count())
    return {};
  const ItemRow& row = m_rows[index.row()];
  switch (role)
  {
    case Qt::DisplayRole:
      return QString::fromStdString(row.label);
    case KeyRole:
      return QString::fromStdString(row.key);
    case ArtRole:
      return ArtMap(row.art);
    default:
      return RowField(row, role - FirstFieldRole);
  }
}

QHash<int, QByteArray> CItemListModel::roleNames() const
{
  QHash<int, QByteArray> names{{KeyRole, "key"}, {ArtRole, "art"}};
  const QList<QByteArray>& fields = RowFieldNames();
  for (int i = 0; i < fields.size(); ++i)
    names.insert(FirstFieldRole + i, fields[i]);
  return names;
}

void CItemListModel::Attach(int handle)
{
  CStateHub* hub = CStateHub::Instance();
  if (m_handle >= 0 && hub)
    hub->RemoveList(m_handle);
  m_handle = handle;
  m_state = ListState{};
  ForgetInfo();
  if (m_handle >= 0 && hub)
    hub->AddList(m_handle, this);
}

void CItemListModel::ClearRows()
{
  if (m_rows.empty())
    return;
  beginResetModel();
  m_rows.clear();
  m_keys.clear();
  endResetModel();
  RowsChanged();
  Q_EMIT countChanged();
}

void CItemListModel::RemoveRows()
{
  if (m_rows.empty())
    return;
  beginRemoveRows({}, 0, count() - 1);
  m_rows.clear();
  m_keys.clear();
  endRemoveRows();
  RowsChanged();
  Q_EMIT countChanged();
}

void CItemListModel::ApplyState(const ListState& state)
{
  IBackend* backend = Backend();
  const bool fetch = state.generation != 0 && state.generation != m_state.generation;
  m_state = state;
  if (fetch)
    ForgetInfo();
  if (fetch && backend && m_handle >= 0)
    Apply(backend->GetListItems(m_handle));
}

void CItemListModel::setReadOrder(int order)
{
  if (order == m_readOrder)
    return;
  m_readOrder = order;
  Q_EMIT readOrderChanged();
  if (order > 0 || m_handle < 0)
    return;
  const auto read = [handle = m_handle]
  {
    if (CStateHub* hub = CStateHub::Instance())
      hub->ReadWaiting(handle);
  };
  IBackend* backend = Backend();
  if (!backend || !backend->Later(read))
    read();
}

void CItemListModel::ApplyFetched(const ListState& state, std::vector<ItemRow>&& rows)
{
  m_state = state;
  ForgetInfo();
  Apply(std::move(rows));
}

bool CItemListModel::SameRows(const std::vector<ItemRow>& rows) const
{
  return Keys(rows) == m_keys;
}

void CItemListModel::ApplyRows(const std::vector<const RowUpdate*>& updates)
{
  std::vector<QList<int>> roles(m_rows.size());
  bool changed = false;
  for (const RowUpdate* update : updates)
  {
    if (update->handle != m_handle || update->generation != m_state.generation ||
        update->row < 0 || update->row >= count() || m_rows[update->row].key != update->item.key)
      continue;
    for (int role : ChangedRoles(m_rows[update->row], update->item))
    {
      if (!roles[update->row].contains(role))
        roles[update->row].push_back(role);
    }
    m_rows[update->row] = update->item;
    m_info.erase(m_keys[update->row]);
    changed = true;
  }
  if (!changed)
    return;
  EmitChanged(roles);
  RefreshItems();
  RowsChanged();
}

void CItemListModel::EmitChanged(const std::vector<QList<int>>& roles)
{
  for (size_t first = 0; first < roles.size();)
  {
    if (roles[first].empty())
    {
      ++first;
      continue;
    }
    QList<int> run = roles[first];
    size_t last = first;
    for (; last + 1 < roles.size() && !roles[last + 1].empty(); ++last)
    {
      for (int role : roles[last + 1])
      {
        if (!run.contains(role))
          run.push_back(role);
      }
    }
    Q_EMIT dataChanged(index(static_cast<int>(first)), index(static_cast<int>(last)), run);
    first = last + 1;
  }
}

void CItemListModel::Apply(std::vector<ItemRow>&& next)
{
  const int oldCount = count();
  std::vector<std::string> want = Keys(next);

  std::unordered_map<std::string, int> oldRow;
  oldRow.reserve(m_keys.size());
  for (size_t i = 0; i < m_keys.size(); ++i)
    oldRow.emplace(m_keys[i], static_cast<int>(i));

  // Rows that stay, in the new order, by their old row; those on a longest increasing run
  // of old rows keep their place, the others move.
  std::vector<int> from(want.size(), -1);
  std::vector<bool> kept(m_keys.size(), false);
  std::vector<int> keptOld;
  std::vector<int> keptNew;
  for (size_t i = 0; i < want.size(); ++i)
  {
    if (const auto it = oldRow.find(want[i]); it != oldRow.end())
    {
      from[i] = it->second;
      kept[it->second] = true;
      keptOld.push_back(it->second);
      keptNew.push_back(static_cast<int>(i));
    }
  }
  const std::vector<bool> stays = LongestIncreasing(keptOld);
  std::vector<bool> removed(kept.size());
  for (size_t i = 0; i < kept.size(); ++i)
    removed[i] = !kept[i];
  std::vector<bool> inserted(want.size());
  for (size_t i = 0; i < want.size(); ++i)
    inserted[i] = from[i] < 0;
  const size_t moves = static_cast<size_t>(std::count(stays.begin(), stays.end(), false));
  const size_t changed = moves + Marked(removed) + Marked(inserted);

  const bool reordered = Marked(removed) == 0 && Marked(inserted) == 0;
  // As many items, none of them kept; or, in a list whose rows need not be followed, few kept in
  // the order they had: a random list read again. Its rows change in place, and a view gives
  // its delegates their new rows where it stands. A long list only reordered is a re-sort.
  const size_t inOrder = Marked(stays);
  const size_t rows = m_rows.size();
  if (oldCount > 0 && next.size() == rows &&
      (keptOld.empty() ||
       (ResetsRows() && 3 * inOrder < 2 * rows && rows - inOrder >= 2 &&
        (!reordered || changed <= ResetThreshold(rows)))))
  {
    std::vector<QList<int>> roles(rows);
    for (size_t i = 0; i < rows; ++i)
      roles[i] = ChangedRoles(m_rows[i], next[i]);
    m_rows = std::move(next);
    m_keys = std::move(want);
    EmitChanged(roles);
  }
  else if (oldCount > 0 && changed > ResetThreshold(std::max(m_rows.size(), next.size())) &&
           (reordered || ResetsRows()))
  {
    if (reordered)
    {
      // The same rows in another order: a view keeps its delegates and gives them their new
      // rows, where a reset would make them all anew.
      Q_EMIT layoutAboutToBeChanged({}, QAbstractItemModel::VerticalSortHint);
      std::vector<int> newRow(m_keys.size());
      for (size_t i = 0; i < from.size(); ++i)
        newRow[from[i]] = static_cast<int>(i);
      const QModelIndexList persistent = persistentIndexList();
      QModelIndexList moved;
      moved.reserve(persistent.size());
      for (const QModelIndex& at : persistent)
        moved.push_back(index(newRow[at.row()]));
      m_rows = std::move(next);
      m_keys = std::move(want);
      changePersistentIndexList(persistent, moved);
      Q_EMIT layoutChanged({}, QAbstractItemModel::VerticalSortHint);
    }
    else
    {
      beginResetModel();
      m_rows = std::move(next);
      m_keys = std::move(want);
      endResetModel();
    }
  }
  else
  {
    // What each row is now, by its new row: -1 for rows that go.
    std::vector<int> now(m_keys.size(), -1);
    for (size_t i = 0; i < want.size(); ++i)
    {
      if (from[i] >= 0)
        now[from[i]] = static_cast<int>(i);
    }
    // The rows and their keys change together, a step at a time: at each signal a view can ask
    // any row below count() about its item, and the backend's row is found by its key.
    std::unordered_map<std::string, int> backendRow;
    backendRow.reserve(want.size());
    for (size_t i = 0; i < want.size(); ++i)
      backendRow.emplace(want[i], static_cast<int>(i));
    m_backendRow = &backendRow;

    // Removals, last first, a run at a time.
    for (int i = static_cast<int>(now.size()) - 1; i >= 0;)
    {
      if (now[i] >= 0)
      {
        --i;
        continue;
      }
      const int last = i;
      while (i >= 0 && now[i] < 0)
        --i;
      beginRemoveRows({}, i + 1, last);
      m_rows.erase(m_rows.begin() + i + 1, m_rows.begin() + last + 1);
      m_keys.erase(m_keys.begin() + i + 1, m_keys.begin() + last + 1);
      now.erase(now.begin() + i + 1, now.begin() + last + 1);
      endRemoveRows();
    }

    // Moves: each row off the run goes after the row before it in the new order, which is
    // in place already.
    for (size_t k = 0; k < keptNew.size(); ++k)
    {
      if (stays[k])
        continue;
      const int at = static_cast<int>(std::find(now.begin(), now.end(), keptNew[k]) - now.begin());
      const int after =
          k == 0 ? -1
                 : static_cast<int>(std::find(now.begin(), now.end(), keptNew[k - 1]) - now.begin());
      const int to = after + 1;
      if (at == to)
        continue;
      beginMoveRows({}, at, at, {}, to);
      const int dest = at < to ? to - 1 : to;
      if (at < dest)
      {
        std::rotate(m_rows.begin() + at, m_rows.begin() + at + 1, m_rows.begin() + dest + 1);
        std::rotate(m_keys.begin() + at, m_keys.begin() + at + 1, m_keys.begin() + dest + 1);
        std::rotate(now.begin() + at, now.begin() + at + 1, now.begin() + dest + 1);
      }
      else
      {
        std::rotate(m_rows.begin() + dest, m_rows.begin() + at, m_rows.begin() + at + 1);
        std::rotate(m_keys.begin() + dest, m_keys.begin() + at, m_keys.begin() + at + 1);
        std::rotate(now.begin() + dest, now.begin() + at, now.begin() + at + 1);
      }
      endMoveRows();
    }

    // The rows that stay are in the new order: insert the others around them.
    for (size_t i = 0; i < want.size();)
    {
      if (from[i] >= 0)
      {
        ++i;
        continue;
      }
      const size_t first = i;
      while (i < want.size() && from[i] < 0)
        ++i;
      beginInsertRows({}, static_cast<int>(first), static_cast<int>(i) - 1);
      m_rows.insert(m_rows.begin() + first, next.begin() + first, next.begin() + i);
      m_keys.insert(m_keys.begin() + first, want.begin() + first, want.begin() + i);
      endInsertRows();
    }
    m_backendRow = nullptr;

    // Rows whose data changed.
    std::vector<QList<int>> roles(m_rows.size());
    bool changedData = false;
    for (size_t i = 0; i < m_rows.size(); ++i)
    {
      if (m_rows[i] == next[i])
        continue;
      roles[i] = ChangedRoles(m_rows[i], next[i]);
      m_rows[i] = std::move(next[i]);
      changedData = true;
    }
    if (changedData)
      EmitChanged(roles);
  }

  RefreshItems();
  RowsChanged();
  if (count() != oldCount)
    Q_EMIT countChanged();
}

int CItemListModel::RowOf(const std::string& key) const
{
  const auto it = std::find(m_keys.begin(), m_keys.end(), key);
  return it != m_keys.end() ? static_cast<int>(it - m_keys.begin()) : -1;
}

int CItemListModel::BackendRow(int row) const
{
  if (row < 0 || row >= count() || row >= static_cast<int>(m_keys.size()))
    return -1;
  if (!m_backendRow)
    return row;
  const auto it = m_backendRow->find(m_keys[row]);
  return it != m_backendRow->end() ? it->second : -1;
}

void CItemListModel::RefreshItems()
{
  IBackend* backend = Backend();
  for (auto it = m_items.begin(); it != m_items.end();)
  {
    if (!it->second)
    {
      it = m_items.erase(it);
      continue;
    }
    // an item whose row went keeps what it had
    const int row = RowOf(it->first);
    ItemData item;
    if (row >= 0 && backend && m_handle >= 0 && backend->GetListItem(m_handle, row, item))
      it->second->Set(item);
    ++it;
  }
}

QObject* CItemListModel::itemAt(int row)
{
  if (row < 0 || row >= count() || row >= static_cast<int>(m_keys.size()))
    return nullptr;
  QPointer<CMediaItem>& item = m_items[m_keys[row]];
  if (!item)
  {
    item = new CMediaItem();
    QQmlEngine::setObjectOwnership(item, QQmlEngine::JavaScriptOwnership);
    item->SetInfoSource(
        [model = QPointer<CItemListModel>(this), key = m_keys[row]](const std::string& label)
        {
          if (!model)
            return std::string();
          return model->info(model->RowOf(key), QString::fromStdString(label)).toStdString();
        });
    ItemData data;
    IBackend* backend = Backend();
    const int at = BackendRow(row);
    if (backend && m_handle >= 0 && at >= 0 && backend->GetListItem(m_handle, at, data))
      item->Set(data);
    else
      item->Set(ItemData{m_rows[row]});
  }
  return item;
}

QString CItemListModel::info(int row, const QString& label)
{
  IBackend* backend = Backend();
  const int at = BackendRow(row);
  if (!backend || m_handle < 0 || at < 0)
    return {};
  return QString::fromStdString(backend->GetListItemLabel(m_handle, at, label.toStdString()));
}

QString CItemListModel::infoLater(int row, const QString& label)
{
  IBackend* backend = Backend();
  const int at = BackendRow(row);
  if (!backend || m_handle < 0 || at < 0)
    return {};
  const std::string& key = m_keys[row];
  const int64_t minute = QDateTime::currentSecsSinceEpoch() / 60;
  QHash<QString, SInfo>& answers = m_info[key];
  const auto it = answers.constFind(label);
  if (it != answers.constEnd() && it->minute == minute)
    return it->value;
  const QString known = it != answers.constEnd() ? it->value : QString();
  QStringList& asked = m_infoAsked[key];
  if (asked.contains(label))
    return known;
  if (!m_infoScheduled)
  {
    m_infoScheduled = backend->Later(
        [model = QPointer<CItemListModel>(this), backend]
        {
          if (model)
            model->AnswerInfo(*backend);
        });
    if (!m_infoScheduled)
    {
      // in a rendezvous, or not threaded: at once
      const QString value =
          QString::fromStdString(backend->GetListItemLabel(m_handle, at, label.toStdString()));
      answers.insert(label, {value, minute});
      return value;
    }
  }
  asked.append(label);
  return known;
}

void CItemListModel::AnswerInfo(IBackend& backend)
{
  m_infoScheduled = false;
  const int64_t minute = QDateTime::currentSecsSinceEpoch() / 60;
  for (auto& [key, labels] : std::exchange(m_infoAsked, {}))
  {
    const int row = RowOf(key);
    if (row < 0 || m_handle < 0)
      continue;
    QHash<QString, SInfo>& answers = m_info[key];
    for (const QString& label : labels)
      answers.insert(label, {QString::fromStdString(backend.GetListItemLabel(
                                 m_handle, row, label.toStdString())),
                             minute});
  }
  ++m_infoRevision;
  Q_EMIT infoRevisionChanged();
}

void CItemListModel::ForgetInfo()
{
  m_info.clear();
  m_infoAsked.clear();
}

bool CItemListModel::act(int row, const QVariant& action)
{
  IBackend* backend = Backend();
  const int at = BackendRow(row);
  if (!backend || m_handle < 0 || at < 0 || !AcceptsActions())
    return false;
  bool numeric = false;
  int id = action.toInt(&numeric);
  if (!numeric)
    id = backend->TranslateAction(action.toString().toStdString());
  return id > 0 && backend->DoListItemAction(m_handle, at, id);
}

QVariantMap CItemListModel::get(int row) const
{
  QVariantMap map;
  if (row < 0 || row >= count())
    return map;
  const QHash<int, QByteArray> roles = roleNames();
  for (auto it = roles.constBegin(); it != roles.constEnd(); ++it)
    map.insert(QString::fromLatin1(it.value()), data(index(row), it.key()));
  return map;
}

int CItemListModel::indexOf(const QString& path) const
{
  const std::string p = path.toStdString();
  for (size_t i = 0; i < m_rows.size(); ++i)
  {
    if (m_rows[i].path == p)
      return static_cast<int>(i);
  }
  return -1;
}

QString CItemListModel::keyAt(int row) const
{
  return row >= 0 && row < count() ? QString::fromStdString(m_rows[row].key) : QString();
}

CDirectoryModel::CDirectoryModel(QObject* parent) : CItemListModel(parent)
{
}

CDirectoryModel::~CDirectoryModel()
{
  Close();
}

void CDirectoryModel::componentComplete()
{
  m_windowId = WindowIdOf(this);
  m_complete = true;
  Open();
}

#define QTUI_SPEC_SETTER(setter, field, signal, Type, convert) \
  void CDirectoryModel::setter(Type value) \
  { \
    auto v = convert; \
    if (m_spec.field == v) \
      return; \
    m_spec.field = std::move(v); \
    Q_EMIT signal(); \
    SpecChanged(); \
  }

QTUI_SPEC_SETTER(setPath, path, pathChanged, const QString&, value.toStdString())
QTUI_SPEC_SETTER(setLimit, limit, limitChanged, int, value)
QTUI_SPEC_SETTER(setSortBy, sortBy, sortByChanged, const QString&, value.toStdString())
QTUI_SPEC_SETTER(setSortOrder, sortOrder, sortOrderChanged, const QString&, value.toStdString())
QTUI_SPEC_SETTER(setTarget, target, targetChanged, const QString&, value.toStdString())
QTUI_SPEC_SETTER(setBrowse, browse, browseChanged, const QString&, value.toStdString())

#undef QTUI_SPEC_SETTER

void CDirectoryModel::setActive(bool active)
{
  if (m_active == active)
    return;
  m_active = active;
  Q_EMIT activeChanged();
  if (!m_complete)
    return;
  // Rows stay while inactive; they are refreshed when the list opens again.
  if (m_active)
    Open();
  else
    Close();
  UpdateStatus();
}

void CDirectoryModel::SpecChanged()
{
  if (!m_complete)
    return;
  Close();
  m_loaded = false;
  ClearRows();
  Open();
  UpdateStatus();
}

void CDirectoryModel::Open()
{
  IBackend* backend = Backend();
  m_error = false;
  if (Handle() >= 0 || !m_active || m_spec.path.empty() || !backend)
  {
    UpdateStatus();
    return;
  }
  if (backend->Later([model = QPointer<CDirectoryModel>(this)] {
        if (model)
          model->Open();
      }))
    return;
  const int handle = backend->OpenList(m_windowId, m_spec);
  if (handle < 0)
  {
    m_error = true;
    UpdateStatus();
    return;
  }
  Attach(handle);
}

void CDirectoryModel::Close()
{
  const int handle = Handle();
  if (handle < 0)
    return;
  const bool wasUpdating = updating();
  Attach(-1);
  if (IBackend* backend = Backend())
    CloseList(*backend, handle);
  if (wasUpdating)
    Q_EMIT updatingChanged();
}

void CDirectoryModel::ApplyState(const ListState& state)
{
  if (Handle() < 0)
    return;
  const bool updatingChange = state.updating != updating();
  const bool fetch = state.generation != 0 && state.generation != State().generation;
  CItemListModel::ApplyState(state);
  if (fetch)
    m_loaded = true;
  if (updatingChange)
    Q_EMIT updatingChanged();
  UpdateStatus();
}

void CDirectoryModel::UpdateStatus()
{
  Status status = Null;
  if (m_error)
    status = Error;
  else if (m_loaded)
    status = Ready;
  else if (Handle() >= 0)
    status = Loading;
  if (status == m_status)
    return;
  m_status = status;
  Q_EMIT statusChanged();
}

CMediaLevel::CMediaLevel(CMediaWindow* window) : CItemListModel(window), m_window(window)
{
}

QVariantMap CMediaLevel::art() const
{
  return ArtMap(m_art);
}

QVariantMap CMediaLevel::properties() const
{
  QVariantMap map;
  for (const auto& [name, value] : m_properties)
    map.insert(QString::fromStdString(name), QString::fromStdString(value));
  return map;
}

QVariantMap CMediaLevel::view() const
{
  return ViewMap(m_view);
}

void CMediaLevel::RowsChanged()
{
  const int previous = m_currentIndex;
  if (m_currentIndex >= count())
    m_currentIndex = count() - 1;
  if (m_currentIndex != previous)
    Q_EMIT currentIndexChanged();
  m_window->LevelRowsChanged(this, previous);
}

bool CMediaLevel::AcceptsActions() const
{
  return live() && !m_window->loading();
}

bool CMediaLevel::SetDirectory(const MediaWindowState& state)
{
  if (m_directory == state.directory && m_label == state.label && m_content == state.content &&
      m_art == state.art && m_properties == state.properties && m_view == state.view)
    return false;
  m_directory = state.directory;
  m_label = state.label;
  m_content = state.content;
  m_art = state.art;
  m_properties = state.properties;
  m_view = state.view;
  Q_EMIT directoryChanged();
  return true;
}

void CMediaLevel::SetDepth(int depth)
{
  if (depth == m_depth)
    return;
  m_depth = depth;
  Q_EMIT depthChanged();
}

void CMediaLevel::SetLive(int handle)
{
  if (handle == Handle())
    return;
  Attach(handle);
  Q_EMIT liveChanged();
}

bool CMediaLevel::SameKind(const MediaWindowState& state) const
{
  return m_content == state.content && m_view.id == state.view.id;
}

int CMediaLevels::rowCount(const QModelIndex& parent) const
{
  return parent.isValid() ? 0 : static_cast<int>(m_levels.size());
}

QVariant CMediaLevels::data(const QModelIndex& index, int role) const
{
  if (!index.isValid() || index.row() >= rowCount() || role != Qt::UserRole)
    return {};
  return QVariant::fromValue<QObject*>(m_levels[index.row()]);
}

QHash<int, QByteArray> CMediaLevels::roleNames() const
{
  return {{Qt::UserRole, "level"}};
}

void CMediaLevels::Add(CMediaLevel* level)
{
  const int row = rowCount();
  beginInsertRows({}, row, row);
  m_levels.push_back(level);
  endInsertRows();
}

void CMediaLevels::Remove(CMediaLevel* level)
{
  const auto it = std::ranges::find(m_levels, level);
  if (it == m_levels.end())
    return;
  const int row = static_cast<int>(it - m_levels.begin());
  beginRemoveRows({}, row, row);
  m_levels.erase(it);
  endRemoveRows();
}

CMediaWindow::CMediaWindow(QObject* parent)
  : QObject(parent), m_levels(new CMediaLevels(this)), m_current(new CMediaItem(this))
{
  m_current->SetInfoSource(
      [this](const std::string& label)
      { return info(currentIndex(), QString::fromStdString(label)).toStdString(); });
}

CMediaWindow::~CMediaWindow()
{
  if (m_live)
    m_live->SetLive(-1);
  if (CStateHub* hub = CStateHub::Instance(); hub && m_handle >= 0)
    hub->RemoveMediaWindow(m_handle);
  if (IBackend* backend = Backend(); backend && m_handle >= 0)
    CloseList(*backend, m_handle);
}

void CMediaWindow::componentComplete()
{
  IBackend* backend = Backend();
  m_handle = backend ? backend->OpenMediaWindow(WindowIdOf(this)) : -1;
  if (CStateHub* hub = CStateHub::Instance(); hub && m_handle >= 0)
    hub->AddMediaWindow(m_handle, this);
}

QVariantMap CMediaWindow::art() const
{
  return ArtMap(m_state.art);
}

QVariantMap CMediaWindow::properties() const
{
  QVariantMap map;
  for (const auto& [name, value] : m_state.properties)
    map.insert(QString::fromStdString(name), QString::fromStdString(value));
  return map;
}

QObject* CMediaWindow::current() const
{
  return m_current;
}

QVariantMap CMediaWindow::view() const
{
  return ViewMap(m_state.view);
}

QVariantList CMediaWindow::views() const
{
  QVariantList list;
  for (const ViewInfo& view : m_state.views)
    list.append(ViewMap(view));
  return list;
}

QObject* CMediaWindow::loadingLevel() const
{
  if (m_state.loadingPath.empty())
    return nullptr;
  for (CMediaLevel* level : m_levels->Levels())
  {
    if (level != m_live && level->m_directory == m_state.loadingPath && level->count() > 0)
      return level;
  }
  return nullptr;
}

QObject* CMediaWindow::level() const
{
  return m_live;
}

QAbstractItemModel* CMediaWindow::levels() const
{
  return m_levels;
}

QVariantList CMediaWindow::letters() const
{
  QVariantList list;
  for (const LetterInfo& letter : m_state.letters)
    list.append(QVariantMap{{QStringLiteral("letter"), QString::fromStdString(letter.letter)},
                            {QStringLiteral("row"), letter.row}});
  return list;
}

QVariantMap CMediaWindow::get(int row) const
{
  return m_live ? m_live->get(row) : QVariantMap();
}

int CMediaWindow::indexOf(const QString& path) const
{
  return m_live ? m_live->indexOf(path) : -1;
}

QString CMediaWindow::keyAt(int row) const
{
  return m_live ? m_live->keyAt(row) : QString();
}

QObject* CMediaWindow::itemAt(int row)
{
  return m_live ? m_live->itemAt(row) : nullptr;
}

QString CMediaWindow::info(int row, const QString& label)
{
  return m_live ? m_live->info(row, label) : QString();
}

bool CMediaWindow::act(int row, const QVariant& action)
{
  return m_live && m_live->act(row, action);
}

void CMediaWindow::cancelLoad()
{
  if (IBackend* backend = Backend(); backend && m_handle >= 0 && m_state.loading)
    backend->CancelMediaLoad(m_handle);
}

void CMediaWindow::sendAction(int action, const QString& text)
{
  if (IBackend* backend = Backend(); backend && m_handle >= 0 && !m_state.loading)
    backend->SendMediaAction(m_handle, action, text.toStdString());
}

QStringList CMediaWindow::sorts() const
{
  QStringList list;
  for (const SortInfo& sort : m_state.sorts)
    list.append(QString::fromStdString(sort.label));
  return list;
}

QString CMediaWindow::order() const
{
  switch (m_state.order)
  {
    case SortDirection::Ascending:
      return QStringLiteral("ascending");
    case SortDirection::Descending:
      return QStringLiteral("descending");
    default:
      return {};
  }
}

void CMediaWindow::Command(MediaCommand command, int value, const QString& text)
{
  if (IBackend* backend = Backend(); backend && m_handle >= 0 && !m_state.loading)
    backend->SendMediaCommand(m_handle, command, value, text.toStdString());
}

void CMediaWindow::setSort(int index)
{
  if (index >= 0 && index < static_cast<int>(m_state.sorts.size()))
    Command(MediaCommand::Sort, index);
}

void CMediaWindow::toggleOrder()
{
  if (m_state.order != SortDirection::None)
    Command(MediaCommand::Order);
}

void CMediaWindow::setView(int id)
{
  if (std::ranges::any_of(m_state.views, [id](const ViewInfo& view) { return view.id == id; }))
    Command(MediaCommand::View, id);
}

void CMediaWindow::nextWatched()
{
  if (!m_state.watched.empty())
    Command(MediaCommand::Watched);
}

void CMediaWindow::setFilter(const QString& text)
{
  Command(MediaCommand::Filter, 0, text);
}

void CMediaWindow::openFilter()
{
  Command(MediaCommand::OpenFilter);
}

void CMediaWindow::search()
{
  Command(MediaCommand::Search);
}

void CMediaWindow::searchGuide(const QString& text, int options)
{
  Command(MediaCommand::SearchGuide, options, text);
}

void CMediaWindow::setCurrentIndex(int row)
{
  if (!m_live || row < 0 || row >= m_live->count() || row == m_live->m_currentIndex)
    return;
  m_live->m_currentIndex = row;
  if (IBackend* backend = Backend(); backend && m_handle >= 0)
  {
    // a key answered between rendezvous: Kodi learns the row before the next key it handles
    const int handle = m_handle;
    if (!backend->Later([backend, handle, row] { backend->SelectMediaItem(handle, row); }))
      backend->SelectMediaItem(handle, row);
  }
  UpdateCurrent();
  Q_EMIT m_live->currentIndexChanged();
  Q_EMIT currentIndexChanged();
}

CMediaLevel* CMediaWindow::LevelFor(const MediaWindowState& state)
{
  const std::vector<CMediaLevel*>& levels = m_levels->Levels();
  // one with rows of the directory, kept or pooled; else the one pooled for the kind that was
  // live last
  CMediaLevel* pooled = nullptr;
  for (CMediaLevel* level : levels)
  {
    if (level == m_live)
      continue;
    if (level->m_directory == state.directory)
      return level;
    if (level->m_depth < 0 && level->SameKind(state) &&
        (!pooled || level->m_liveAt > pooled->m_liveAt))
      pooled = level;
  }
  if (pooled)
    return pooled;
  auto* level = new CMediaLevel(this);
  m_levels->Add(level);
  return level;
}

void CMediaWindow::Arrange(const std::vector<std::string>& history)
{
  std::vector<CMediaLevel*> pooled;
  for (CMediaLevel* level : m_levels->Levels())
  {
    if (level == m_live)
    {
      level->SetDepth(static_cast<int>(history.size()));
      continue;
    }
    const auto it = std::ranges::find(history, level->m_directory);
    if (it != history.end())
      level->SetDepth(static_cast<int>(it - history.begin()));
    else
    {
      level->SetDepth(-1);
      pooled.push_back(level);
    }
  }
  // those live the longest ago go
  std::ranges::sort(pooled, {}, &CMediaLevel::m_liveAt);
  for (size_t i = 0; i + POOLED < pooled.size(); ++i)
  {
    m_levels->Remove(pooled[i]);
    pooled[i]->deleteLater();
  }
}

void CMediaWindow::LevelRowsChanged(CMediaLevel* level, int previous)
{
  if (m_applying || level != m_live)
    return;
  UpdateCurrent();
  if (level->m_currentIndex != previous)
    Q_EMIT currentIndexChanged();
}

void CMediaWindow::Apply(const MediaWindowState& state)
{
  const bool wasReady = m_ready;
  const bool directory = state.path != m_state.path || state.label != m_state.label ||
                         state.content != m_state.content || state.art != m_state.art ||
                         state.properties != m_state.properties;
  const bool view = state.view != m_state.view || state.views != m_state.views;
  const bool selected = state.selectSequence != m_sequence;
  const bool loading = state.loading != m_state.loading ||
                       state.loadingPath != m_state.loadingPath ||
                       state.loadingNavigation != m_state.loadingNavigation;
  const bool letters = state.letters != m_state.letters;
  const bool options = state.sorts != m_state.sorts || state.sort != m_state.sort ||
                       state.order != m_state.order || state.watched != m_state.watched ||
                       state.filter != m_state.filter;
  // another directory has a level of its own; its rows came with it
  const bool other =
      state.list.generation != 0 && (!m_live || m_live->m_directory != state.directory);
  // the same rows again under a new generation keep their delegates where they are
  IBackend* backend = Backend();
  std::optional<std::vector<ItemRow>> rows;
  if (!other && m_live && count() > 0 && state.list.generation != 0 &&
      state.list.generation != m_live->State().generation && backend && m_handle >= 0)
    rows = backend->GetListItems(m_handle);
  const bool rearrange = rows && (view || options || !m_live->SameRows(*rows));
  if (other && count() > 0)
    Q_EMIT navigating(static_cast<Navigation>(state.navigation));
  if (rearrange)
    Q_EMIT rearranging();
  m_state = state;
  m_sequence = state.selectSequence;
  m_ready = m_ready || state.list.generation != 0;

  // the rows first, as the selection is a row of these; current changes once, after both
  CMediaLevel* const left = m_live;
  const int previous = currentIndex();
  const int previousCount = count();
  m_applying = true;
  if (other)
  {
    CMediaLevel* next = LevelFor(state);
    if (m_live)
      m_live->SetLive(-1);
    m_live = next;
    if (next->m_directory != state.directory)
    {
      next->RemoveRows();
      next->m_currentIndex = -1;
    }
    next->m_liveAt = ++m_liveCount;
    next->SetLive(m_handle);
  }
  if (m_live)
  {
    m_live->SetDirectory(state);
    Arrange(state.history);
    if (rows)
      m_live->ApplyFetched(state.list, std::move(*rows));
    else
      m_live->ApplyState(state.list);
    const int row = m_live->m_currentIndex;
    if (selected && state.selected >= 0 && state.selected < m_live->count())
      m_live->m_currentIndex = state.selected;
    if (m_live->m_currentIndex != row)
      Q_EMIT m_live->currentIndexChanged();
  }
  m_applying = false;
  UpdateCurrent();

  if (m_ready != wasReady)
    Q_EMIT readyChanged();
  if (m_live != left)
    Q_EMIT levelChanged();
  if (count() != previousCount || m_live != left)
    Q_EMIT countChanged();
  if (directory)
    Q_EMIT directoryChanged();
  if (view)
    Q_EMIT viewChanged();
  if (letters)
    Q_EMIT lettersChanged();
  if (options)
    Q_EMIT optionsChanged();
  if (loading)
    Q_EMIT loadingChanged();
  if (currentIndex() != previous || m_live != left)
    Q_EMIT currentIndexChanged();
  if (selected)
    Q_EMIT windowSelected();
  if (rearrange)
    Q_EMIT rearranged();
}

void CMediaWindow::UpdateCurrent()
{
  ItemData item;
  IBackend* backend = Backend();
  const int row = currentIndex();
  // between rendezvous the row's own fields now, its details at the next rendezvous
  const bool later =
      row >= 0 && backend && m_handle >= 0 &&
      backend->Later(
          [window = QPointer<CMediaWindow>(this), row]
          {
            if (window && window->currentIndex() == row)
              window->UpdateCurrent();
          });
  if (later || row < 0 || !backend || m_handle < 0 || !backend->GetListItem(m_handle, row, item))
  {
    if (m_live && row >= 0 && row < m_live->count())
      item = ItemData{m_live->Rows()[row]};
  }
  m_current->Set(item);
}

CWindowItems::CWindowItems(QObject* parent) : CItemListModel(parent), m_item(new CMediaItem(this))
{
  m_item->SetInfoSource([this](const std::string& label)
                        { return info(0, QString::fromStdString(label)).toStdString(); });
}

CWindowItems::~CWindowItems()
{
  Close();
}

void CWindowItems::componentComplete()
{
  m_windowId = WindowIdOf(this);
  m_complete = true;
  Open();
}

void CWindowItems::setControl(int control)
{
  if (m_control == control)
    return;
  m_control = control;
  Q_EMIT controlChanged();
  if (!m_complete)
    return;
  Close();
  ClearRows();
  Open();
}

void CWindowItems::setActive(bool active)
{
  if (m_active == active)
    return;
  m_active = active;
  Q_EMIT activeChanged();
  if (!m_complete)
    return;
  if (m_active)
    Open();
  else
    Close();
}

QObject* CWindowItems::item() const
{
  return m_item;
}

void CWindowItems::click(int controlId)
{
  if (IBackend* backend = Backend(); backend && m_complete)
    backend->ClickControl(m_windowId, controlId);
}

void CWindowItems::Open()
{
  IBackend* backend = Backend();
  if (Handle() >= 0 || !m_active || !backend)
    return;
  // between rendezvous (made active on a frame) the list opens at the next one
  if (backend->Later([items = QPointer<CWindowItems>(this)] {
        if (items)
          items->Open();
      }))
    return;
  if (const int handle = backend->OpenWindowItems(m_windowId, m_control); handle >= 0)
    Attach(handle);
}

void CWindowItems::Close()
{
  const int handle = Handle();
  if (handle < 0)
    return;
  Attach(-1);
  if (IBackend* backend = Backend())
    CloseList(*backend, handle);
  ClearRows();
}

void CWindowItems::RowsChanged()
{
  ItemData item;
  IBackend* backend = Backend();
  if (count() > 0 && !(backend && Handle() >= 0 && backend->GetListItem(Handle(), 0, item)))
    item = ItemData{Rows()[0]};
  m_item->Set(item);
}

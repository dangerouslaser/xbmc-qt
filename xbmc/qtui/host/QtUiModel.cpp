/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiModel.h"

#include <algorithm>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

using namespace KODI::QTUI;

namespace
{

IBackend* Backend()
{
  SHostContext* context = HostContext();
  return context ? context->backend : nullptr;
}

// Identity of each item: its path, and which occurrence of that path it is.
std::vector<std::string> Keys(const std::vector<ListItem>& items)
{
  std::vector<std::string> keys;
  keys.reserve(items.size());
  std::unordered_map<std::string, int> seen;
  for (const ListItem& item : items)
    keys.push_back(item.path + '\n' + std::to_string(seen[item.path]++));
  return keys;
}

QVariant RoleData(const ListItem& item, int role)
{
  switch (role)
  {
    case CDirectoryModel::LabelRole:
      return QString::fromStdString(item.label);
    case CDirectoryModel::Label2Role:
      return QString::fromStdString(item.label2);
    case CDirectoryModel::PathRole:
      return QString::fromStdString(item.path);
    case CDirectoryModel::IsFolderRole:
      return item.isFolder;
    case CDirectoryModel::MediaTypeRole:
      return QString::fromStdString(item.mediaType);
    case CDirectoryModel::ArtRole:
    {
      QVariantMap art;
      for (const auto& [type, url] : item.art)
        art.insert(QString::fromStdString(type), QString::fromStdString(url));
      return art;
    }
    case CDirectoryModel::TitleRole:
      return QString::fromStdString(item.title);
    case CDirectoryModel::YearRole:
      return item.year;
    case CDirectoryModel::RatingRole:
      return item.rating;
    case CDirectoryModel::PlotRole:
      return QString::fromStdString(item.plot);
    case CDirectoryModel::DurationRole:
      return item.duration;
    case CDirectoryModel::PlayCountRole:
      return item.playCount;
    case CDirectoryModel::ResumePercentRole:
      return item.resumePercent;
    case CDirectoryModel::SeasonRole:
      return item.season;
    case CDirectoryModel::EpisodeRole:
      return item.episode;
    case CDirectoryModel::ShowTitleRole:
      return QString::fromStdString(item.showTitle);
    default:
      return {};
  }
}

} // namespace

CDirectoryModel::CDirectoryModel(QObject* parent) : QAbstractListModel(parent)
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

int CDirectoryModel::rowCount(const QModelIndex& parent) const
{
  return parent.isValid() ? 0 : static_cast<int>(m_items.size());
}

QVariant CDirectoryModel::data(const QModelIndex& index, int role) const
{
  if (!index.isValid() || index.row() >= static_cast<int>(m_items.size()))
    return {};
  return RoleData(m_items[index.row()], role == Qt::DisplayRole ? LabelRole : role);
}

QHash<int, QByteArray> CDirectoryModel::roleNames() const
{
  return {
      {LabelRole, "label"},
      {Label2Role, "label2"},
      {PathRole, "path"},
      {IsFolderRole, "isFolder"},
      {MediaTypeRole, "mediaType"},
      {ArtRole, "art"},
      {TitleRole, "title"},
      {YearRole, "year"},
      {RatingRole, "rating"},
      {PlotRole, "plot"},
      {DurationRole, "duration"},
      {PlayCountRole, "playCount"},
      {ResumePercentRole, "resumePercent"},
      {SeasonRole, "season"},
      {EpisodeRole, "episode"},
      {ShowTitleRole, "showTitle"},
  };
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
  if (!m_items.empty())
  {
    beginResetModel();
    m_items.clear();
    endResetModel();
    Q_EMIT countChanged();
  }
  Open();
  UpdateStatus();
}

void CDirectoryModel::Open()
{
  IBackend* backend = Backend();
  m_error = false;
  if (m_handle >= 0 || !m_active || m_spec.path.empty() || !backend)
  {
    UpdateStatus();
    return;
  }
  m_handle = backend->OpenList(m_windowId, m_spec);
  m_state = ListState{};
  if (m_handle < 0)
  {
    m_error = true;
    UpdateStatus();
    return;
  }
  HostContext()->registry.Add(this, nullptr, false);
  // A backend that has the items at hand shows them in the first frame.
  Poll(*backend);
}

void CDirectoryModel::Close()
{
  if (m_handle < 0)
    return;
  if (SHostContext* context = HostContext())
  {
    context->registry.Remove(this);
    if (context->backend)
      context->backend->CloseList(m_handle);
  }
  m_handle = -1;
  if (m_state.updating)
  {
    m_state.updating = false;
    Q_EMIT updatingChanged();
  }
}

void CDirectoryModel::Poll(IBackend& backend)
{
  const ListState state = backend.GetListState(m_handle);
  const bool fetch = state.generation != 0 && state.generation != m_state.generation;
  const bool updatingChange = state.updating != m_state.updating;
  m_state = state;
  if (fetch)
  {
    std::vector<ListItem> items = backend.GetListItems(m_handle);
    m_loaded = true;
    Apply(std::move(items));
  }
  if (updatingChange)
    Q_EMIT updatingChanged();
  UpdateStatus();
}

void CDirectoryModel::Apply(std::vector<ListItem>&& next)
{
  const int oldCount = count();
  std::vector<std::string> cur = Keys(m_items);
  const std::vector<std::string> want = Keys(next);
  const std::unordered_set<std::string> wanted(want.begin(), want.end());

  // Removals, last first, a run at a time.
  for (int i = static_cast<int>(cur.size()) - 1; i >= 0;)
  {
    if (wanted.contains(cur[i]))
    {
      --i;
      continue;
    }
    const int last = i;
    while (i >= 0 && !wanted.contains(cur[i]))
      --i;
    beginRemoveRows({}, i + 1, last);
    m_items.erase(m_items.begin() + i + 1, m_items.begin() + last + 1);
    cur.erase(cur.begin() + i + 1, cur.begin() + last + 1);
    endRemoveRows();
  }

  // What is left is in the new list: move it into place and insert the rest around it.
  const std::unordered_set<std::string> kept(cur.begin(), cur.end());
  for (size_t i = 0; i < want.size(); ++i)
  {
    if (i < cur.size() && cur[i] == want[i])
      continue;
    const int row = static_cast<int>(i);
    if (kept.contains(want[i]))
    {
      const int from =
          static_cast<int>(std::find(cur.begin() + row, cur.end(), want[i]) - cur.begin());
      beginMoveRows({}, from, from, {}, row);
      std::rotate(m_items.begin() + row, m_items.begin() + from, m_items.begin() + from + 1);
      std::rotate(cur.begin() + row, cur.begin() + from, cur.begin() + from + 1);
      endMoveRows();
      continue;
    }
    size_t end = i;
    while (end < want.size() && !kept.contains(want[end]))
      ++end;
    beginInsertRows({}, row, static_cast<int>(end) - 1);
    m_items.insert(m_items.begin() + row, next.begin() + row,
                   next.begin() + static_cast<int>(end));
    cur.insert(cur.begin() + row, want.begin() + row, want.begin() + static_cast<int>(end));
    endInsertRows();
    i = end - 1;
  }

  // Rows whose data changed, a run at a time.
  for (size_t i = 0; i < m_items.size();)
  {
    if (m_items[i] == next[i])
    {
      ++i;
      continue;
    }
    const size_t first = i;
    for (; i < m_items.size() && !(m_items[i] == next[i]); ++i)
      m_items[i] = std::move(next[i]);
    Q_EMIT dataChanged(index(static_cast<int>(first)), index(static_cast<int>(i) - 1));
  }

  if (count() != oldCount)
    Q_EMIT countChanged();
}

void CDirectoryModel::UpdateStatus()
{
  Status status = Null;
  if (m_error)
    status = Error;
  else if (m_loaded)
    status = Ready;
  else if (m_handle >= 0)
    status = Loading;
  if (status == m_status)
    return;
  m_status = status;
  Q_EMIT statusChanged();
}

QString CDirectoryModel::info(int row, const QString& label)
{
  IBackend* backend = Backend();
  if (!backend || m_handle < 0 || row < 0 || row >= count())
    return {};
  return QString::fromStdString(backend->GetListItemLabel(m_handle, row, label.toStdString()));
}

bool CDirectoryModel::Act(int row, ItemAction action)
{
  IBackend* backend = Backend();
  if (!backend || m_handle < 0 || row < 0 || row >= count())
    return false;
  return backend->DoListItemAction(m_handle, row, action);
}

QVariantMap CDirectoryModel::get(int row) const
{
  QVariantMap map;
  if (row < 0 || row >= count())
    return map;
  const QHash<int, QByteArray> roles = roleNames();
  for (auto it = roles.constBegin(); it != roles.constEnd(); ++it)
    map.insert(QString::fromLatin1(it.value()), RoleData(m_items[row], it.key()));
  return map;
}

int CDirectoryModel::indexOf(const QString& path) const
{
  const std::string p = path.toStdString();
  for (size_t i = 0; i < m_items.size(); ++i)
  {
    if (m_items[i].path == p)
      return static_cast<int>(i);
  }
  return -1;
}

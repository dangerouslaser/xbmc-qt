/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiTv.h"

#include "QtUiContext.h"
#include "QtUiState.h"

#include <algorithm>
#include <utility>

#include <QtCore/QVariantMap>

namespace KODI::QTUI
{
namespace
{

IBackend* Backend()
{
  SHostContext* context = HostContext();
  return context ? context->backend : nullptr;
}

// Between rendezvous the call is made at the next one, the Qt thread not waiting for it.
template<typename F>
void Send(F&& work)
{
  IBackend* backend = Backend();
  if (!backend)
    return;
  if (!backend->Later([backend, work] { work(*backend); }))
    work(*backend);
}

QVariantMap ProgrammeMap(const TvProgramme& programme)
{
  return {{QStringLiteral("id"), programme.id},
          {QStringLiteral("start"), static_cast<double>(programme.start)},
          {QStringLiteral("end"), static_cast<double>(programme.end)},
          {QStringLiteral("title"), QString::fromStdString(programme.title)},
          {QStringLiteral("episode"), QString::fromStdString(programme.episode)},
          {QStringLiteral("plot"), QString::fromStdString(programme.plot)},
          {QStringLiteral("genre"), QString::fromStdString(programme.genre)},
          {QStringLiteral("playable"), programme.playable},
          {QStringLiteral("timer"), programme.timer}};
}

bool SameChannels(const std::vector<TvChannel>& a, const std::vector<TvChannel>& b)
{
  return std::ranges::equal(a, b, [](const TvChannel& x, const TvChannel& y)
                            { return x.key == y.key; });
}

} // namespace

CTvModel::CTvModel(QObject* parent) : QAbstractListModel(parent)
{
}

CTvModel::~CTvModel()
{
  if (m_handle < 0)
    return;
  if (CStateHub* hub = CStateHub::Instance())
    hub->RemoveTv(m_handle);
  Send([handle = m_handle](IBackend& backend) { backend.CloseTv(handle); });
}

void CTvModel::componentComplete()
{
  IBackend* backend = Backend();
  m_handle = backend ? backend->OpenTv(m_radio) : -1;
  if (CStateHub* hub = CStateHub::Instance(); hub && m_handle >= 0)
    hub->AddTv(m_handle, this);
}

int CTvModel::rowCount(const QModelIndex& parent) const
{
  return parent.isValid() ? 0 : count();
}

QVariant CTvModel::data(const QModelIndex& index, int role) const
{
  if (!index.isValid() || index.row() >= count())
    return {};
  const TvChannel& channel = m_state.channels[index.row()];
  switch (role)
  {
    case NumberRole:
      return QString::fromStdString(channel.number);
    case NameRole:
      return QString::fromStdString(channel.name);
    case IconRole:
      return QString::fromStdString(channel.icon);
    case ArchiveRole:
      return channel.archive;
    case RecordingRole:
      return channel.recording;
    case ProgrammesRole:
      return programmesOf(index.row());
    case GuideRole:
    {
      const auto it = m_guideCounts.find(channel.key);
      return it != m_guideCounts.end() ? it->second : 0;
    }
    default:
      return {};
  }
}

QHash<int, QByteArray> CTvModel::roleNames() const
{
  return {{NumberRole, "number"},       {NameRole, "name"},
          {IconRole, "icon"},           {ArchiveRole, "archive"},
          {RecordingRole, "recording"}, {ProgrammesRole, "programmes"},
          {GuideRole, "guide"}};
}

void CTvModel::setRadio(bool radio)
{
  if (m_radio == radio)
    return;
  m_radio = radio;
  Q_EMIT radioChanged();
}

QVariantList CTvModel::groups() const
{
  QVariantList list;
  for (const TvGroup& group : m_state.groups)
    list.append(QVariantMap{{QStringLiteral("id"), group.id},
                            {QStringLiteral("name"), QString::fromStdString(group.name)},
                            {QStringLiteral("count"), group.count}});
  return list;
}

void CTvModel::setGroup(int group)
{
  if (m_handle < 0 || group == m_state.group)
    return;
  Send([handle = m_handle, group](IBackend& backend) { backend.SetTvGroup(handle, group); });
}

QString CTvModel::groupName() const
{
  const auto it = std::ranges::find(m_state.groups, m_state.group, &TvGroup::id);
  return it != m_state.groups.end() ? QString::fromStdString(it->name) : QString();
}

void CTvModel::want(int first, int last, double from, double to)
{
  if (m_handle < 0)
    return;
  first = std::max(first, 0);
  last = std::min(last, count() - 1);
  std::vector<int64_t> channels;
  for (int row = first; row <= last; ++row)
    channels.push_back(m_state.channels[row].key);
  Send([handle = m_handle, channels = std::move(channels), from = static_cast<int64_t>(from),
        to = static_cast<int64_t>(to)](IBackend& backend)
       { backend.WantTvGuide(handle, channels, from, to); });
}

void CTvModel::act(int row, int programme, const QString& action)
{
  if (m_handle < 0 || row < 0 || row >= count())
    return;
  TvAction kind;
  if (action == QLatin1String("select"))
    kind = TvAction::Select;
  else if (action == QLatin1String("switch"))
    kind = TvAction::Switch;
  else if (action == QLatin1String("info"))
    kind = TvAction::Info;
  else if (action == QLatin1String("menu"))
    kind = TvAction::ContextMenu;
  else
    return;
  Send([handle = m_handle, channel = m_state.channels[row].key,
        programme = static_cast<unsigned int>(programme), kind](IBackend& backend)
       { backend.ActOnTv(handle, channel, programme, kind); });
}

int CTvModel::indexOfNumber(const QString& number) const
{
  const std::string wanted = number.toStdString();
  const auto it = std::ranges::find(m_state.channels, wanted, &TvChannel::number);
  return it != m_state.channels.end() ? static_cast<int>(it - m_state.channels.begin()) : -1;
}

QVariantList CTvModel::programmesOf(int row) const
{
  QVariantList list;
  if (row < 0 || row >= count())
    return list;
  if (const auto it = m_programmes.find(m_state.channels[row].key); it != m_programmes.end())
  {
    list.reserve(static_cast<qsizetype>(it->second.size()));
    for (const TvProgramme& programme : it->second)
      list.append(ProgrammeMap(programme));
  }
  return list;
}

int CTvModel::RowOf(int64_t key) const
{
  const auto it = std::ranges::find(m_state.channels, key, &TvChannel::key);
  return it != m_state.channels.end() ? static_cast<int>(it - m_state.channels.begin()) : -1;
}

void CTvModel::Apply(const TvState& state)
{
  const bool groups = state.groups != m_state.groups;
  const bool group = state.group != m_state.group;
  const bool countChanged = state.channels.size() != m_state.channels.size();
  const bool reset = group || !SameChannels(state.channels, m_state.channels);
  if (reset)
  {
    beginResetModel();
    m_state = state;
    endResetModel();
  }
  else
  {
    std::vector<TvChannel> old = std::exchange(m_state.channels, state.channels);
    m_state.groups = state.groups;
    m_state.playing = state.playing;
    for (size_t row = 0; row < old.size(); ++row)
    {
      if (old[row] == m_state.channels[row])
        continue;
      const QModelIndex at = index(static_cast<int>(row));
      Q_EMIT dataChanged(at, at, {NumberRole, NameRole, IconRole, ArchiveRole, RecordingRole});
    }
  }
  m_state.playing = state.playing;

  const int playing = state.playing ? RowOf(state.playing) : -1;
  const bool playingChanged = std::exchange(m_playing, playing) != playing;
  const bool readyChanged = !std::exchange(m_ready, true);

  if (groups)
    Q_EMIT groupsChanged();
  if (group)
    Q_EMIT groupChanged();
  if (countChanged)
    Q_EMIT this->countChanged();
  if (playingChanged)
    Q_EMIT this->playingChanged();
  if (readyChanged)
    Q_EMIT this->readyChanged();
  if (reset)
    Q_EMIT channelsReset();
}

void CTvModel::ApplyGuide(const TvGuide& guide)
{
  std::vector<TvProgramme>& programmes = m_programmes[guide.channel];
  if (programmes == guide.programmes)
    return;
  programmes = guide.programmes;
  ++m_guideCounts[guide.channel];
  if (const int row = RowOf(guide.channel); row >= 0)
  {
    const QModelIndex at = index(row);
    Q_EMIT dataChanged(at, at, {ProgrammesRole, GuideRole});
  }
}

} // namespace KODI::QTUI

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiItem.h"

#include "QtUiState.h"

#include <utility>

#include <QtCore/QMetaProperty>
#include <QtCore/QVariantList>

using namespace KODI::QTUI;

namespace
{

QVariant ToVariant(const std::string& value)
{
  return QString::fromStdString(value);
}

QVariant ToVariant(bool value)
{
  return value;
}

QVariant ToVariant(int value)
{
  return value;
}

QVariant ToVariant(float value)
{
  return value;
}

QVariant ToVariant(int64_t value)
{
  // a JavaScript number holds ms since the epoch exactly
  return static_cast<double>(value);
}

QVariantMap StreamMap(const StreamInfo& stream)
{
  return {
      {"codec", QString::fromStdString(stream.codec)},
      {"language", QString::fromStdString(stream.language)},
      {"channels", stream.channels},
      {"width", stream.width},
      {"height", stream.height},
      {"aspect", stream.aspect},
      {"hdrType", QString::fromStdString(stream.hdrType)},
  };
}

QVariantList StreamList(const std::vector<StreamInfo>& streams)
{
  QVariantList list;
  for (const StreamInfo& stream : streams)
    list.append(StreamMap(stream));
  return list;
}

const QVariantHash NO_DETAILS{
    {"detailsLoaded", false},
    {"cast", QVariantList()},
    {"streams",
     QVariantMap{{"video", QVariantList()}, {"audio", QVariantList()}, {"subtitles", QVariantList()}}},
    {"versions", QStringList()},
};

} // namespace

const QList<QByteArray>& KODI::QTUI::RowFieldNames()
{
#define QTUI_FIELD_NAME(name, type, init) QByteArrayLiteral(#name),
  static const QList<QByteArray> names{QTUI_ROW_FIELDS(QTUI_FIELD_NAME)};
#undef QTUI_FIELD_NAME
  return names;
}

QVariant KODI::QTUI::RowField(const ItemRow& row, int field)
{
  int i = 0;
#define QTUI_FIELD_VALUE(name, type, init) \
  if (field == i++) \
    return ToVariant(row.name);
  QTUI_ROW_FIELDS(QTUI_FIELD_VALUE)
#undef QTUI_FIELD_VALUE
  return {};
}

QVariantMap KODI::QTUI::ArtMap(const ItemArt& art)
{
  QVariantMap map;
  for (const auto& [type, url] : art)
    map.insert(QString::fromStdString(type), QString::fromStdString(url));
  return map;
}

CMediaItem::CMediaItem(QObject* parent) : QQmlPropertyMap(this, parent)
{
  const ItemData empty;
#define QTUI_FIELD_INSERT(name, type, init) insert(QStringLiteral(#name), ToVariant(empty.name));
  QTUI_ROW_FIELDS(QTUI_FIELD_INSERT)
  QTUI_DETAIL_FIELDS(QTUI_FIELD_INSERT)
#undef QTUI_FIELD_INSERT
  insert(QStringLiteral("key"), QString());
  insert(QStringLiteral("art"), QVariantMap());
  insert(NO_DETAILS);
  freeze();
}

QVariant CMediaItem::updateValue(const QString& key, const QVariant& input)
{
  // read-only for QML
  return value(key);
}

void CMediaItem::Update(const QVariantHash& values)
{
  // Everything is stored before anything notifies: bindings see the whole item.
  QList<QByteArray> changed;
  for (auto it = values.begin(); it != values.end(); ++it)
  {
    QVariant& value = (*this)[it.key()];
    if (value == it.value())
      continue;
    value = it.value();
    changed.append(it.key().toUtf8());
  }
  const QMetaObject* meta = metaObject();
  for (const QByteArray& name : changed)
  {
    const QMetaMethod signal = meta->property(meta->indexOfProperty(name)).notifySignal();
    QMetaObject::activate(this, meta, signal.methodIndex() - meta->methodOffset(), nullptr);
  }
}

void CMediaItem::Set(const ItemData& item)
{
  if (item == m_item)
    return;
  const ItemData old = std::exchange(m_item, item);
  QVariantHash values;
  if (old.key != m_item.key)
  {
    m_detailsAsked = false;
    if (CStateHub* hub = CStateHub::Instance())
      hub->CancelDetails(this);
    values = NO_DETAILS;
    values.insert(QStringLiteral("key"), QString::fromStdString(m_item.key));
  }
#define QTUI_FIELD_PUT(name, type, init) \
  if (old.name != m_item.name) \
    values.insert(QStringLiteral(#name), ToVariant(m_item.name));
  QTUI_ROW_FIELDS(QTUI_FIELD_PUT)
  QTUI_DETAIL_FIELDS(QTUI_FIELD_PUT)
#undef QTUI_FIELD_PUT
  if (old.art != m_item.art)
    values.insert(QStringLiteral("art"), ArtMap(m_item.art));
  Update(values);
}

void CMediaItem::loadDetails()
{
  if (m_detailsAsked || m_item.dbId < 0 || m_item.mediaType.empty())
    return;
  CStateHub* hub = CStateHub::Instance();
  if (!hub)
    return;
  m_detailsAsked = hub->RequestDetails(this, m_item.mediaType, m_item.dbId);
}

void CMediaItem::ApplyDetails(const ItemDetails& details)
{
  QVariantList cast;
  for (const CastMember& member : details.cast)
    cast.append(QVariantMap{{"name", QString::fromStdString(member.name)},
                            {"role", QString::fromStdString(member.role)},
                            {"thumb", QString::fromStdString(member.thumb)}});
  QStringList versions;
  for (const std::string& version : details.versions)
    versions.append(QString::fromStdString(version));
  Update({{QStringLiteral("cast"), cast},
          {QStringLiteral("streams"), QVariantMap{{"video", StreamList(details.video)},
                                                  {"audio", StreamList(details.audio)},
                                                  {"subtitles", StreamList(details.subtitles)}}},
          {QStringLiteral("versions"), versions},
          {QStringLiteral("detailsLoaded"), true}});
}

QString CMediaItem::info(const QString& label) const
{
  return m_info ? QString::fromStdString(m_info(label.toStdString())) : QString();
}

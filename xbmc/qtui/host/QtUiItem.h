/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "QtUiBackend.h"

#include <functional>
#include <string>

#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QVariant>
#include <QtQml/QQmlPropertyMap>

namespace KODI::QTUI
{

//! The row fields' names, in the order of QTUI_ROW_FIELDS.
const QList<QByteArray>& RowFieldNames();
//! A row field by its position in QTUI_ROW_FIELDS.
QVariant RowField(const ItemRow& row, int field);
QVariantMap ArtMap(const ItemArt& art);

/*!
 * \brief QML type MediaItem: an item with every field of the field table, each a
 * read-only property that notifies on its own, and its key and art.
 *
 * loadDetails() reads what the fields do not have (cast, streams, versions) off the
 * frame path; they arrive as cast, streams and versions, and detailsLoaded turns true.
 */
class CMediaItem : public QQmlPropertyMap
{
  Q_OBJECT

public:
  explicit CMediaItem(QObject* parent = nullptr);

  //! Takes the item's fields; a different key drops the details.
  void Set(const ItemData& item);
  const ItemData& Item() const { return m_item; }
  void ApplyDetails(const ItemDetails& details);

  //! What info() evaluates labels with; without it, info() gives nothing.
  void SetInfoSource(std::function<std::string(const std::string&)> source)
  {
    m_info = std::move(source);
  }

  Q_INVOKABLE void loadDetails();
  //! Any info label of the item, e.g. "ListItem.Studio".
  Q_INVOKABLE QString info(const QString& label) const;

protected:
  QVariant updateValue(const QString& key, const QVariant& input) override;

private:
  void Update(const QVariantHash& values);

  ItemData m_item;
  std::function<std::string(const std::string&)> m_info;
  bool m_detailsAsked{false};
};

} // namespace KODI::QTUI

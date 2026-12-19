/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <memory>
#include <string>
#include <vector>

#include <QtCore/QMetaProperty>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>

namespace KODI::QTUI
{

class CStateHub;

/*!
 * \brief A Kodi condition or info label evaluated from the state model instead of polled.
 *
 * Covers expressions made only of values the state model follows: Skin.HasSetting,
 * Library.HasContent, System.HasAddon, Window.IsActive, Player.HasVideo and the like, combined
 * with !, +, | and [ ]. The result changes when one of their notify signals is emitted.
 */
class CStateCondition
{
public:
  //! \return null if the expression uses anything the state model does not follow
  static std::unique_ptr<CStateCondition> CompileBool(const QString& expression, CStateHub& hub);
  //! A label that is exactly one $INFO[...] of a followed value. \return null otherwise
  static std::unique_ptr<CStateCondition> CompileLabel(const QString& label, CStateHub& hub);

  ~CStateCondition();

  bool Bool() const;
  QString Label() const;

  //! Call \p receiver's slot \p method when a value the result depends on changes.
  void Connect(QObject* receiver, const QMetaMethod& method);

  struct SNode;

private:
  CStateCondition() = default;

  std::unique_ptr<SNode> m_root;
  std::vector<QMetaObject::Connection> m_connections;
};

} // namespace KODI::QTUI

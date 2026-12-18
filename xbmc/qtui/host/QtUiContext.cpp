/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiContext.h"

#include <algorithm>

#include <QtCore/QDir>
#include <QtGui/QFontDatabase>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlEngine>

using namespace KODI::QTUI;

namespace
{
SHostContext* g_context = nullptr;
}

void CPollRegistry::Add(IPollable* object)
{
  if (object->m_pollIndex >= 0)
    return;
  object->m_pollIndex = static_cast<int>(m_objects.size());
  m_objects.push_back(object);
}

void CPollRegistry::Remove(IPollable* object)
{
  if (object->m_pollIndex < 0)
    return;
  m_objects[object->m_pollIndex] = nullptr;
  object->m_pollIndex = -1;
  ++m_holes;
}

void CPollRegistry::PollAll(IBackend& backend)
{
  for (size_t i = 0; i < m_objects.size(); ++i)
  {
    if (IPollable* object = m_objects[i])
      object->Poll(backend);
  }

  if (m_holes == 0)
    return;
  auto end = std::remove(m_objects.begin(), m_objects.end(), nullptr);
  m_objects.erase(end, m_objects.end());
  for (size_t i = 0; i < m_objects.size(); ++i)
    m_objects[i]->m_pollIndex = static_cast<int>(i);
  m_holes = 0;
}

SHostContext* KODI::QTUI::HostContext()
{
  return g_context;
}

void KODI::QTUI::SetHostContext(SHostContext* context)
{
  g_context = context;
}

int KODI::QTUI::WindowIdOf(const QObject* object)
{
  const QQmlContext* context = qmlContext(object);
  return context ? context->contextProperty(QStringLiteral("kodiWindowId")).toInt() : 0;
}

QString KODI::QTUI::LoadSkinFont(SHostContext& context, const QString& fileName)
{
  if (context.skinDir.isEmpty())
    return {};
  const QString path = QDir(context.skinDir).filePath(QStringLiteral("fonts/") + fileName);
  auto it = context.fontFamilies.constFind(path);
  if (it != context.fontFamilies.constEnd())
    return *it;

  QString family;
  const QStringList families =
      QFontDatabase::applicationFontFamilies(QFontDatabase::addApplicationFont(path));
  if (!families.isEmpty())
    family = families.first();
  context.fontFamilies.insert(path, family);
  return family;
}

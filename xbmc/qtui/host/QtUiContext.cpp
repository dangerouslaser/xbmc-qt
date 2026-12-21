/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiContext.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <map>
#include <string>
#include <typeinfo>

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QUrl>
#include <QtGui/QFontDatabase>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQml/private/qv4engine_p.h>

using namespace KODI::QTUI;

namespace
{
SHostContext* g_context = nullptr;
}

namespace
{
// Rounds of showing nested items before the rest waits for the next frame.
constexpr int MAX_SHOW_PASSES = 8;

// Whether objects can affect the scene; objects of one item are mostly registered together.
class CVisibility
{
public:
  bool CanAffectScene(const QQuickItem* anchor, bool drivesVisibility)
  {
    if (!anchor)
      return true;
    if (anchor != m_anchor)
    {
      m_anchor = anchor;
      const QQuickItem* parent = anchor->parentItem();
      m_parentVisible = parent && parent->isVisible();
      m_visible = m_parentVisible && anchor->isVisible();
      // the host shows and hides a window's root, not what is polled in it
      m_root = anchor->window() && parent == anchor->window()->contentItem();
    }
    return drivesVisibility && !m_root ? m_parentVisible : m_visible;
  }
  //! A poll may have shown or hidden the item.
  void Forget() { m_anchor = nullptr; }

private:
  const QQuickItem* m_anchor{nullptr};
  bool m_parentVisible{false};
  bool m_visible{false};
  bool m_root{false};
};

// QTUI_POLL_STATS=1: the cost of polling by type, on stderr every STATS_FRAMES frames;
// 2: totals only, without the clock reads per object.
struct SPollStats
{
  static constexpr int STATS_FRAMES = 600;
  struct SType
  {
    int64_t polls{0};
    std::chrono::steady_clock::duration time{};
  };
#ifdef HAVE_DEBUG_TOOLS
  bool enabled{qEnvironmentVariableIntValue("QTUI_POLL_STATS") != 0};
  bool byType{qEnvironmentVariableIntValue("QTUI_POLL_STATS") == 1};
#else
  static constexpr bool enabled{false};
  static constexpr bool byType{false};
#endif
  int frames{0};
  int64_t objects{0};
  int64_t polled{0};
  int64_t skipped{0};
  int64_t passes{0};
  int64_t changes{0};
  std::chrono::steady_clock::duration total{};
  std::vector<std::pair<const std::type_info*, SType>> types;
  std::chrono::steady_clock::duration events{};

  SType& TypeOf(const IPollable& object)
  {
    const std::type_info* info = &typeid(object);
    for (auto& [type, entry] : types)
      if (type == info)
        return entry;
    return types.emplace_back(info, SType{}).second;
  }

  void Report()
  {
#ifdef HAVE_DEBUG_TOOLS
    using Ms = std::chrono::duration<double, std::milli>;
    std::fprintf(stderr,
                 "QtUi poll: frames=%d objects/frame=%.0f polled/frame=%.2f skipped/frame=%.0f "
                 "passes=%lld changes=%lld ms/frame=%.4f events ms/frame=%.4f\n",
                 frames, double(objects) / frames, double(polled) / frames,
                 double(skipped) / frames,
                 static_cast<long long>(passes), static_cast<long long>(changes),
                 Ms(total).count() / frames, Ms(events).count() / frames);
    for (const auto& [info, type] : types)
      std::fprintf(stderr, "QtUi poll:   %-60s polls/frame=%.0f ms/frame=%.4f\n", info->name(),
                   double(type.polls) / frames, Ms(type.time).count() / frames);
#endif
    *this = SPollStats{};
  }
};

SPollStats& Stats()
{
  static SPollStats stats;
  return stats;
}

} // namespace

void KODI::QTUI::RecordEventTime(std::chrono::steady_clock::duration time)
{
  Stats().events += time;
}

#ifdef HAVE_DEBUG_TOOLS
bool KODI::QTUI::PollStatsEnabled()
{
  return Stats().enabled;
}
#endif

void CPollRegistry::Add(IPollable* object,
                        const QQuickItem* anchor,
                        bool drivesVisibility,
                        int intervalMs)
{
  if (object->m_pollIndex >= 0)
    return;
  object->m_pollIndex = static_cast<int>(m_objects.size());
  const int64_t due = m_now + intervalMs;
  m_objects.push_back({object, anchor, drivesVisibility, intervalMs, due, false});
  if (intervalMs <= 0)
    ++m_everyFrame;
  else
    m_nextDue = std::min(m_nextDue, due);
}

void CPollRegistry::Remove(IPollable* object)
{
  if (object->m_pollIndex < 0)
    return;
  SEntry& entry = m_objects[object->m_pollIndex];
  if (entry.interval <= 0)
    --m_everyFrame;
  SetStale(entry, false);
  entry.object = nullptr;
  object->m_pollIndex = -1;
  ++m_holes;
}

void CPollRegistry::PollEntry(const SEntry& entry, IBackend& backend)
{
  SPollStats& stats = Stats();
  if (!stats.byType)
  {
    entry.object->Poll(backend);
    return;
  }
  const auto start = std::chrono::steady_clock::now();
  entry.object->Poll(backend);
  SPollStats::SType& type = stats.TypeOf(*entry.object);
  type.time += std::chrono::steady_clock::now() - start;
  ++type.polls;
}

void CPollRegistry::SetStale(SEntry& entry, bool stale)
{
  if (entry.stale == stale)
    return;
  entry.stale = stale;
  if (stale)
    ++m_stale;
  else
    --m_stale;
}

void CPollRegistry::PollShown(IBackend& backend)
{
  CVisibility visibility;
  auto kept = m_skipped.begin();
  for (const size_t i : m_skipped)
  {
    const SEntry entry = m_objects[i];
    if (!entry.object)
      continue;
    ++Stats().polled;
    if (visibility.CanAffectScene(entry.anchor, entry.drivesVisibility || entry.interval > 0))
    {
      SetStale(m_objects[i], false);
      const uint64_t changes = m_changes;
      PollEntry(entry, backend);
      if (m_changes != changes)
        visibility.Forget();
    }
    else
      *kept++ = i;
  }
  m_skipped.erase(kept, m_skipped.end());
}

void CPollRegistry::PollAll(IBackend& backend, int64_t nowMs, uint64_t stateRevision)
{
  m_now = nowMs;
  SPollStats& stats = Stats();
  const auto start = stats.enabled ? std::chrono::steady_clock::now()
                                   : std::chrono::steady_clock::time_point{};
  const uint64_t before = m_changes;
  const bool revised = stateRevision != m_revision;
  m_revision = stateRevision;

  m_skipped.clear();
  // nothing to ask this frame
  if (m_everyFrame == 0 && m_stale == 0 && !revised && nowMs < m_nextDue)
  {
    if (stats.enabled)
    {
      stats.total += std::chrono::steady_clock::now() - start;
      stats.objects += static_cast<int64_t>(Size());
      if (++stats.frames >= SPollStats::STATS_FRAMES)
        stats.Report();
    }
    Compact();
    return;
  }

  int64_t nextDue = INT64_MAX;
  CVisibility visibility;
  // polls may add objects, which then are polled too
  for (size_t i = 0; i < m_objects.size(); ++i)
  {
    if (!m_objects[i].object)
      continue;
    if (m_objects[i].interval > 0)
    {
      if (revised || nowMs >= m_objects[i].due || m_objects[i].stale)
      {
        m_objects[i].due = nowMs + m_objects[i].interval;
        const SEntry entry = m_objects[i];
        if (visibility.CanAffectScene(entry.anchor, true))
        {
          SetStale(m_objects[i], false);
          const uint64_t changes = m_changes;
          ++stats.polled;
          PollEntry(entry, backend);
          if (m_changes != changes)
            visibility.Forget();
        }
        else
        {
          SetStale(m_objects[i], true);
          m_skipped.push_back(i);
        }
      }
      if (m_objects[i].object)
        nextDue = std::min(nextDue, m_objects[i].due);
      continue;
    }
    const SEntry entry = m_objects[i];
    if (visibility.CanAffectScene(entry.anchor, entry.drivesVisibility))
    {
      const uint64_t changes = m_changes;
      ++stats.polled;
      PollEntry(entry, backend);
      if (m_changes != changes)
        visibility.Forget();
    }
    else
      m_skipped.push_back(i);
  }
  m_nextDue = nextDue;

  int passes = 0;
  for (uint64_t seen = before; m_changes != seen && passes < MAX_SHOW_PASSES; ++passes)
  {
    seen = m_changes;
    PollShown(backend);
    QCoreApplication::sendPostedEvents();
  }

  if (stats.enabled)
  {
    stats.total += std::chrono::steady_clock::now() - start;
    stats.objects += static_cast<int64_t>(Size());
    stats.skipped += static_cast<int64_t>(m_skipped.size());
    stats.passes += passes;
    stats.changes += static_cast<int64_t>(m_changes - before);
    if (++stats.frames >= SPollStats::STATS_FRAMES)
      stats.Report();
  }

  Compact();
}

void CPollRegistry::PollStale(IBackend& backend)
{
  CVisibility visibility;
  // polls may add objects, which are polled as they are made
  for (size_t i = 0; m_stale > 0 && i < m_objects.size(); ++i)
  {
    const SEntry entry = m_objects[i];
    if (!entry.object || !entry.stale || !visibility.CanAffectScene(entry.anchor, true))
      continue;
    SetStale(m_objects[i], false);
    m_objects[i].due = m_now + entry.interval;
    const uint64_t changes = m_changes;
    ++Stats().polled;
    PollEntry(entry, backend);
    if (m_changes != changes)
      visibility.Forget();
  }
}

void CPollRegistry::Compact()
{
  if (m_holes == 0)
    return;
  std::erase_if(m_objects, [](const SEntry& entry) { return entry.object == nullptr; });
  for (size_t i = 0; i < m_objects.size(); ++i)
    m_objects[i].object->m_pollIndex = static_cast<int>(i);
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

#ifdef HAVE_DEBUG_TOOLS
bool KODI::QTUI::UnscheduledTraceEnabled()
{
  static const bool enabled = qEnvironmentVariableIntValue("QTUI_UNSCHEDULED_TRACE") != 0;
  return enabled;
}

void KODI::QTUI::TraceUnscheduled(const char* name, const std::string& detail)
{
  std::string stack;
  if (g_context && g_context->engine)
  {
    for (const QV4::StackFrame& frame : g_context->engine->handle()->stackTrace(6))
      stack += " < " + frame.function.toStdString() + "@" +
               QUrl(frame.source).fileName().toStdString() + ":" + std::to_string(frame.line);
  }
  std::fprintf(stderr, "QtUi unscheduled: %s(%s)%s\n", name, detail.c_str(),
               stack.empty() ? " (no QML on the stack)" : stack.c_str());
}
#endif

int KODI::QTUI::WindowIdOf(const QObject* object)
{
  const QQmlContext* context = qmlContext(object);
  return context ? context->contextProperty(QStringLiteral("kodiWindowId")).toInt() : 0;
}

bool KODI::QTUI::IsNativeObject(const QObject* object)
{
  const QQmlContext* context = qmlContext(object);
  return context && context->contextProperty(QStringLiteral("kodiNative")).toBool();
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

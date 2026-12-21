/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#include <QtCore/QHash>
#include <QtCore/QString>

class QJSEngine;
class QObject;
class QQuickItem;

namespace KODI::QTUI
{

class IBackend;
class CTextureCache;

//! An object that follows application state and is asked for it once per frame.
class IPollable
{
public:
  virtual void Poll(IBackend& backend) = 0;

protected:
  ~IPollable() = default;

private:
  friend class CPollRegistry;
  int m_pollIndex{-1};
};

class CPollRegistry
{
public:
  /*!
   * \brief Poll \p object while it can affect what is seen.
   *
   * \param anchor the nearest item the object belongs to, or null for always. Nothing inside a
   * hidden item can be seen, so the object is polled while the anchor's parent is visible and
   * either the anchor is visible too or \p drivesVisibility: the anchor's own visibility may
   * depend on such an object, unless the anchor is a window's root, which the host shows and
   * hides. A destroyed anchor takes the object with it.
   */
  void Add(IPollable* object, const QQuickItem* anchor, bool drivesVisibility)
  {
    Add(object, anchor, drivesVisibility, 0);
  }
  /*!
   * \brief Poll \p object every \p intervalMs and in the frame the state model changed; 0 for
   * every frame, as Add() above.
   *
   * It is polled while it could affect what is seen if it drove its anchor's visibility. One due
   * while it could not is polled as soon as it can, before a frame shows it.
   */
  void Add(IPollable* object, const QQuickItem* anchor, bool drivesVisibility, int intervalMs);
  void Remove(IPollable* object);
  //! An object's outputs changed, by a poll or otherwise.
  void NoteChange() { ++m_changes; }
  /*!
   * \brief Poll every object that can affect what is seen.
   *
   * Until nothing changes, objects that the changes made visible are polled and the events the
   * changes posted (Qt.callLater()) are delivered, so that the scene is complete when it is
   * synchronized. Objects added or removed by change notifications are handled.
   */
  void PollAll(IBackend& backend, int64_t nowMs, uint64_t stateRevision = 0);
  //! Poll the objects at an interval that were due while hidden and can now be seen: the host
  //! calls it as it shows a window, which may be drawn before the next PollAll().
  void PollStale(IBackend& backend);
  size_t Size() const { return m_objects.size() - m_holes; }
  //! The time of the frame being polled, in ms.
  int64_t Now() const { return m_now; }

private:
  struct SEntry
  {
    IPollable* object;
    const QQuickItem* anchor;
    bool drivesVisibility;
    int interval;
    int64_t due;
    bool stale; //!< at an interval, due while it could not be seen
  };

  void PollEntry(const SEntry& entry, IBackend& backend);
  void SetStale(SEntry& entry, bool stale);
  void PollShown(IBackend& backend);
  void Compact();

  std::vector<SEntry> m_objects;
  std::vector<size_t> m_skipped; //!< indices of the objects the current PollAll() left out
  size_t m_holes{0};
  uint64_t m_changes{0};
  int64_t m_now{0};
  size_t m_everyFrame{0}; //!< objects polled every frame
  int64_t m_nextDue{0}; //!< the earliest time an object polled at an interval is due
  size_t m_stale{0}; //!< objects at an interval waiting to be seen
  uint64_t m_revision{0};
};

class CStateHub;
class CVideoArea;

//! What the QML types share with the host. One host exists per process.
struct SHostContext
{
  IBackend* backend{nullptr};
  CStateHub* state{nullptr};
  CPollRegistry registry;
  CTextureCache* textures{nullptr};
  QJSEngine* engine{nullptr};
  QString skinDir;
  //! path of a font file -> its family; fonts stay loaded for the process
  QHash<QString, QString> fontFamilies;
  std::vector<CVideoArea*> videoAreas; //!< in the order they were made
};

#ifdef HAVE_DEBUG_TOOLS
//! QTUI_POLL_STATS=1: polling statistics on stderr.
bool PollStatsEnabled();
#else
constexpr bool PollStatsEnabled()
{
  return false;
}
#endif
void RecordEventTime(std::chrono::steady_clock::duration time);

//! null while no host exists
SHostContext* HostContext();

#ifdef HAVE_DEBUG_TOOLS
//! Debug: QTUI_UNSCHEDULED_TRACE=1 prints, for a backend call the Qt thread makes outside a
//! rendezvous, its name, \p detail and the QML stack, to stderr.
bool UnscheduledTraceEnabled();
void TraceUnscheduled(const char* name, const std::string& detail);
#else
constexpr bool UnscheduledTraceEnabled()
{
  return false;
}
inline void TraceUnscheduled(const char*, const std::string&)
{
}
#endif
void SetHostContext(SHostContext* context);

//! The window an object of a window's scene belongs to: its context's kodiWindowId.
int WindowIdOf(const QObject* object);
//! Whether an object belongs to a native window: its context's kodiNative.
bool IsNativeObject(const QObject* object);

//! Load a font of the skin's fonts directory, once. \return its family, or empty
QString LoadSkinFont(SHostContext& context, const QString& fileName);

} // namespace KODI::QTUI

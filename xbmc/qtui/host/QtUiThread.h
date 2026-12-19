/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace KODI::QTUI
{

/*!
 * \brief The thread Qt lives on, and the rendezvous between it and the driver thread, the one
 * that made it.
 *
 * The driver runs work on the Qt thread with Call(), which waits for it. While it waits, it
 * runs the work the Qt thread hands it with Serve(): the application's answers are only ever
 * given on the driver thread.
 */
class CQtUiThread
{
public:
  CQtUiThread();
  //! Stops and joins the thread; on the driver.
  ~CQtUiThread();
  CQtUiThread(const CQtUiThread&) = delete;
  CQtUiThread& operator=(const CQtUiThread&) = delete;

  bool OnThread() const { return std::this_thread::get_id() == m_thread.get_id(); }
  bool OnDriver() const { return std::this_thread::get_id() == m_driver; }

  //! Driver: run \p work on the Qt thread and wait for it.
  void Call(const std::function<void()>& work);

  /*!
   * \brief Run \p work on the driver; from another thread, wait for it. Outside the driver's
   * Call() this waits for its next one; such calls are counted (Unscheduled()), by \p name.
   */
  void Serve(const std::function<void()>& work, const char* name = nullptr);

  /*!
   * \brief Qt thread: what it does while no call is pending, run again after each call and
   * each time Wake() is called. It returns when there is something to do; Wake() makes it
   * return. Without one, the thread sleeps between calls.
   */
  void SetIdle(std::function<void()> idle, std::function<void()> wake);
  //! Any thread: have the Qt thread look for work.
  void Wake();
  //! Qt thread, outside a call: run \p work on the Qt thread before the next call.
  void Defer(std::function<void()> work) { m_deferred.push_back(std::move(work)); }
  //! Qt thread: the driver waits in Call(), so Serve() is answered at once.
  bool InCall() const;
  //! Qt thread, for the idle function: a call is waiting.
  bool CallPending() const { return m_pending.load(std::memory_order_acquire); }

  uint64_t Unscheduled() const { return m_unscheduled.load(); }
  std::map<std::string, uint64_t> UnscheduledByName() const;

private:
  void Run();
  // Waits for \p done with the mutex held; spins first, as most waits are short.
  void Wait(std::unique_lock<std::mutex>& lock, const std::function<bool()>& done);
  void Notify();

  std::thread::id m_driver;
  mutable std::mutex m_mutex;
  std::condition_variable m_cv;
  std::atomic<uint64_t> m_generation{0};
  std::atomic<bool> m_pending{false};
  const std::function<void()>* m_call{nullptr};
  bool m_callDone{false};
  bool m_inCall{false};
  const std::function<void()>* m_served{nullptr};
  bool m_stop{false};
  std::function<void()> m_idle;
  std::function<void()> m_wake;
  std::atomic<uint64_t> m_unscheduled{0};
  std::map<std::string, uint64_t> m_unscheduledByName;
  std::vector<std::function<void()>> m_deferred; // touched only on the Qt thread
  std::thread m_thread;
};

} // namespace KODI::QTUI

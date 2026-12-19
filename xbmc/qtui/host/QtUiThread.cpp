/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiThread.h"

#include <chrono>
#include <utility>

#include <pthread.h>

using namespace KODI::QTUI;

namespace
{

// A served call takes a few microseconds; a condition variable's wake-up costs as much.
constexpr auto SPIN = std::chrono::microseconds(50);

void Relax()
{
#if defined(__x86_64__) || defined(__i386__)
  __builtin_ia32_pause();
#elif defined(__aarch64__)
  asm volatile("yield");
#endif
}

} // namespace

CQtUiThread::CQtUiThread() : m_driver(std::this_thread::get_id())
{
  m_thread = std::thread([this] { Run(); });
  pthread_setname_np(m_thread.native_handle(), "qtui");
}

CQtUiThread::~CQtUiThread()
{
  {
    std::lock_guard lock(m_mutex);
    m_stop = true;
    Notify();
    if (m_wake)
      m_wake();
  }
  m_thread.join();
}

void CQtUiThread::Notify()
{
  m_generation.fetch_add(1, std::memory_order_release);
  m_cv.notify_all();
}

void CQtUiThread::Wait(std::unique_lock<std::mutex>& lock, const std::function<bool()>& done)
{
  while (!done())
  {
    const uint64_t generation = m_generation.load(std::memory_order_acquire);
    lock.unlock();
    const auto until = std::chrono::steady_clock::now() + SPIN;
    bool changed = false;
    while (!(changed = m_generation.load(std::memory_order_acquire) != generation) &&
           std::chrono::steady_clock::now() < until)
      Relax();
    lock.lock();
    if (!changed)
      m_cv.wait(lock, done);
  }
}

void CQtUiThread::Run()
{
  std::unique_lock lock(m_mutex);
  while (!m_stop)
  {
    if (m_call)
    {
      const std::function<void()>* call = m_call;
      m_call = nullptr;
      m_pending.store(false, std::memory_order_release);
      lock.unlock();
      for (auto deferred = std::exchange(m_deferred, {}); auto& work : deferred)
        work();
      (*call)();
      lock.lock();
      m_callDone = true;
      Notify();
    }
    else if (m_idle)
    {
      lock.unlock();
      m_idle();
      lock.lock();
    }
    else
      Wait(lock, [this] { return m_stop || m_call || m_idle; });
  }
}

void CQtUiThread::Call(const std::function<void()>& work)
{
  std::unique_lock lock(m_mutex);
  m_call = &work;
  m_callDone = false;
  m_inCall = true;
  m_pending.store(true, std::memory_order_release);
  Notify();
  if (m_wake)
    m_wake();
  for (;;)
  {
    Wait(lock, [this] { return m_callDone || m_served; });
    if (!m_served)
      break;
    const std::function<void()>* served = m_served;
    lock.unlock();
    (*served)();
    lock.lock();
    m_served = nullptr;
    Notify();
  }
  m_inCall = false;
}

void CQtUiThread::Serve(const std::function<void()>& work, const char* name)
{
  if (OnDriver())
  {
    work();
    return;
  }
  std::unique_lock lock(m_mutex);
  if (!m_inCall)
  {
    ++m_unscheduled;
    ++m_unscheduledByName[name ? name : "?"];
  }
  m_served = &work;
  Notify();
  Wait(lock, [this] { return m_served == nullptr; });
}

bool CQtUiThread::InCall() const
{
  std::lock_guard lock(m_mutex);
  return m_inCall;
}

std::map<std::string, uint64_t> CQtUiThread::UnscheduledByName() const
{
  std::lock_guard lock(m_mutex);
  return m_unscheduledByName;
}

void CQtUiThread::SetIdle(std::function<void()> idle, std::function<void()> wake)
{
  std::lock_guard lock(m_mutex);
  m_idle = std::move(idle);
  m_wake = std::move(wake);
}

void CQtUiThread::Wake()
{
  std::lock_guard lock(m_mutex);
  Notify();
  if (m_wake)
    m_wake();
}

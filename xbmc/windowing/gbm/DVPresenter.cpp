/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "DVPresenter.h"

#include "utils/FrameStats.h"
#include "utils/StringUtils.h"
#include "utils/log.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <utility>

#include <poll.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>

using namespace KODI::WINDOWING::GBM;

namespace
{
double ThreadCpuMs()
{
  timespec ts{};
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
  return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}

std::string Percentiles(std::vector<double>& values)
{
  if (values.empty())
    return "-";
  std::sort(values.begin(), values.end());
  const auto at = [&values](double q)
  { return values[std::min(values.size() - 1, static_cast<size_t>(q * values.size()))]; };
  return StringUtils::Format("{:.2f}/{:.2f}/{:.2f}", at(0.5), at(0.95), values.back());
}
} // namespace

bool CDVPresenter::Enabled()
{
  static const bool enabled = []
  {
    const char* value = std::getenv("KODI_PRESENT_THREAD");
    return !value || std::strcmp(value, "0") != 0;
  }();
  return enabled;
}

CDVPresenter::CDVPresenter(Refresh refresh) : m_refresh(std::move(refresh))
{
}

CDVPresenter::~CDVPresenter()
{
  {
    std::unique_lock lock(m_lock);
    m_state = State::STOPPING;
    m_engaged = false;
  }
  m_wake.notify_all();
  if (m_thread.joinable())
    m_thread.join();
}

void CDVPresenter::Engage()
{
  {
    std::unique_lock lock(m_lock);
    if (m_state == State::ENGAGED)
      return;
    if (!m_thread.joinable())
    {
      m_thread = std::thread(&CDVPresenter::Run, this);
      m_threadId = m_thread.get_id();
    }
    m_state = State::ENGAGED;
    m_engaged = true;
    m_yielded = false;
    m_mainMark = m_mainDone;
    m_mainSeenRefresh = m_refreshes;
    // Parked, the presenter thread is not in Account(): each engagement is counted afresh.
    m_stats = Stats{};
    m_sequence = 0;
  }
  CLog::Log(LOGINFO, "Presenter: engaged");
  m_wake.notify_all();
}

void CDVPresenter::Park(const char* reason)
{
  if (OnPresenterThread())
    return;
  std::unique_lock lock(m_lock);
  if (m_state != State::ENGAGED)
    return;
  m_state = State::PARKED;
  m_engaged = false;
  m_wake.notify_all();
  m_done.wait(lock, [this] { return !m_running; });
  lock.unlock();
  CLog::Log(LOGINFO, "Presenter: parked ({})", reason);
}

bool CDVPresenter::TakeYielded()
{
  std::unique_lock lock(m_lock);
  return std::exchange(m_yielded, false);
}

void CDVPresenter::MainDone()
{
  {
    std::unique_lock lock(m_lock);
    ++m_mainDone;
  }
  m_wake.notify_all();
}

void CDVPresenter::WaitRefresh(std::chrono::milliseconds timeout)
{
  std::unique_lock lock(m_lock);
  m_done.wait_for(lock, timeout,
                  [this] { return m_refreshes > m_mainSeenRefresh || m_state != State::ENGAGED; });
  m_mainSeenRefresh = m_refreshes;
}

bool CDVPresenter::WaitMain(std::chrono::steady_clock::time_point deadline)
{
  std::unique_lock lock(m_lock);
  const bool done = m_wake.wait_until(
      lock, deadline, [this] { return m_mainDone > m_mainMark || m_state != State::ENGAGED; });
  m_mainMark = m_mainDone;
  return done;
}

bool CDVPresenter::WaitMain()
{
  std::unique_lock lock(m_lock);
  m_wake.wait(lock, [this] { return m_mainDone > m_mainMark || m_state != State::ENGAGED; });
  const bool done = m_mainDone > m_mainMark;
  m_mainMark = m_mainDone;
  return done;
}

void CDVPresenter::Shown(uint64_t sequence, uint64_t ns, int64_t periodNs, bool continuous)
{
  const uint64_t last = m_sequence.exchange(sequence);
  if (continuous && last && sequence > last + 1)
    m_stats.missed += static_cast<unsigned>(sequence - last - 1);
  m_vblankNs = ns;
  m_periodNs = periodNs;
}

bool CDVPresenter::NextPresentation(int64_t& timeNs, int64_t& periodNs) const
{
  const uint64_t vblank = m_vblankNs.load();
  periodNs = m_periodNs.load();
  if (!vblank || periodNs <= 0)
    return false;
  timeNs = static_cast<int64_t>(vblank) + periodNs;
  return true;
}

void CDVPresenter::Run()
{
  pthread_setname_np(pthread_self(), "DVPresenter");
  std::unique_lock lock(m_lock);
  while (true)
  {
    m_wake.wait(lock, [this] { return m_state != State::PARKED; });
    if (m_state == State::STOPPING)
      break;
    m_running = true;
    lock.unlock();
    const bool keep = m_refresh();
    lock.lock();
    m_running = false;
    ++m_refreshes;
    m_mainMark = std::max(m_mainMark, m_mainDone);
    if (!keep && m_state == State::ENGAGED)
    {
      m_state = State::PARKED;
      m_engaged = false;
      m_yielded = true;
      CLog::Log(LOGINFO, "Presenter: gave the output back to the main loop");
    }
    m_done.notify_all();
  }
}

void CDVPresenter::Account(const Refreshed& refreshed)
{
  if (!CFrameStats::Enabled())
    return;
  const auto now = std::chrono::steady_clock::now();
  if (m_stats.since == std::chrono::steady_clock::time_point{})
  {
    m_stats.since = now;
    m_stats.firstSequence = m_sequence.load();
    m_cpuStartMs = ThreadCpuMs();
  }
  ++m_stats.refreshes;
  if (refreshed.committed)
    ++m_stats.committed;
  else if (refreshed.held)
    ++m_stats.held;
  else
    ++m_stats.empty;
  m_stats.guiNew += refreshed.guiNew;
  m_stats.mainLate += refreshed.mainLate;
  m_stats.waitMain.push_back(refreshed.waitMainMs);
  if (refreshed.picture)
    m_stats.prepare.push_back(refreshed.prepareMs);
  if (refreshed.committed || refreshed.held)
    m_stats.commit.push_back(refreshed.commitMs);
  if (now - m_stats.since >= std::chrono::seconds(10))
    Report();
}

void CDVPresenter::Report()
{
  const auto now = std::chrono::steady_clock::now();
  const double seconds = std::chrono::duration<double>(now - m_stats.since).count();
  const double cpu = ThreadCpuMs() - m_cpuStartMs;
  CLog::Log(LOGINFO,
            "Presenter stats: {:.1f} s, vblanks {}, refreshes {} (committed {}, held {}, without a "
            "picture {}), missed refreshes {}, new GUI frames {}, main loop late {} | ms "
            "p50/p95/max wait-main {} prepare {} commit {} | CPU {:.0f} ms ({:.1f}%)",
            seconds, m_sequence.load() - m_stats.firstSequence, m_stats.refreshes,
            m_stats.committed, m_stats.held, m_stats.empty, m_stats.missed, m_stats.guiNew,
            m_stats.mainLate, Percentiles(m_stats.waitMain),
            Percentiles(m_stats.prepare), Percentiles(m_stats.commit), cpu,
            seconds > 0 ? cpu / seconds / 10.0 : 0.0);
  m_stats = Stats{};
}

void CDVGuiMailbox::Start(const Frame& front)
{
  std::unique_lock lock(m_lock);
  m_front = front;
  m_pending.reset();
  m_back = (front.slot + 1) % kSlots;
}

unsigned CDVGuiMailbox::Back() const
{
  std::unique_lock lock(m_lock);
  return m_back;
}

void CDVGuiMailbox::Publish(bool empty, uint64_t writes)
{
  std::unique_lock lock(m_lock);
  // A frame the presenter did not take is dropped: its slot is drawn into next.
  const unsigned dropped = m_pending ? m_pending->slot : kSlots;
  m_pending = Frame{m_back, empty, writes};
  if (dropped != kSlots)
    m_back = dropped;
  else
    for (unsigned slot = 0; slot < kSlots; ++slot)
      if (slot != m_front.slot && slot != m_pending->slot)
        m_back = slot;
}

CDVGuiMailbox::Frame CDVGuiMailbox::Take(bool& fresh)
{
  std::unique_lock lock(m_lock);
  fresh = m_pending.has_value();
  if (fresh)
  {
    m_front = *m_pending;
    m_pending.reset();
  }
  return m_front;
}

CDVGuiMailbox::Frame CDVGuiMailbox::Latest() const
{
  std::unique_lock lock(m_lock);
  return m_pending ? *m_pending : m_front;
}

void CGuiPageMailbox::Publish(const Page& page)
{
  std::deque<External> replaced;
  {
    std::unique_lock lock(m_lock);
    if (m_pending)
      m_fates.push_back({m_pending->serial, false, 0});
    m_pending = page;
    replaced.swap(m_external);
  }
  for (const External& external : replaced)
  {
    if (external->fenceFd >= 0)
      close(std::exchange(external->fenceFd, -1));
    if (external->decided)
      external->decided(false, 0);
  }
}

bool CGuiPageMailbox::WaitTaken(uint64_t serial, std::chrono::milliseconds timeout)
{
  std::unique_lock lock(m_lock);
  return m_taken.wait_for(lock, timeout, [this, serial] { return m_takenSerial >= serial; });
}

bool CGuiPageMailbox::TakeFate(Fate& fate)
{
  std::unique_lock lock(m_lock);
  if (m_fates.empty())
    return false;
  fate = m_fates.front();
  m_fates.pop_front();
  return true;
}

bool CGuiPageMailbox::Undecided() const
{
  std::unique_lock lock(m_lock);
  return m_pending || !m_external.empty() || m_committing;
}

std::optional<CGuiPageMailbox::Page> CGuiPageMailbox::Withdraw()
{
  std::unique_lock lock(m_lock);
  return std::exchange(m_pending, std::nullopt);
}

std::optional<CGuiPageMailbox::Page> CGuiPageMailbox::Take(int64_t showNs,
                                                           int64_t periodNs,
                                                           std::vector<External>& late,
                                                           bool& early,
                                                           bool drawnOnly)
{
  early = false;
  std::optional<Page> page;
  {
    std::unique_lock lock(m_lock);
    const auto due = [&](const External& external)
    { return external->targetNs <= showNs + periodNs / 2; };
    // Drawn: a page whose drawing is still under way would be shown later than the one before.
    const auto drawn = [](const External& external)
    {
      pollfd fence{external->fenceFd, POLLIN, 0};
      return external->fenceFd < 0 || poll(&fence, 1, 0) == 1;
    };
    if (m_pending)
    {
      page = std::exchange(m_pending, std::nullopt);
      m_takenSerial = page->serial;
    }
    else
    {
      while (m_external.size() > 1 && due(m_external[1]) && drawn(m_external[1]))
      {
        late.push_back(std::move(m_external.front()));
        m_external.pop_front();
      }
      if (m_external.empty())
        return page;
      if (!due(m_external.front()))
      {
        early = true;
        return page;
      }
      if (drawnOnly && !drawn(m_external.front()))
        return page;
      page = Page{nullptr, 0, std::move(m_external.front())};
      m_external.pop_front();
    }
    m_committing = true;
  }
  m_taken.notify_all();
  return page;
}

void CGuiPageMailbox::Decided(const Fate& fate)
{
  {
    std::unique_lock lock(m_lock);
    m_committing = false;
    if (fate.serial)
      m_fates.push_back(fate);
  }
  m_decided.notify_all();
}

void CGuiPageMailbox::OpenExternal()
{
  std::unique_lock lock(m_lock);
  m_externalOpen = true;
}

bool CGuiPageMailbox::ExternalOpen() const
{
  std::unique_lock lock(m_lock);
  return m_externalOpen;
}

bool CGuiPageMailbox::PublishExternal(External page)
{
  {
    std::unique_lock lock(m_lock);
    if (!m_externalOpen)
      return false;
    if (m_pending)
    {
      // The main loop waits for its page to be taken, or to be gone.
      m_fates.push_back({m_pending->serial, false, 0});
      m_takenSerial = std::max(m_takenSerial, m_pending->serial);
      m_pending.reset();
    }
    m_external.push_back(std::move(page));
  }
  m_taken.notify_all();
  return true;
}

std::vector<CGuiPageMailbox::External> CGuiPageMailbox::CloseExternal()
{
  std::unique_lock lock(m_lock);
  m_externalOpen = false;
  std::vector<External> left(std::make_move_iterator(m_external.begin()),
                             std::make_move_iterator(m_external.end()));
  m_external.clear();
  // The presenter calls a page's callbacks before it is decided.
  m_decided.wait(lock, [this] { return !m_committing; });
  return left;
}

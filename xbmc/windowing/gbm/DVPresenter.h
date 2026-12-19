/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "windowing/GuiPageSink.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

struct gbm_bo;

namespace KODI
{
namespace WINDOWING
{
namespace GBM
{

/*!
 * \brief Unless KODI_PRESENT_THREAD=0: native Dolby Vision playback is presented by a thread of
 * its own
 *
 * While engaged, the presenter runs one refresh after another: the video frame for it, the
 * engine's picture of it with the newest GUI the main loop published, and its commit. The main
 * loop publishes its GUI and is woken by each refresh; a main loop that is late does not hold
 * the video back.
 *
 * Ownership: the display, the engine and the render manager's presentation belong to the
 * presenter while it is engaged, and to the main thread otherwise. Anything else that has to
 * touch them parks it first (Park(): it returns once no refresh runs); only the main thread
 * engages it again, from a state it has checked.
 */
class CDVPresenter
{
public:
  //! One refresh, on the presenter thread. False: the presenter parks itself (Yielded()).
  using Refresh = std::function<bool()>;

  static bool Enabled();

  explicit CDVPresenter(Refresh refresh);
  ~CDVPresenter();
  CDVPresenter(const CDVPresenter&) = delete;
  CDVPresenter& operator=(const CDVPresenter&) = delete;

  void Engage();
  //! No-op on the presenter thread itself
  void Park(const char* reason);
  bool Engaged() const { return m_engaged.load(); }
  //! The presenter parked itself since the last call
  bool TakeYielded();
  bool OnPresenterThread() const { return std::this_thread::get_id() == m_threadId; }

  //! Main loop: its iteration for this refresh is done, then it waits for the next refresh
  void MainDone();
  void WaitRefresh(std::chrono::milliseconds timeout);

  //! Presenter: waits for the main loop's iteration for this refresh, until the deadline
  bool WaitMain(std::chrono::steady_clock::time_point deadline);
  //! Presenter: waits for the main loop's next iteration; false when parked meanwhile
  bool WaitMain();
  //! Presenter: the vertical blank its refresh ended at (CLOCK_MONOTONIC). Not continuous:
  //! the refreshes since the last one were not missed (nothing was there to show).
  void Shown(uint64_t sequence, uint64_t ns, int64_t periodNs, bool continuous = true);
  uint64_t LastSequence() const { return m_sequence.load(); }
  uint64_t LastVBlankNs() const { return m_vblankNs.load(); }
  //! When the GUI published now is shown (the next refresh's vertical blank)
  bool NextPresentation(int64_t& timeNs, int64_t& periodNs) const;

  //! Presenter: one refresh's account, logged every 10 s with KODI_FRAME_STATS
  struct Refreshed
  {
    bool picture{false}; // a video frame was there
    bool committed{false}; // a new picture was committed
    bool held{false}; // the picture on screen stayed
    bool guiNew{false}; // a newly published GUI went with it
    bool mainLate{false}; // the main loop missed the deadline
    double waitMainMs{0}, prepareMs{0}, commitMs{0};
  };
  void Account(const Refreshed& refreshed);

private:
  void Run();
  void Report();

  Refresh m_refresh;
  mutable std::mutex m_lock;
  std::condition_variable m_wake; // to the presenter
  std::condition_variable m_done; // from the presenter
  enum class State
  {
    PARKED,
    ENGAGED,
    STOPPING
  } m_state{State::PARKED};
  std::atomic<bool> m_engaged{false};
  bool m_running{false};
  bool m_yielded{false};
  uint64_t m_refreshes{0};
  uint64_t m_mainSeenRefresh{0};
  uint64_t m_mainDone{0};
  uint64_t m_mainMark{0};
  std::thread m_thread;
  std::thread::id m_threadId;

  std::atomic<uint64_t> m_sequence{0};
  std::atomic<uint64_t> m_vblankNs{0};
  std::atomic<int64_t> m_periodNs{0};

  struct Stats
  {
    std::chrono::steady_clock::time_point since{};
    uint64_t firstSequence{0};
    unsigned refreshes{0}, committed{0}, held{0}, empty{0}, guiNew{0}, mainLate{0};
    unsigned missed{0};
    std::vector<double> waitMain, prepare, commit;
    double cpuMs{0};
  } m_stats;
  uint64_t m_statsSequence{0};
  double m_cpuStartMs{0};
};

/*!
 * \brief The GUI frames the main loop hands to the presenter: three buffers, the newest wins
 *
 * One is the presenter's (its engine was given it last), one may wait for it, and the main loop
 * draws into the third. A frame published before the presenter took the one before replaces it.
 */
class CDVGuiMailbox
{
public:
  static constexpr unsigned kSlots = 3;
  struct Frame
  {
    unsigned slot{0};
    bool empty{true};
    uint64_t writes{0};
  };

  //! Presenter parked: it starts with this frame
  void Start(const Frame& front);
  //! Main thread: where the next GUI frame is drawn
  unsigned Back() const;
  //! Main thread: the frame drawn into Back() is complete and flushed
  void Publish(bool empty, uint64_t writes);
  //! Presenter: the newest frame; fresh when published since the last call
  Frame Take(bool& fresh);
  //! Presenter parked: the newest frame
  Frame Latest() const;

private:
  mutable std::mutex m_lock;
  Frame m_front;
  std::optional<Frame> m_pending;
  unsigned m_back{1};
};

/*!
 * \brief With no video, the GUI pages a publisher hands to the presenter
 *
 * The publisher (the main loop) draws its next page while the presenter commits the one before.
 * A page published before the presenter took the one before replaces it, which is then not
 * shown. Each page's fate (shown at a vertical blank, or not) goes back to the publisher, in
 * publishing order.
 *
 * While open to them (OpenExternal()), pages drawn outside the main loop are queued, each for
 * the vertical blank it was drawn for; their fates go to their own callbacks.
 */
class CGuiPageMailbox
{
public:
  using External = std::shared_ptr<IGuiPageSink::Page>;
  struct Page
  {
    gbm_bo* bo{nullptr};
    uint64_t serial{0};
    External external;
  };
  struct Fate
  {
    uint64_t serial{0};
    bool shown{false};
    uint64_t sequence{0}; // the vertical blank it was shown at
  };

  //! Publisher
  void Publish(const Page& page);
  //! Publisher: false when the presenter has not taken this page (or a later one) in time
  bool WaitTaken(uint64_t serial, std::chrono::milliseconds timeout);
  bool TakeFate(Fate& fate);
  //! A page is waiting or being committed
  bool Undecided() const;
  //! Publisher, the presenter parked: the page it did not take
  std::optional<Page> Withdraw();
  /*!
   * \brief Presenter: the main loop's newest page, else the next page from outside for the
   * vertical blank at \p showNs. Queued pages it is late for go to \p late while the one after
   * them is due and drawn; with \p early set, the next page is for a later vertical blank.
   * With \p drawnOnly, a page whose drawing is still under way is not taken yet.
   */
  std::optional<Page> Take(int64_t showNs,
                           int64_t periodNs,
                           std::vector<External>& late,
                           bool& early,
                           bool drawnOnly = false);
  void Decided(const Fate& fate);

  void OpenExternal();
  bool ExternalOpen() const;
  //! False when closed. A page of the main loop's waiting is not shown.
  bool PublishExternal(External page);
  /*!
   * \brief Pages from outside are refused from now on. Returns those not taken, once one
   * being committed is decided.
   */
  std::vector<External> CloseExternal();

private:
  mutable std::mutex m_lock;
  std::condition_variable m_taken;
  std::condition_variable m_decided;
  std::optional<Page> m_pending;
  std::deque<External> m_external;
  uint64_t m_takenSerial{0};
  bool m_committing{false};
  bool m_externalOpen{false};
  std::deque<Fate> m_fates;
};

} // namespace GBM
} // namespace WINDOWING
} // namespace KODI

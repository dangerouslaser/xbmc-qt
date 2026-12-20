/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "input/EarlyInput.h"
#include "input/keyboard/Key.h"
#include "input/keyboard/KeyboardStat.h"
#include "input/keymaps/ButtonStat.h"
#include "utils/Observer.h"
#include "windowing/XBMC_events.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace KODI::QTUI
{

/*!
 * \brief Keys as the Qt thread sees them before the main loop does.
 *
 * The Qt thread translates each key as the main loop will, with its own keyboard state fed the
 * same events, and looks the result up in a table of the window: what the keymap gives the
 * moves' keys there, and what the main loop gave other keys. Each key's verdict is compared
 * with what the main loop did with it, and counted.
 *
 * With an answer function, a keyboard's move is answered by the Qt thread at once, and the main
 * loop, when it gets to the key, does all but deliver it again. Every other key is Kodi's, and a
 * barrier: the keys after it are Kodi's as well, until the main loop has handled it and shown
 * the Qt side the windows as they are after it. A key the main loop began first is Kodi's.
 */
class CEarlyKeys : public KODI::INPUT::IEarlyInput, public Observer
{
public:
  enum class Verdict
  {
    Early, //!< a move the window could answer
    Kodi, //!< an action that is not a move
    Unknown, //!< not in the window's table yet
    Longpress, //!< the key acts on release or when held: Kodi's
    Off, //!< seen after the taps were turned off
    Release, //!< a key's release
  };

  CEarlyKeys() { m_keyboard.SetQuiet(); }

  //! Qt thread: delivers a move, pressed at \p tapped, to input window \p windowId; true if it
  //! took it.
  using AnswerFunction = std::function<bool(int windowId,
                                            int actionId,
                                            unsigned int holdTime,
                                            std::chrono::steady_clock::time_point tapped)>;

  // IEarlyInput
  bool OnPortKey(uint64_t seq, const XBMC_Event& event) override;
  bool OnCecKey(uint64_t seq, const CKey& key) override;
  void OnMainKey(uint64_t seq, bool done) override;
  bool AnsweredElsewhere(int windowId) override;

  // Observer: the keymaps changed
  void Notify(const Observable& obs, const ObservableMessage msg) override;

  /*!
   * \brief Main thread: keys go to the taps, and \p wake makes the Qt thread call Process(); empty
   * to turn the taps off. \p answer answers moves (none: observe only); \p sync returns once the
   * Qt thread is done with what it was doing.
   */
  void SetOn(std::function<void()> wake,
             AnswerFunction answer = {},
             std::function<void()> sync = {});
  bool IsOn() const { return m_on; }
  /*!
   * \brief Main thread, each frame: where keys go now: the window whose keymap section applies,
   * and the window that gets the actions.
   */
  void Update(int keymapWindow, int inputWindow);
  /*!
   * \brief Main thread: the key being handled is about to reach native window \p windowId.
   * \return true if the Qt thread answered it: it is not delivered again
   */
  bool Answered(int windowId, int actionId);
  //! Main thread: an action of the key being handled reached native window \p windowId.
  void Delivered(int windowId, int actionId, bool taken);
  //! Main thread: when the key being handled was taken from the port or CEC queue, if known.
  std::optional<std::chrono::steady_clock::time_point> TappedAt() const;
  //! Qt thread: translate the keys that came since.
  void Process();
  //! One line of counters, reset by the call; empty if no key came.
  std::string TakeStatistics();

private:
  using Clock = std::chrono::steady_clock;

  struct SRaw
  {
    uint64_t seq{0};
    bool cec{false};
    bool reset{false};
    XBMC_Event event{};
    CKey key;
    Clock::time_point time;
  };
  struct SEntry
  {
    int action{0};
    bool longpress{false};
  };
  enum class Answer
  {
    None, //!< Kodi's
    Accepted, //!< answered early
    Declined, //!< offered early, then Kodi's
  };
  struct SEarly
  {
    int keymapWindow{0};
    int inputWindow{0};
    uint64_t generation{0};
    uint32_t code{0};
    int action{0};
    unsigned int held{0};
    Verdict verdict{Verdict::Off};
    Answer answer{Answer::None};
    bool cec{false};
    bool wouldAnswer{false}; //!< a CEC key the keyboard's rules would have answered
    Clock::time_point tapped;
    Clock::time_point seen;
  };
  struct SMain
  {
    bool done{false};
    bool delivered{false};
    bool skipped{false}; //!< not delivered again: answered early
    bool twice{false}; //!< delivered although answered early
    bool nested{false}; //!< handled inside another key's
    int keymapWindow{0};
    int window{0};
    uint64_t generation{0};
    int action{0};
    bool taken{false};
    Clock::time_point began;
  };

  SEarly Predict(const CKey& key, bool onKey, const SRaw& raw);
  void Record(SMain& main, int windowId, int actionId, bool taken);
  //! Whether the main thread's key \p seq was answered early; waits for an answer being given.
  const SEarly* AnswerOf(uint64_t seq, std::unique_lock<std::mutex>& lock);
  static std::unordered_map<uint32_t, SEntry> Prefill(int window);
  void Compare(uint64_t seq, const SEarly& early, const SMain& main);
  void Count(const std::string& name) { ++m_counts[name]; }

  std::atomic<bool> m_on{false};

  // the taps' queue
  mutable std::mutex m_queueMutex;
  std::deque<SRaw> m_queue;
  std::function<void()> m_wake;
  std::array<std::pair<uint64_t, Clock::time_point>, 64> m_tapped{}; //!< by seq, the latest

  // Qt thread
  KODI::KEYBOARD::CKeyboardStat m_keyboard;
  KODI::KEYMAP::CButtonStat m_buttonStat;
  bool m_downAnswered{false}; //!< the last key down was answered early

  // main thread
  std::vector<uint64_t> m_mainKeys; //!< the keys the main loop handles, nested
  std::function<void()> m_sync;

  // shared
  std::mutex m_mutex;
  int m_keymapWindow{-1};
  int m_inputWindow{-1};
  uint64_t m_generation{0};
  std::map<int, std::unordered_map<uint32_t, SEntry>> m_tables; //!< by window, by button code
  std::vector<std::tuple<int, uint32_t, int>> m_toLearn; //!< window, code, action
  std::map<uint64_t, SEarly> m_early; //!< by seq, until compared
  std::map<uint64_t, SMain> m_main; //!< by seq, until compared
  AnswerFunction m_answerFunction;
  uint64_t m_answering{0}; //!< the key the Qt thread is answering
  uint64_t m_barrier{0}; //!< the last of Kodi's keys, until the main loop is past it
  uint64_t m_barrierDone{0}; //!< the barrier the main loop finished handling
  std::map<std::string, uint64_t> m_counts;
  uint64_t m_ahead{0};
  double m_leadMsSum{0};
  double m_leadMsMax{0};
  double m_tapMsSum{0};
  double m_tapMsMax{0};
  uint64_t m_seen{0};
};

} // namespace KODI::QTUI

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

#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace KODI::QTUI
{

/*!
 * \brief Keys as the Qt thread sees them before the main loop does (observed only).
 *
 * The Qt thread translates each key as the main loop will, with its own keyboard state fed the
 * same events, and looks the result up in a table of the window: what the keymap gives the
 * moves' keys there, and what the main loop gave other keys. Each key's verdict is compared
 * with what the main loop did with it, and counted.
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

  // IEarlyInput
  void OnPortKey(uint64_t seq, const XBMC_Event& event) override;
  void OnCecKey(uint64_t seq, const CKey& key) override;
  void OnMainKey(uint64_t seq, bool done) override;

  // Observer: the keymaps changed
  void Notify(const Observable& obs, const ObservableMessage msg) override;

  /*!
   * \brief Main thread: keys go to the taps, and \p wake makes the Qt thread call Process(); empty
   * to turn the taps off.
   */
  void SetOn(std::function<void()> wake);
  bool IsOn() const { return m_on; }
  /*!
   * \brief Main thread, each frame: where keys go now: the window whose keymap section applies,
   * and the window that gets the actions.
   */
  void Update(int keymapWindow, int inputWindow);
  //! Main thread: an action of the key being handled reached native window \p windowId.
  void Delivered(int windowId, int actionId, bool taken);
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
  struct SEarly
  {
    int keymapWindow{0};
    int inputWindow{0};
    uint64_t generation{0};
    uint32_t code{0};
    int action{0};
    Verdict verdict{Verdict::Off};
    Clock::time_point tapped;
    Clock::time_point seen;
  };
  struct SMain
  {
    bool done{false};
    bool delivered{false};
    int keymapWindow{0};
    int window{0};
    uint64_t generation{0};
    int action{0};
    bool taken{false};
    Clock::time_point began;
  };

  SEarly Predict(const CKey& key, bool onKey, const SRaw& raw);
  static std::unordered_map<uint32_t, SEntry> Prefill(int window);
  void Compare(uint64_t seq, const SEarly& early, const SMain& main);
  void Count(const std::string& name) { ++m_counts[name]; }

  std::atomic<bool> m_on{false};

  // the taps' queue
  std::mutex m_queueMutex;
  std::deque<SRaw> m_queue;
  std::function<void()> m_wake;

  // Qt thread
  KODI::KEYBOARD::CKeyboardStat m_keyboard;
  KODI::KEYMAP::CButtonStat m_buttonStat;

  // main thread
  std::vector<uint64_t> m_mainKeys; //!< the keys the main loop handles, nested

  // shared
  std::mutex m_mutex;
  int m_keymapWindow{-1};
  int m_inputWindow{-1};
  uint64_t m_generation{0};
  std::map<int, std::unordered_map<uint32_t, SEntry>> m_tables; //!< by window, by button code
  std::vector<std::tuple<int, uint32_t, int>> m_toLearn; //!< window, code, action
  std::map<uint64_t, SEarly> m_early; //!< by seq, until compared
  std::map<uint64_t, SMain> m_main; //!< by seq, until compared
  std::map<std::string, uint64_t> m_counts;
  uint64_t m_ahead{0};
  double m_leadMsSum{0};
  double m_leadMsMax{0};
  double m_tapMsSum{0};
  double m_tapMsMax{0};
  uint64_t m_seen{0};
};

} // namespace KODI::QTUI

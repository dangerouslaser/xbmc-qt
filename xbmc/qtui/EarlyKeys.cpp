/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "EarlyKeys.h"

#include "ServiceBroker.h"
#include "guilib/GUIComponent.h"
#include "guilib/GUIWindowManager.h"
#include "input/InputManager.h"
#include "input/actions/Action.h"
#include "input/actions/ActionIDs.h"
#include "input/keyboard/XBMC_keysym.h"
#include "input/keymaps/remote/IRRemoteIDs.h"
#include "utils/StringUtils.h"
#include "utils/log.h"

#include <algorithm>

using namespace KODI::QTUI;

namespace
{
// Older keys the main loop never reported are dropped by TakeStatistics().
constexpr uint64_t UNMATCHED_AFTER = 256;

bool IsMove(int action)
{
  switch (action)
  {
    case ACTION_MOVE_LEFT:
    case ACTION_MOVE_RIGHT:
    case ACTION_MOVE_UP:
    case ACTION_MOVE_DOWN:
    case ACTION_PAGE_UP:
    case ACTION_PAGE_DOWN:
    case ACTION_FIRST_PAGE:
    case ACTION_LAST_PAGE:
      return true;
    default:
      return false;
  }
}

const char* Name(CEarlyKeys::Verdict verdict)
{
  switch (verdict)
  {
    case CEarlyKeys::Verdict::Early:
      return "early";
    case CEarlyKeys::Verdict::Kodi:
      return "kodi";
    case CEarlyKeys::Verdict::Unknown:
      return "unknown";
    case CEarlyKeys::Verdict::Longpress:
      return "longpress";
    case CEarlyKeys::Verdict::Off:
      return "off";
    case CEarlyKeys::Verdict::Release:
      return "release";
  }
  return "?";
}

double Ms(std::chrono::steady_clock::duration duration)
{
  return std::chrono::duration<double, std::milli>(duration).count();
}
} // namespace

bool CEarlyKeys::OnPortKey(uint64_t seq, const XBMC_Event& event)
{
  std::lock_guard lock(m_queueMutex);
  if (!m_wake)
    return false;
  SRaw& raw = m_queue.emplace_back();
  raw.seq = seq;
  raw.event = event;
  raw.time = Clock::now();
  m_tapped[seq % m_tapped.size()] = {seq, raw.time};
  m_wake();
  return true;
}

bool CEarlyKeys::OnCecKey(uint64_t seq, const CKey& key)
{
  std::lock_guard lock(m_queueMutex);
  if (!m_wake)
    return false;
  SRaw& raw = m_queue.emplace_back();
  raw.seq = seq;
  raw.cec = true;
  raw.key = key;
  raw.time = Clock::now();
  m_tapped[seq % m_tapped.size()] = {seq, raw.time};
  m_wake();
  return true;
}

void CEarlyKeys::OnMainKey(uint64_t seq, bool done)
{
  if (!done)
  {
    m_mainKeys.push_back(seq);
    std::lock_guard lock(m_mutex);
    // from here the key is the main loop's, unless the Qt thread has answered it or is answering
    SMain& main = m_main[seq];
    main.began = Clock::now();
    main.nested = m_mainKeys.size() > 1;
    return;
  }
  if (!m_mainKeys.empty())
    m_mainKeys.pop_back();
  std::lock_guard lock(m_mutex);
  SMain& main = m_main[seq];
  main.done = true;
  if (seq == m_barrier)
    m_barrierDone = seq;
  if (auto it = m_early.find(seq); it != m_early.end())
  {
    Compare(seq, it->second, main);
    m_early.erase(it);
    m_main.erase(seq);
  }
}

void CEarlyKeys::Notify(const Observable& obs, const ObservableMessage msg)
{
  if (msg != ObservableMessageButtonMapsChanged)
    return;
  std::lock_guard lock(m_mutex);
  // made again by the next Update()
  m_tables.clear();
  m_toLearn.clear();
}

void CEarlyKeys::SetOn(std::function<void()> wake,
                       AnswerFunction answer,
                       std::function<void()> sync)
{
  const bool on = static_cast<bool>(wake);
  if (on && !CServiceBroker::GetInputManager().IsObserving(*this))
    CServiceBroker::GetInputManager().RegisterObserver(this);
  {
    std::lock_guard lock(m_queueMutex);
    m_wake = std::move(wake);
    // the keys in between were not seen: no key is down or held
    if (on && !m_on)
      m_queue.emplace_back().reset = true;
  }
  {
    std::lock_guard lock(m_mutex);
    m_answerFunction = std::move(answer);
  }
  if (on)
    m_sync = std::move(sync);
  m_on = on;
  // never taken away: keys taken before are still the main loop's to handle
  if (on)
    KODI::INPUT::SetEarlyInput(this);
}

std::optional<std::chrono::steady_clock::time_point> CEarlyKeys::TappedAt() const
{
  if (m_mainKeys.empty())
    return {};
  const uint64_t seq = m_mainKeys.back();
  std::lock_guard lock(m_queueMutex);
  const auto& [tappedSeq, time] = m_tapped[seq % m_tapped.size()];
  if (tappedSeq != seq)
    return {};
  return time;
}

std::unordered_map<uint32_t, CEarlyKeys::SEntry> CEarlyKeys::Prefill(int window)
{
  std::vector<CKey> keys;
  KODI::KEYBOARD::CKeyboardStat keyboard;
  keyboard.SetQuiet();
  for (const XBMCKey sym : {XBMCK_LEFT, XBMCK_RIGHT, XBMCK_UP, XBMCK_DOWN, XBMCK_PAGEUP,
                            XBMCK_PAGEDOWN, XBMCK_HOME, XBMCK_END})
  {
    XBMC_keysym keysym{};
    keysym.sym = sym;
    keys.push_back(keyboard.TranslateKey(keysym));
  }
  for (const uint32_t button :
       {XINPUT_IR_REMOTE_LEFT, XINPUT_IR_REMOTE_RIGHT, XINPUT_IR_REMOTE_UP, XINPUT_IR_REMOTE_DOWN,
        XINPUT_IR_REMOTE_CHANNEL_PLUS, XINPUT_IR_REMOTE_CHANNEL_MINUS,
        XINPUT_IR_REMOTE_SKIP_PLUS, XINPUT_IR_REMOTE_SKIP_MINUS})
    keys.emplace_back(button, 0u);

  CInputManager& input = CServiceBroker::GetInputManager();
  std::unordered_map<uint32_t, SEntry> table;
  for (const CKey& key : keys)
  {
    for (const uint32_t code : {key.GetButtonCode(), key.GetButtonCode() | CKey::MODIFIER_LONG})
    {
      const CKey variant(code, 0u);
      SEntry& entry = table[code];
      entry.action = input.GetAction(window, variant).GetID();
      entry.longpress = input.HasLongpressMapping(window, variant);
    }
  }
  return table;
}

void CEarlyKeys::Update(int keymapWindow, int inputWindow)
{
  std::vector<std::tuple<int, uint32_t, int>> toLearn;
  bool prefill = false;
  {
    std::lock_guard lock(m_mutex);
    if (keymapWindow != m_keymapWindow || inputWindow != m_inputWindow)
    {
      m_keymapWindow = keymapWindow;
      m_inputWindow = inputWindow;
      ++m_generation;
    }
    toLearn.swap(m_toLearn);
    prefill = m_on && !m_tables.contains(keymapWindow);
    // the windows are as the barrier left them
    if (m_barrier && m_barrierDone == m_barrier)
      m_barrier = 0;
  }
  if (!prefill && toLearn.empty())
    return;

  // the keymap is the main thread's
  std::unordered_map<uint32_t, SEntry> table;
  if (prefill)
    table = Prefill(keymapWindow);
  std::vector<std::pair<int, std::pair<uint32_t, SEntry>>> learnt;
  CInputManager& input = CServiceBroker::GetInputManager();
  for (const auto& [window, code, action] : toLearn)
    learnt.push_back({window, {code, {action, input.HasLongpressMapping(window, CKey(code, 0u))}}});

  std::lock_guard lock(m_mutex);
  if (prefill)
    m_tables.emplace(keymapWindow, std::move(table));
  for (const auto& [window, entry] : learnt)
    m_tables[window].insert(entry);
}

void CEarlyKeys::Record(SMain& main, int windowId, int actionId, bool taken)
{
  // the first window to take it, else the first offered it
  if (main.delivered && (main.taken || !taken))
    return;
  main.delivered = true;
  main.keymapWindow = CServiceBroker::GetGUI()->GetWindowManager().GetActiveWindowOrDialog();
  main.window = windowId;
  main.generation = m_generation;
  main.action = actionId;
  main.taken = taken;
}

const CEarlyKeys::SEarly* CEarlyKeys::AnswerOf(uint64_t seq, std::unique_lock<std::mutex>& lock)
{
  if (m_answering == seq && m_sync)
  {
    lock.unlock();
    m_sync();
    lock.lock();
  }
  const auto it = m_early.find(seq);
  return it != m_early.end() && it->second.answer == Answer::Accepted ? &it->second : nullptr;
}

bool CEarlyKeys::Answered(int windowId, int actionId)
{
  if (m_mainKeys.empty())
    return false;
  const uint64_t seq = m_mainKeys.back();
  std::unique_lock lock(m_mutex);
  const SEarly* early = AnswerOf(seq, lock);
  if (!early)
    return false;
  if (windowId != early->inputWindow || actionId != early->action)
    CLog::Log(LOGWARNING,
              "QtUi: early key {} answered as action {} in window {}, reaches window {} as {}",
              seq, early->action, early->inputWindow, windowId, actionId);
  SMain& main = m_main[seq];
  main.skipped = true;
  Record(main, windowId, actionId, true);
  return true;
}

bool CEarlyKeys::AnsweredElsewhere(int windowId)
{
  if (m_mainKeys.empty())
    return false;
  const uint64_t seq = m_mainKeys.back();
  std::unique_lock lock(m_mutex);
  const SEarly* early = AnswerOf(seq, lock);
  if (!early || early->keymapWindow == windowId)
    return false;
  CLog::Log(LOGINFO, "QtUi: early key {} answered in window {}, not given to window {}", seq,
            early->keymapWindow, windowId);
  m_main[seq].skipped = true;
  Count("window_race.skipped");
  return true;
}

void CEarlyKeys::Delivered(int windowId, int actionId, bool taken)
{
  if (m_mainKeys.empty())
    return;
  const uint64_t seq = m_mainKeys.back();
  std::lock_guard lock(m_mutex);
  SMain& main = m_main[seq];
  if (const auto it = m_early.find(seq); it != m_early.end() && it->second.answer == Answer::Accepted)
    main.twice = true;
  Record(main, windowId, actionId, taken);
}

CEarlyKeys::SEarly CEarlyKeys::Predict(const CKey& key, bool onKey, const SRaw& raw)
{
  SEarly early;
  early.code = key.GetButtonCode();
  early.tapped = raw.time;
  early.seen = Clock::now();
  early.keymapWindow = m_keymapWindow;
  early.inputWindow = m_inputWindow;
  early.generation = m_generation;
  if (!m_on)
  {
    early.verdict = Verdict::Off;
    return early;
  }
  const auto table = m_tables.find(m_keymapWindow);
  if (table == m_tables.end())
  {
    early.verdict = Verdict::Unknown;
    return early;
  }
  const auto it = table->second.find(early.code);
  if (it == table->second.end())
  {
    early.verdict = Verdict::Unknown;
    return early;
  }
  early.action = it->second.action;
  early.held = key.GetHeld();
  // XBMC_BUTTON goes to HandleKey(), which knows no long press
  if (onKey && it->second.longpress)
    early.verdict = Verdict::Longpress;
  else
    early.verdict = IsMove(early.action) ? Verdict::Early : Verdict::Kodi;
  return early;
}

void CEarlyKeys::Process()
{
  std::deque<SRaw> raws;
  {
    std::lock_guard lock(m_queueMutex);
    raws.swap(m_queue);
  }
  for (SRaw& raw : raws)
  {
    if (raw.reset)
    {
      m_keyboard.ProcessKeyUp();
      m_downAnswered = false;
      continue;
    }
    CKey key;
    bool onKey = true;
    bool release = false;
    if (raw.cec)
      key = raw.key;
    else if (raw.event.type == XBMC_KEYDOWN)
    {
      m_keyboard.ProcessKeyDown(raw.event.key.keysym, raw.time);
      key = m_keyboard.TranslateKey(raw.event.key.keysym, raw.time);
    }
    else if (raw.event.type == XBMC_KEYUP)
    {
      m_keyboard.ProcessKeyUp();
      release = true;
    }
    else
    {
      key = m_buttonStat.TranslateKey(CKey(raw.event.keybutton.button,
                                           raw.event.keybutton.holdtime));
      onKey = false;
    }

    std::unique_lock lock(m_mutex);
    SEarly early;
    if (release)
    {
      early.verdict = Verdict::Release;
      early.tapped = raw.time;
      early.seen = Clock::now();
      early.keymapWindow = m_keymapWindow;
      early.inputWindow = m_inputWindow;
      early.generation = m_generation;
    }
    else
      early = Predict(key, onKey, raw);

    // a keyboard's move, before the main loop has begun it and with no key of Kodi's before it
    // (CEC keys are only compared until the real remote's are known to agree)
    early.cec = raw.cec;
    const bool answerable = m_answerFunction && !m_barrier && early.verdict == Verdict::Early &&
                            onKey && !m_main.contains(raw.seq);
    bool kodis = true;
    if (release)
      kodis = !m_downAnswered; // a key Kodi had may act on its release
    else if (answerable && raw.cec)
      early.wouldAnswer = true;
    else if (answerable)
    {
      const AnswerFunction answer = m_answerFunction;
      m_answering = raw.seq;
      lock.unlock();
      const bool taken = answer(early.inputWindow, early.action, early.held, raw.time);
      lock.lock();
      m_answering = 0;
      early.answer = taken ? Answer::Accepted : Answer::Declined;
      kodis = !taken;
    }
    if (!release)
      m_downAnswered = early.answer == Answer::Accepted;
    const auto main = m_main.find(raw.seq);
    if (kodis)
    {
      m_barrier = raw.seq;
      if (main != m_main.end() && main->second.done)
        m_barrierDone = raw.seq;
    }
    if (main != m_main.end() && main->second.done)
    {
      Compare(raw.seq, early, main->second);
      m_main.erase(main);
    }
    else
      m_early.emplace(raw.seq, early);
  }
}

void CEarlyKeys::Compare(uint64_t seq, const SEarly& early, const SMain& main)
{
  Count("keys");
  ++m_seen;
  const double tapMs = Ms(early.seen - early.tapped);
  m_tapMsSum += tapMs;
  m_tapMsMax = std::max(m_tapMsMax, tapMs);
  if (early.seen < main.began)
  {
    ++m_ahead;
    const double leadMs = Ms(main.began - early.seen);
    m_leadMsSum += leadMs;
    m_leadMsMax = std::max(m_leadMsMax, leadMs);
  }

  if (main.nested)
    Count("nested");
  if (early.cec)
  {
    Count("cec");
    if (early.wouldAnswer)
    {
      Count("cec.would_answer");
      const bool agree = main.delivered && main.action == early.action &&
                         main.keymapWindow == early.keymapWindow &&
                         main.window == early.inputWindow;
      Count(agree ? "cec.agree" : "cec.mismatch");
      if (!agree)
        CLog::Log(LOGWARNING,
                  "QtUi: early CEC key {} (code {:#x}) for window {}/{}: action {}, the main "
                  "loop's {} in {}/{}{}",
                  seq, early.code, early.keymapWindow, early.inputWindow, early.action,
                  main.action, main.keymapWindow, main.window,
                  main.delivered ? "" : " (not delivered)");
    }
  }
  switch (early.answer)
  {
    case Answer::Accepted:
      Count(main.twice ? "answered.twice" : main.skipped ? "answered" : "answered.unseen");
      break;
    case Answer::Declined:
      Count(main.delivered ? "answered.declined" : "answered.declined.undelivered");
      break;
    case Answer::None:
      break;
  }

  const std::string verdict = Name(early.verdict);
  if (main.delivered && (main.keymapWindow != early.keymapWindow ||
                         main.window != early.inputWindow || main.generation != early.generation))
  {
    Count("window_race");
    CLog::Log(LOGINFO,
              "QtUi: early key {} ({}, code {:#x}) seen for window {}/{} (generation {}), "
              "delivered to {}/{} (generation {}) as action {}",
              seq, verdict, early.code, early.keymapWindow, early.inputWindow, early.generation,
              main.keymapWindow, main.window, main.generation, main.action);
    return;
  }

  switch (early.verdict)
  {
    case Verdict::Early:
    case Verdict::Kodi:
      if (!main.delivered)
        Count(verdict + ".undelivered");
      else if (main.action != early.action)
      {
        Count(verdict + ".mismatch");
        CLog::Log(LOGWARNING,
                  "QtUi: early key {} ({}, code {:#x}) in window {}: action {}, the main loop's {}",
                  seq, verdict, early.code, early.keymapWindow, early.action, main.action);
      }
      else if (!main.taken)
        Count(verdict + ".declined");
      else
        Count(verdict + ".agree");
      break;
    case Verdict::Unknown:
      if (!main.delivered)
        Count("unknown.undelivered");
      else
      {
        Count(IsMove(main.action) ? "unknown.move" : "unknown.other");
        m_toLearn.emplace_back(main.keymapWindow, early.code, main.action);
      }
      break;
    case Verdict::Longpress:
    case Verdict::Off:
    case Verdict::Release:
      Count(verdict + (main.delivered ? ".delivered" : ""));
      break;
  }
}

std::string CEarlyKeys::TakeStatistics()
{
  std::lock_guard lock(m_mutex);
  const uint64_t newest = std::max(m_early.empty() ? 0 : m_early.rbegin()->first,
                                   m_main.empty() ? 0 : m_main.rbegin()->first);
  const auto unmatched = [&](const auto& record)
  {
    if (record.first + UNMATCHED_AFTER >= newest)
      return false;
    Count("unmatched");
    return true;
  };
  std::erase_if(m_early, unmatched);
  std::erase_if(m_main, unmatched);
  if (m_counts.empty())
    return {};
  std::string line;
  for (const auto& [name, count] : m_counts)
    line += StringUtils::Format("{}={} ", name, count);
  line += StringUtils::Format(
      "ahead={} lead_ms_avg={:.2f} lead_ms_max={:.2f} tap_ms_avg={:.2f} tap_ms_max={:.2f}",
      m_ahead, m_ahead ? m_leadMsSum / m_ahead : 0.0, m_leadMsMax,
      m_seen ? m_tapMsSum / m_seen : 0.0, m_tapMsMax);
  m_counts.clear();
  m_ahead = 0;
  m_seen = 0;
  m_leadMsSum = m_leadMsMax = m_tapMsSum = m_tapMsMax = 0;
  return line;
}

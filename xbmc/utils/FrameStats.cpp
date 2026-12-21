/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FrameStats.h"

#ifdef HAVE_DEBUG_TOOLS

#include "ServiceBroker.h"
#include "guilib/GUIComponent.h"
#include "guilib/GUIWindowManager.h"
#include "utils/log.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <fmt/format.h>

namespace
{
using Phase = CFrameStats::Phase;
using Clock = std::chrono::steady_clock;

constexpr size_t PHASES = static_cast<size_t>(Phase::COUNT);
// Where a missed refresh is attributed when no main-thread phase overran
constexpr size_t GPU = PHASES;
constexpr size_t RING = 64;
constexpr auto WINDOW = std::chrono::seconds(10);

constexpr std::array<const char*, PHASES> NAMES = {
    "process.dispatch", "process.scripts",   "process.messages", "process.skin",
    "process.slow",     "framemove.input",   "framemove.external", "framemove.gui",
    "framemove.qtui",   "framemove.windows", "framemove.player", "render.begin",
    "render.gui",       "render.video",      "render.engine",    "render.end",
    "present.swap",     "present.fence",     "present.commit",   "present.wait",
    "present.sleep",    "clock",             "stats"};

//! KODI_FRAME_STATS=2: also a line per GUI frame shown
bool Trace()
{
  static const bool trace = []
  {
    const char* value = std::getenv("KODI_FRAME_STATS");
    return value && std::strcmp(value, "2") == 0;
  }();
  return trace;
}

// Waits for the GPU and the display (a blocking swap is the driver throttling to the GPU)
bool IsWait(size_t phase)
{
  return phase == static_cast<size_t>(Phase::PRESENT_SWAP) ||
         phase == static_cast<size_t>(Phase::PRESENT_FENCE) ||
         phase == static_cast<size_t>(Phase::PRESENT_COMMIT) ||
         phase == static_cast<size_t>(Phase::PRESENT_WAIT) ||
         phase == static_cast<size_t>(Phase::PRESENT_SLEEP);
}

double Ms(Clock::duration duration)
{
  return std::chrono::duration<double, std::milli>(duration).count();
}

struct Iteration
{
  uint64_t index{0};
  std::array<double, PHASES> ms{};
  double totalMs{0.0};
  //! The frame clock's time this iteration was processed with
  int64_t frameTimeNs{0};
  bool rendered{false};
  int depth{0};
  int commits{0};
  uint64_t commitSequence{0};

  // On the main thread: total time minus waits for the display and the GPU
  double MainMs() const
  {
    double wait = 0.0;
    for (size_t p = 0; p < PHASES; ++p)
      if (IsWait(p))
        wait += ms[p];
    return totalMs - wait;
  }
  size_t LongestMainPhase() const
  {
    size_t longest = 0;
    for (size_t p = 0; p < PHASES; ++p)
      if (!IsWait(p) && ms[p] > ms[longest])
        longest = p;
    return longest;
  }
};

struct State
{
  std::thread::id thread;
  Phase phase{Phase::CLOCK};
  Clock::time_point mark{Clock::now()};
  Clock::time_point start{mark};
  int depth{0};

  std::array<Iteration, RING> ring{};
  uint64_t index{0};
  int64_t nextFrameTimeNs{0};
  int64_t periodNs{16'666'667};
  bool vblank{false};

  // Commits waiting to be shown, by iteration; and those shown, for the end of the iteration
  std::deque<uint64_t> commits;
  std::vector<std::pair<uint64_t, uint64_t>> shown;

  struct Shown
  {
    bool valid{false};
    uint64_t sequence{0};
    uint64_t index{0};
    int64_t frameTimeNs{0};
    bool rendered{false};
  } last;
  //! GUI frames since the last one shown late
  unsigned sinceLate{2};

  // The current window
  Clock::time_point windowStart{mark};
  std::array<std::vector<float>, PHASES + 1> samples;
  unsigned iterations{0}, rendered{0}, presented{0}, missed{0};
  std::array<unsigned, PHASES + 1> causes{};
  unsigned steps{0}, equal{0}, late{0}, afterMiss{0}, zero{0}, twice{0}, other{0};

  Iteration& Current() { return ring[index % RING]; }
  const Iteration* Find(uint64_t i) const
  {
    return i <= index && index - i < RING ? &ring[i % RING] : nullptr;
  }
  bool OnThread()
  {
    if (thread == std::thread::id())
      thread = std::this_thread::get_id();
    return thread == std::this_thread::get_id();
  }
  void Close(Clock::time_point now)
  {
    Current().ms[static_cast<size_t>(phase)] += Ms(now - mark);
    mark = now;
  }

  void Evaluate(uint64_t i, uint64_t sequence);
  size_t Cause(const Iteration& it) const;
  void LogLong(const Iteration& it, int action, int message) const;
  void Report(Clock::time_point now);
};

State& GetState()
{
  static State state;
  return state;
}

size_t State::Cause(const Iteration& it) const
{
  // A main thread over its budget made the frame late, possibly the iteration before, which
  // started this one late. Otherwise the GPU or the commit did.
  const double budget = periodNs / 1e6;
  if (it.MainMs() > budget)
    return it.LongestMainPhase();
  if (const Iteration* before = it.index > 0 ? Find(it.index - 1) : nullptr;
      before && before->MainMs() > budget)
    return before->LongestMainPhase();
  return GPU;
}

void State::Evaluate(uint64_t i, uint64_t sequence)
{
  ++presented;
  const Iteration* it = Find(i);
  if (!it || !it->frameTimeNs)
  {
    last.valid = false;
    return;
  }
  // Consecutive GUI frames: the content was changing
  if (last.valid && it->rendered && last.rendered && i == last.index + 1)
  {
    const int64_t refreshes = static_cast<int64_t>(sequence - last.sequence);
    const double clock = static_cast<double>(it->frameTimeNs - last.frameTimeNs) / periodNs;
    ++steps;
    if (refreshes > 1)
    {
      missed += static_cast<unsigned>(refreshes - 1);
      causes[Cause(*it)] += static_cast<unsigned>(refreshes - 1);
    }
    // A frame shown late is known when the next but one is prepared: that one catches up.
    const bool afterLate = sinceLate < 2;
    sinceLate = refreshes > 1 ? 0 : sinceLate + 1;
    if (std::abs(clock - static_cast<double>(refreshes)) < 0.25)
      ++equal;
    else if (refreshes > 1)
      ++late;
    else if (afterLate)
      ++afterMiss;
    else if (clock < 0.5)
      ++zero;
    else if (clock >= 1.5 && clock < 2.5)
      ++twice;
    else
      ++other;
    if (Trace())
      CLog::Log(LOGINFO,
                "Frame stats: frame {} shown at vblank {}, {} refreshes after the last, clock "
                "step {:.3f} refreshes, main thread {:.1f} ms of {:.1f} ms",
                i, sequence, refreshes, clock, it->MainMs(), it->totalMs);
  }
  else
    sinceLate = 2;
  last = {true, sequence, i, it->frameTimeNs, it->rendered};
}

void State::LogLong(const Iteration& it, int action, int message) const
{
  int window = 0;
  if (CGUIComponent* gui = CServiceBroker::GetGUI())
    window = gui->GetWindowManager().GetActiveWindowOrDialog();
  std::string phases;
  for (size_t p = 0; p < PHASES; ++p)
    if (it.ms[p] >= 0.1)
      phases += fmt::format(" {} {:.1f}", NAMES[p], it.ms[p]);
  CLog::Log(LOGINFO,
            "Frame stats: long iteration {:.1f} ms ({:.2f} refreshes) from {:.3f} ms, depth {}, "
            "window {}, action {}, message {}, commits {}, vblank {}:{}",
            it.totalMs, it.totalMs * 1e6 / periodNs, Ms(start.time_since_epoch()), it.depth,
            window, action, message, it.commits, it.commitSequence, phases);
}

void State::Report(Clock::time_point now)
{
  const char* clock = std::getenv("KODI_FRAME_CLOCK");
  std::string causesText;
  for (size_t c = 0; c <= PHASES; ++c)
    if (causes[c])
      causesText += fmt::format("{}{} {}", causesText.empty() ? "" : ", ",
                                c == GPU ? "gpu/commit" : NAMES[c], causes[c]);
  CLog::Log(LOGINFO,
            "Frame stats: {:.1f} s at {:.3f} Hz, clock {} ({}): {} iterations, {} rendered, "
            "{} shown, {} refreshes missed between GUI frames{}{}{}",
            Ms(now - windowStart) / 1000.0, 1e9 / periodNs,
            clock && std::strcmp(clock, "legacy") == 0 ? "legacy" : "new",
            vblank ? "display vblank" : "own timing", iterations, rendered, presented, missed,
            causesText.empty() ? "" : " (", causesText, causesText.empty() ? "" : ")");
  CLog::Log(LOGINFO,
            "Frame stats: clock steps between GUI frames {}: equal to the display's {}, "
            "shown late {}, catching up after a late one {}, wrong with one refresh between: "
            "zero {}, double {}, other {}",
            steps, equal, late, afterMiss, zero, twice, other);

  std::string text;
  for (size_t p = 0; p <= PHASES; ++p)
  {
    std::vector<float>& values = samples[p];
    if (values.empty())
      continue;
    std::sort(values.begin(), values.end());
    const auto at = [&values](double q)
    { return values[std::min(values.size() - 1, static_cast<size_t>(q * values.size()))]; };
    if (p < PHASES && values.back() < 0.05f)
      continue;
    text += fmt::format(" | {} {:.2f}/{:.2f}/{:.2f}/{:.2f}", p == PHASES ? "total" : NAMES[p],
                        at(0.5), at(0.95), at(0.99), values.back());
  }
  CLog::Log(LOGINFO, "Frame stats: ms p50/p95/p99/max{}", text);

  windowStart = now;
  iterations = rendered = presented = missed = 0;
  causes = {};
  steps = equal = late = afterMiss = zero = twice = other = 0;
  for (auto& values : samples)
    values.clear();
}

} // namespace

const bool CFrameStats::s_enabled = []
{
  const char* value = std::getenv("KODI_FRAME_STATS");
  return value && (std::strcmp(value, "1") == 0 || std::strcmp(value, "2") == 0);
}();
std::atomic<int> CFrameStats::s_action{0};
std::atomic<int> CFrameStats::s_message{0};

void CFrameStats::DoEnter(Phase phase)
{
  State& state = GetState();
  if (!state.OnThread())
    return;
  state.Close(Clock::now());
  state.phase = phase;
}

void CFrameStats::Committed(uint64_t sequence)
{
  if (!s_enabled)
    return;
  State& state = GetState();
  if (!state.OnThread())
    return;
  Iteration& it = state.Current();
  ++it.commits;
  it.commitSequence = sequence;
  state.commits.push_back(it.index);
}

void CFrameStats::Flipped(uint64_t sequence)
{
  if (!s_enabled)
    return;
  State& state = GetState();
  if (!state.OnThread() || state.commits.empty())
    return;
  state.shown.emplace_back(state.commits.front(), sequence);
  state.commits.pop_front();
}

void CFrameStats::FrameEnd(bool rendered, int64_t frameTimeNs, int64_t periodNs, bool vblank)
{
  if (!s_enabled)
    return;
  State& state = GetState();
  if (!state.OnThread())
    return;
  const Clock::time_point now = Clock::now();
  state.Close(now);
  state.periodNs = periodNs > 0 ? periodNs : state.periodNs;
  state.vblank = vblank;

  Iteration& it = state.Current();
  it.totalMs = Ms(now - state.start);
  it.rendered = rendered;
  it.frameTimeNs = state.nextFrameTimeNs;
  state.nextFrameTimeNs = frameTimeNs;

  ++state.iterations;
  if (rendered)
    ++state.rendered;
  for (size_t p = 0; p < PHASES; ++p)
    state.samples[p].push_back(static_cast<float>(it.ms[p]));
  state.samples[PHASES].push_back(static_cast<float>(it.totalMs));
  state.phase = Phase::STATS;
  if (it.totalMs * 1e6 > 1.2 * state.periodNs)
    state.LogLong(it, s_action, s_message);

  for (const auto& [index, sequence] : state.shown)
    state.Evaluate(index, sequence);
  state.shown.clear();

  ++state.index;
  state.Current() = Iteration{};
  state.Current().index = state.index;
  state.Current().depth = state.depth;
  state.start = now;
  if (now - state.windowStart >= WINDOW)
    state.Report(now);
}

CFrameStats::CScope::CScope(Phase phase)
{
  if (!s_enabled || !GetState().OnThread())
    return;
  m_active = true;
  m_outer = GetState().phase;
  DoEnter(phase);
}

CFrameStats::CScope::~CScope()
{
  if (m_active)
    DoEnter(m_outer);
}

CFrameStats::CNest::CNest()
{
  if (!s_enabled || !GetState().OnThread())
    return;
  m_active = true;
  State& state = GetState();
  m_outer = state.phase;
  ++state.depth;
  state.Current().depth = std::max(state.Current().depth, state.depth);
}

CFrameStats::CNest::~CNest()
{
  if (!m_active)
    return;
  State& state = GetState();
  --state.depth;
  DoEnter(m_outer);
}

#endif

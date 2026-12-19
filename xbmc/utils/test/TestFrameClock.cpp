/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "utils/FrameClock.h"

#include <cstdint>
#include <optional>
#include <vector>

#include <gtest/gtest.h>

namespace
{
constexpr int64_t P60 = 16'683'350; // 59.94 Hz
constexpr int64_t P24 = 41'708'375; // 23.976 Hz
constexpr int64_t MS = 1'000'000;

// What the GBM window system reports: the vertical blank after the last one, or the one after
// that while a flip is queued.
int64_t VBlankTarget(int64_t nowNs, int64_t periodNs, bool queued)
{
  return (nowNs / periodNs + (queued ? 2 : 1)) * periodNs;
}

// Deterministic jitter in [-amplitude, amplitude]
class CJitter
{
public:
  int64_t Next(int64_t amplitude)
  {
    m_state = m_state * 6364136223846793005ULL + 1442695040888963407ULL;
    const double unit = static_cast<double>(m_state >> 11) / static_cast<double>(1ULL << 53);
    return static_cast<int64_t>((unit * 2.0 - 1.0) * amplitude);
  }

private:
  uint64_t m_state{12345};
};

struct CRecorder
{
  CFrameClock clock;
  std::vector<int64_t> steps;
  int64_t last{0};
  bool started{false};

  void Update(int64_t now, int64_t period, bool presented, std::optional<int64_t> target)
  {
    clock.Update(now, period, presented, target);
    if (started)
      steps.push_back(clock.GetTimeNs() - last);
    last = clock.GetTimeNs();
    started = true;
  }
};
} // namespace

TEST(TestFrameClock, VBlankStepsOnePeriodPerFrame)
{
  CRecorder r;
  // Async GUI presentation: each update follows a queued flip, shortly after a vertical blank.
  for (int k = 0; k < 2000; ++k)
  {
    const int64_t now = 1000 * P60 + k * P60 + 300'000;
    r.Update(now, P60, true, VBlankTarget(now, P60, true));
  }
  for (int64_t step : r.steps)
    EXPECT_EQ(P60, step);
}

TEST(TestFrameClock, VBlankMissedRefreshStepsTwoPeriods)
{
  CRecorder r;
  int64_t vblank = 1000 * P60;
  for (int k = 0; k < 100; ++k)
  {
    vblank += k == 50 ? 2 * P60 : P60;
    const int64_t now = vblank + 500'000;
    r.Update(now, P60, true, VBlankTarget(now, P60, true));
  }
  for (size_t i = 0; i < r.steps.size(); ++i)
    EXPECT_EQ(i == 49 ? 2 * P60 : P60, r.steps[i]) << "step " << i;
}

TEST(TestFrameClock, VBlankResumeAfterIdleStepsOnePeriod)
{
  // Idle at about 90 Hz, then animation whose first frame's work crosses a vertical blank, then
  // idle again, in every phase of the idle loop against the display.
  for (int64_t phase = 0; phase < P60; phase += P60 / 7)
  {
    CRecorder r;
    int64_t now = 1000 * P60 + phase;
    for (int k = 0; k < 50; ++k, now += 11 * MS)
      r.Update(now, P60, false, VBlankTarget(now, P60, false));
    int64_t prev = r.clock.GetTimeNs();

    // First frame: its commit is queued after the next vertical blank.
    now = (now / P60 + 1) * P60 + 2 * MS;
    r.Update(now, P60, true, VBlankTarget(now, P60, true));
    EXPECT_EQ(P60, r.clock.GetTimeNs() - prev);
    for (int k = 0; k < 30; ++k)
    {
      prev = r.clock.GetTimeNs();
      now = (now / P60 + 1) * P60 + 400'000;
      r.Update(now, P60, true, VBlankTarget(now, P60, true));
      EXPECT_EQ(P60, r.clock.GetTimeNs() - prev);
    }

    // Idle again: the clock returns to the display's time, never backwards and never ahead.
    for (int k = 0; k < 50; ++k, now += 11 * MS)
    {
      prev = r.clock.GetTimeNs();
      r.Update(now, P60, false, VBlankTarget(now, P60, false));
      EXPECT_GE(r.clock.GetTimeNs(), prev);
      EXPECT_LE(r.clock.GetTimeNs(), now + 2 * P60);
    }
    EXPECT_EQ(VBlankTarget(now - 11 * MS, P60, false), r.clock.GetTimeNs());
  }
}

TEST(TestFrameClock, VBlankFirstFrameShownLateStepsOnePeriod)
{
  // The GPU takes the first frame after a pause past a refresh: the second frame's commit waits
  // for its flip and is queued a refresh later than foreseen.
  CRecorder r;
  int64_t now = 1000 * P60 + 3 * MS;
  for (int k = 0; k < 20; ++k, now += 11 * MS)
    r.Update(now, P60, false, VBlankTarget(now, P60, false));
  int64_t vblank = (now / P60) * P60;
  const size_t first = r.steps.size();
  r.Update(vblank + 2 * MS, P60, true, vblank + 2 * P60);
  vblank += 2 * P60;
  for (int k = 0; k < 30; ++k, vblank += P60)
    r.Update(vblank + MS, P60, true, vblank + 2 * P60);
  for (size_t i = first; i < r.steps.size(); ++i)
    EXPECT_EQ(P60, r.steps[i]) << "step " << i;
}

TEST(TestFrameClock, VBlankRateSwitch)
{
  CRecorder r;
  int64_t vblank = 1000 * P60;
  for (int k = 0; k < 100; ++k)
  {
    vblank += P60;
    r.Update(vblank + MS, P60, true, VBlankTarget(vblank + MS, P60, true));
  }
  // A modeset to 23.976 Hz: a dark gap, then a display with another period and phase.
  int64_t now = vblank + 700 * MS;
  r.Update(now, P24, false, std::nullopt);
  const size_t first = r.steps.size();
  vblank = now + 13 * MS;
  for (int k = 0; k < 100; ++k)
  {
    vblank += P24;
    r.Update(vblank + MS, P24, true, vblank + 2 * P24);
  }
  for (size_t i = 0; i < r.steps.size(); ++i)
    EXPECT_GE(r.steps[i], 0);
  for (size_t i = first + 2; i < r.steps.size(); ++i)
    EXPECT_EQ(P24, r.steps[i]) << "step " << i;
}

TEST(TestFrameClock, FallbackJitterChangesNoStep)
{
  // Presented frames paced by a display the clock cannot see, after a pause, at an unknown
  // phase: small jitter changes no step at all, and jitter up to 0.3 of a period makes no
  // frame step zero or two periods.
  CJitter jitter;
  for (int64_t phase = 0; phase < P60; phase += P60 / 5)
  {
    for (int64_t amplitude : {P60 / 40, 3 * P60 / 10})
    {
      CRecorder r;
      int64_t now = 1000 * P60 + phase;
      for (int k = 0; k < 40; ++k, now += 10 * MS)
        r.Update(now, P60, false, std::nullopt);
      const size_t first = r.steps.size();
      const int64_t base = now + 7 * MS;
      for (int k = 0; k < 5000; ++k)
        r.Update(base + k * P60 + jitter.Next(amplitude), P60, true, std::nullopt);
      for (size_t i = first; i < r.steps.size(); ++i)
      {
        if (amplitude < P60 / 32)
          EXPECT_EQ(P60, r.steps[i]) << "step " << i;
        else
        {
          EXPECT_GT(r.steps[i], P60 / 2) << "step " << i;
          EXPECT_LT(r.steps[i], 3 * P60 / 2) << "step " << i;
        }
      }
    }
  }
}

TEST(TestFrameClock, FallbackMissedRefreshStepsTwoPeriods)
{
  CRecorder r;
  int64_t now = 1000 * P60;
  r.Update(now, P60, false, std::nullopt);
  for (int k = 0; k < 100; ++k)
  {
    now += k == 60 ? 2 * P60 : P60;
    r.Update(now, P60, true, std::nullopt);
  }
  for (size_t i = 1; i < r.steps.size(); ++i)
    EXPECT_EQ(i == 60 ? 2 * P60 : P60, r.steps[i]) << "step " << i;
}

TEST(TestFrameClock, FallbackIdleFollowsWallTime)
{
  // The old clock's case: idle at about 90 Hz must neither stall nor run ahead.
  CRecorder r;
  const int64_t start = 1000 * P60;
  int64_t now = start;
  for (int k = 0; k < 900; ++k, now += 11 * MS)
  {
    r.Update(now, P60, false, std::nullopt);
    EXPECT_LE(r.clock.GetTimeNs(), now + 3 * P60 / 2);
    EXPECT_GE(r.clock.GetTimeNs(), now + P60 / 2);
  }
  for (int64_t step : r.steps)
    EXPECT_GE(step, 0);
}

TEST(TestFrameClock, FallbackRateSwitch)
{
  CRecorder r;
  int64_t now = 1000 * P60;
  for (int k = 0; k < 50; ++k, now += P60)
    r.Update(now, P60, true, std::nullopt);
  now += 500 * MS;
  r.Update(now, P24, false, std::nullopt);
  const size_t first = r.steps.size();
  for (int k = 0; k < 50; ++k)
  {
    now += P24;
    r.Update(now, P24, true, std::nullopt);
  }
  for (size_t i = 0; i < r.steps.size(); ++i)
    EXPECT_GE(r.steps[i], 0);
  for (size_t i = first + 1; i < r.steps.size(); ++i)
    EXPECT_EQ(P24, r.steps[i]) << "step " << i;
}

TEST(TestFrameClock, CounterLostAndRegainedNeverGoesBack)
{
  CRecorder r;
  int64_t now = 1000 * P60;
  for (int k = 0; k < 300; ++k, now += P60)
  {
    const bool counter = k < 100 || k >= 200;
    r.Update(now + MS, P60, true,
             counter ? std::optional<int64_t>(VBlankTarget(now + MS, P60, true)) : std::nullopt);
  }
  for (int64_t step : r.steps)
  {
    EXPECT_GE(step, 0);
    EXPECT_LE(step, 3 * P60);
  }
}

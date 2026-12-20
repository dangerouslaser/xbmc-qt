/*
 *  Copyright (C) 2005-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "TimeUtils.h"

#include "ServiceBroker.h"
#include "XBDateTime.h"
#include "utils/FrameClock.h"
#include "utils/FrameStats.h"
#include "utils/log.h"
#include "windowing/GraphicContext.h"
#include "windowing/WinSystem.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <optional>

#if defined(TARGET_DARWIN)
#include <mach/mach_time.h>
#include <CoreVideo/CVHostTime.h>
#elif defined(TARGET_WINDOWS)
#include <windows.h>
#else
#include <time.h>
#endif

namespace
{
auto startTime = std::chrono::steady_clock::now();
CFrameClock frameClock;

int64_t SteadyNs(std::chrono::steady_clock::time_point time)
{
  return std::chrono::duration_cast<std::chrono::nanoseconds>(time.time_since_epoch()).count();
}

//! KODI_FRAME_CLOCK=legacy: the clock as it was; =time: the new one without the display's
//! counter. For comparing them with KODI_FRAME_STATS.
bool ClockIs([[maybe_unused]] const char* name)
{
#ifdef HAVE_DEBUG_TOOLS
  const char* value = std::getenv("KODI_FRAME_CLOCK");
  return value && std::strcmp(value, name) == 0;
#else
  return false;
#endif
}
bool LegacyClock()
{
  static const bool legacy = ClockIs("legacy");
  return legacy;
}
bool TimedClock()
{
  static const bool timed = ClockIs("time");
  return timed;
}
} // namespace

int64_t CurrentHostCounter(void)
{
#if defined(TARGET_DARWIN)
  return( (int64_t)CVGetCurrentHostTime() );
#elif defined(TARGET_WINDOWS)
  LARGE_INTEGER PerformanceCount;
  QueryPerformanceCounter(&PerformanceCount);
  return( (int64_t)PerformanceCount.QuadPart );
#else
  struct timespec now = {};
#if !defined(CLOCK_MONOTONIC_RAW) || defined(TARGET_ANDROID) || defined(TARGET_WASM)
  clock_gettime(CLOCK_MONOTONIC, &now);
#else
  clock_gettime(CLOCK_MONOTONIC_RAW, &now);
#endif
  return ((int64_t)now.tv_sec * 1000000000L) + now.tv_nsec;
#endif
}

int64_t CurrentHostFrequency(void)
{
#if defined(TARGET_DARWIN)
  return( (int64_t)CVGetHostClockFrequency() );
#elif defined(TARGET_WINDOWS)
  LARGE_INTEGER Frequency;
  QueryPerformanceFrequency(&Frequency);
  return( (int64_t)Frequency.QuadPart );
#else
  return( (int64_t)1000000000L );
#endif
}

unsigned int CTimeUtils::frameTime = 0;

void CTimeUtils::UpdateFrameTime(bool flip)
{
  CFrameStats::Enter(CFrameStats::Phase::CLOCK);
  CWinSystemBase* winSystem = CServiceBroker::GetWinSystem();
  auto now = std::chrono::steady_clock::now();

  int64_t targetNs = 0;
  int64_t periodNs = 0;
  const bool vblank = winSystem->GetNextPresentation(targetNs, periodNs) && !TimedClock();
  if (!vblank)
  {
    const float fps = winSystem->GetGfxContext().GetFPS();
    periodNs = fps > 0.0f ? std::llround(1e9 / static_cast<double>(fps)) : 16'666'667;
  }
  static std::optional<bool> source;
  if (source != vblank)
  {
    source = vblank;
    CLog::Log(LOGINFO, "Frame clock: {} ({:.3f} Hz)",
              vblank ? "following the display's vertical blanks"
                     : "no vertical blank counter, timing frames itself",
              1e9 / periodNs);
  }

  int64_t frameTimeNs;
  if (LegacyClock())
  {
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(now - startTime);

    unsigned int currentTime = duration.count();
    unsigned int last = frameTime;
    while (frameTime < currentTime)
    {
      frameTime += (unsigned int)(1000 / winSystem->GetGfxContext().GetFPS());
      // observe wrap around
      if (frameTime < last)
        break;
    }
    frameTimeNs = SteadyNs(startTime) + int64_t{frameTime} * 1'000'000;
  }
  else
  {
    frameClock.Update(SteadyNs(now), periodNs, flip,
                      vblank ? std::optional<int64_t>(targetNs) : std::nullopt);
    frameTimeNs = frameClock.GetTimeNs();
    // Guilib and Qt animate in whole milliseconds: rounded, the error stays below half of one.
    frameTime = static_cast<unsigned int>(
        std::max<int64_t>(0, std::llround((frameTimeNs - SteadyNs(startTime)) / 1e6)));
  }
  CFrameStats::FrameEnd(flip, frameTimeNs, periodNs, vblank);
}

unsigned int CTimeUtils::GetFrameTime()
{
  return frameTime;
}

CDateTime CTimeUtils::GetLocalTime(time_t time)
{
  CDateTime result;

  tm *local;
#ifdef HAVE_LOCALTIME_R
  tm res = {};
  local = localtime_r(&time, &res); // Conversion to local time
#else
  local = localtime(&time); // Conversion to local time
#endif
  /*
   * Microsoft implementation of localtime returns NULL if on or before epoch.
   * http://msdn.microsoft.com/en-us/library/bf12f0hc(VS.80).aspx
   */
  if (local)
    result = *local;
  else
    result = time; // Use the original time as close enough.

  return result;
}

std::string CTimeUtils::WithoutSeconds(const std::string& hhmmss)
{
  return hhmmss.substr(0, 5);
}

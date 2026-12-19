/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FrameClock.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

void CFrameClock::Update(int64_t nowNs,
                         int64_t periodNs,
                         bool presented,
                         std::optional<int64_t> targetNs)
{
  const bool resume = m_started && presented && !m_presented;
  int64_t target;
  if (targetNs)
  {
    target = *targetNs;
    m_grid.reset();
  }
  else
    target = GridTarget(nowNs, periodNs, resume);

  if (!m_started)
  {
    m_started = true;
    m_time = target;
    m_presented = presented;
    return;
  }

  if (!presented)
  {
    // Nothing changed on screen: the clock can return to the display's time unseen.
    m_offset = 0;
    m_starting = 0;
  }
  else if (resume)
    m_starting = 2;

  if (presented && m_starting > 0)
  {
    // The first frame after a pause was given its time before anyone knew when it would be
    // shown: its work, on the CPU and the GPU, may take it past a refresh, which is only known
    // once its successor is committed. Its successors are shown a refresh apart, so each is
    // drawn one period later; the difference is kept until the next pause. A longer delay is a
    // stall, which animation catches up with as usual.
    --m_starting;
    const int64_t offset = m_time + periodNs - target;
    m_offset = std::abs(offset) <= 2 * periodNs ? offset : 0;
  }
  m_time = std::max(m_time, target + m_offset);
  m_presented = presented;
}

int64_t CFrameClock::GridTarget(int64_t nowNs, int64_t periodNs, bool recentre)
{
  if (!m_grid || periodNs != m_gridPeriod || recentre)
  {
    m_grid = nowNs;
    m_gridPeriod = periodNs;
    m_gridSamples = 0;
  }
  else
  {
    const double refreshes = static_cast<double>(nowNs - *m_grid) / periodNs;
    *m_grid += std::max<int64_t>(0, std::llround(refreshes)) * periodNs;
    // Centre the grid on the calls: the mean of the first ones, then slowly, to follow drift.
    // Within a dead band it is left alone, so that small jitter changes no step.
    m_gridSamples = std::min(m_gridSamples + 1, 31);
    const int64_t error = nowNs - *m_grid;
    const int64_t band = periodNs / 16;
    if (error > band)
      *m_grid += (error - band) / (m_gridSamples + 1);
    else if (error < -band)
      *m_grid += (error + band) / (m_gridSamples + 1);
  }
  // The frame being prepared now is shown about one refresh later.
  return *m_grid + periodNs;
}

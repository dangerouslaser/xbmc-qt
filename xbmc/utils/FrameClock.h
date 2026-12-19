/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <cstdint>
#include <optional>

/*!
 * \brief The time GUI animation is drawn for: when the frame being prepared is expected on screen
 *
 * Updated once per main-loop iteration, after presentation. Between presented frames it advances
 * by whole refresh periods: one per frame, more after a missed refresh. With the display's
 * vertical blank counter it follows the display. Without one it keeps its own grid of refreshes,
 * centred on the times it is updated at, so that jitter in those times changes no step.
 *
 * All times are nanoseconds on one monotonic clock.
 */
class CFrameClock
{
public:
  /*!
   * \param nowNs the time of the call
   * \param periodNs the refresh period
   * \param presented this iteration presented a new GUI frame
   * \param targetNs from the display's counter: the vertical blank the next frame can be shown at
   */
  void Update(int64_t nowNs, int64_t periodNs, bool presented, std::optional<int64_t> targetNs);

  int64_t GetTimeNs() const { return m_time; }

private:
  int64_t GridTarget(int64_t nowNs, int64_t periodNs, bool recentre);

  bool m_started{false};
  int64_t m_time{0};
  //! Added to the display's time while frames are presented in a row (see Update)
  int64_t m_offset{0};
  bool m_presented{false};
  //! Frames after a pause whose step is still one period whatever the display says
  int m_starting{0};
  //! Without a counter: the refresh the last call belonged to
  std::optional<int64_t> m_grid;
  int64_t m_gridPeriod{0};
  int m_gridSamples{0};
};

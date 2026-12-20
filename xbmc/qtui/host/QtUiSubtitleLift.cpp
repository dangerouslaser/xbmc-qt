/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiSubtitleLift.h"

#include <algorithm>
#include <utility>

namespace KODI::QTUI
{

std::optional<int> CSubtitleLift::Update(const Frame& frame)
{
  // Moved by someone else while lifted (a new item, a resolution change): that is where they
  // are now.
  if (m_lifted && frame.position != *m_lifted)
  {
    m_base = frame.position;
    m_lifted.reset();
  }

  const bool want =
      frame.limit && frame.panelUp && !frame.calibrating && frame.playing && frame.movable;
  if (want)
  {
    const int base = m_lifted ? m_base : frame.position;
    // only ever up
    const int target = std::min(base, *frame.limit);
    if (m_lifted && target == *m_lifted)
      return {};
    m_base = base;
    m_lifted = target;
    return target == frame.position ? std::nullopt : std::optional<int>(target);
  }

  if (!m_lifted)
    return {};
  const int lifted = *std::exchange(m_lifted, std::nullopt);
  return lifted == m_base ? std::nullopt : std::optional<int>(m_base);
}

} // namespace KODI::QTUI

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <optional>

namespace KODI::QTUI
{

/*!
 * \brief Subtitles moved up out of the way of the OSD or the seek bar while one is up, and put
 * back where they were on every way out. Positions are the player's subtitle vertical position
 * (screen pixels, larger is lower); nothing here is ever saved.
 */
class CSubtitleLift
{
public:
  struct Frame
  {
    //! Highest position the subtitles may take while lifted, or none.
    std::optional<int> limit;
    //! The OSD or the seek bar is up.
    bool panelUp{false};
    //! The subtitle calibration is open: it must see the position as the user left it.
    bool calibrating{false};
    bool playing{false};
    //! Subtitles are shown and the alignment lets their position be moved.
    bool movable{false};
    //! The player's position now.
    int position{0};
  };

  //! What the position must be set to this frame, if anything.
  std::optional<int> Update(const Frame& frame);

  bool Lifted() const { return m_lifted.has_value(); }

private:
  //! Where the subtitles were before the lift.
  int m_base{0};
  //! The position set while lifted.
  std::optional<int> m_lifted;
};

} // namespace KODI::QTUI

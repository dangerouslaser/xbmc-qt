/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>

namespace KODI::QTUI
{

/*!
 * \brief What the scene asked of Kodi, run on Kodi's thread in the order it was asked. Each task
 * comes with a message on Kodi's queue; a message runs the task at the front once it is due.
 * Frames are counted by the owner and passed in, as is whether Kodi runs a nested loop.
 */
class CTasks
{
public:
  /*!
   * \param frame the first frame it may run in
   * \param window it acts through a media window: not inside one of Kodi's nested loops
   * \param now a move: RunMoves() runs it
   * The owner sends a message for it.
   */
  void Post(std::function<void()> task, uint64_t frame, bool window, bool now);
  //! A task's message: runs the task at the front if it is due.
  void Next(uint64_t frame, bool nested);
  //! Runs the moves at the front that are due; held work in front of them stops it.
  void RunMoves(uint64_t frame, bool nested);
  //! Once a frame: true when held tasks are due and need a message again, sent by the owner.
  bool WantMessage(uint64_t frame, bool nested);
  void Clear() { m_tasks.clear(); }

private:
  struct Task
  {
    std::function<void()> run;
    uint64_t frame; //!< runs once this frame has been presented
    bool window; //!< acts through a window: not inside one of Kodi's nested loops
    bool now; //!< a move: runs as soon as it may
  };
  bool FrontReady(uint64_t frame, bool nested) const;
  void RunFront();

  std::deque<Task> m_tasks;
  size_t m_messages{0}; //!< messages on their way
};

} // namespace KODI::QTUI

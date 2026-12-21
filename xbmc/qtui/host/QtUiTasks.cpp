/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiTasks.h"

#include <utility>

namespace KODI::QTUI
{

void CTasks::Post(std::function<void()> task, uint64_t frame, bool window, bool now)
{
  m_tasks.push_back({std::move(task), frame, window, now});
  // a message per task keeps them in order with the built-ins posted around them
  ++m_messages;
}

void CTasks::Next(uint64_t frame, bool nested)
{
  // dropped with the skin that posted them
  if (m_messages > 0)
    --m_messages;
  // held back: WantMessage() asks again
  if (FrontReady(frame, nested))
    RunFront();
}

void CTasks::RunMoves(uint64_t frame, bool nested)
{
  // their messages find them gone and are dropped
  while (!m_tasks.empty() && m_tasks.front().now && FrontReady(frame, nested))
    RunFront();
}

bool CTasks::WantMessage(uint64_t frame, bool nested)
{
  if (m_messages >= m_tasks.size() || !FrontReady(frame, nested))
    return false;
  ++m_messages;
  return true;
}

bool CTasks::FrontReady(uint64_t frame, bool nested) const
{
  if (m_tasks.empty())
    return false;
  const Task& task = m_tasks.front();
  return frame >= task.frame && !(task.window && nested);
}

void CTasks::RunFront()
{
  const std::function<void()> task = std::move(m_tasks.front().run);
  m_tasks.pop_front();
  task();
}

} // namespace KODI::QTUI

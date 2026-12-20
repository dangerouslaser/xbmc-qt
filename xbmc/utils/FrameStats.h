/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <atomic>
#include <cstdint>

/*!
 * \brief KODI_FRAME_STATS=1: where the main loop's time goes, and how its frames meet the display
 *
 * The main thread marks the boundaries of the phases of an iteration; the time from one mark to
 * the next is the phase's. An iteration runs from one frame clock update to the next. Logged:
 * every iteration longer than 1.2 refreshes with its phases, and every 10 s the percentiles of
 * each phase, the refreshes missed between consecutive GUI frames with what caused them, and the
 * frame clock's steps against the display's.
 *
 * Without the variable each call is a test of a constant; built without ENABLE_DEBUG_TOOLS, each
 * call does nothing.
 */
class CFrameStats
{
public:
  enum class Phase : uint8_t
  {
    PROCESS_DISPATCH,
    PROCESS_SCRIPTS,
    PROCESS_MESSAGES,
    PROCESS_SKIN,
    PROCESS_SLOW,
    FRAMEMOVE_INPUT,
    FRAMEMOVE_EXTERNAL,
    FRAMEMOVE_GUI,
    FRAMEMOVE_QTUI,
    FRAMEMOVE_WINDOWS,
    FRAMEMOVE_PLAYER,
    RENDER_BEGIN,
    RENDER_GUI,
    RENDER_VIDEO,
    RENDER_ENGINE,
    RENDER_END,
    PRESENT_SWAP,
    PRESENT_FENCE,
    PRESENT_COMMIT,
    PRESENT_WAIT,
    PRESENT_SLEEP,
    CLOCK,
    //! This class's own logging
    STATS,
    COUNT
  };

#ifdef HAVE_DEBUG_TOOLS
  static bool Enabled() { return s_enabled; }

  //! The current phase ends and this one begins
  static void Enter(Phase phase)
  {
    if (s_enabled)
      DoEnter(phase);
  }
  static void Action(int id)
  {
    if (s_enabled)
      s_action = id;
  }
  static void Message(int id)
  {
    if (s_enabled)
      s_message = id;
  }

  //! A commit to the display, with the vertical blank count just after it
  static void Committed(uint64_t sequence);
  //! The oldest commit not yet reported here was shown at this vertical blank
  static void Flipped(uint64_t sequence);
  /*!
   * \brief The end of an iteration
   * \param rendered it drew a GUI frame
   * \param frameTimeNs the frame clock's time for the next iteration (steady clock)
   */
  static void FrameEnd(bool rendered, int64_t frameTimeNs, int64_t periodNs, bool vblank);

  //! A phase inside another, which resumes at the end of the scope
  class CScope
  {
  public:
    explicit CScope(Phase phase);
    ~CScope();
    CScope(const CScope&) = delete;
    CScope& operator=(const CScope&) = delete;

  private:
    Phase m_outer{Phase::CLOCK};
    bool m_active{false};
  };

  //! A render loop run inside a handler (CGUIWindowManager::ProcessRenderLoop)
  class CNest
  {
  public:
    CNest();
    ~CNest();
    CNest(const CNest&) = delete;
    CNest& operator=(const CNest&) = delete;

  private:
    Phase m_outer{Phase::CLOCK};
    bool m_active{false};
  };

private:
  static void DoEnter(Phase phase);

  static const bool s_enabled;
  static std::atomic<int> s_action;
  static std::atomic<int> s_message;
#else
  static constexpr bool Enabled() { return false; }
  static void Enter(Phase) {}
  static void Action(int) {}
  static void Message(int) {}
  static void Committed(uint64_t) {}
  static void Flipped(uint64_t) {}
  static void FrameEnd(bool, int64_t, int64_t, bool) {}

  class CScope
  {
  public:
    explicit CScope(Phase) {}
    CScope(const CScope&) = delete;
    CScope& operator=(const CScope&) = delete;
  };

  class CNest
  {
  public:
    CNest() {}
    CNest(const CNest&) = delete;
    CNest& operator=(const CNest&) = delete;
  };
#endif
};

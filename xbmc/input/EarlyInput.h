/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <cstdint>

class CKey;
struct XBMC_Event;

namespace KODI::INPUT
{

/*!
 * \brief Sees keys before the main loop does: as they enter the application port or the CEC
 * queue, each with a sequence number, and again when the main loop handles them.
 *
 * None is set unless a user interface can answer keys on a thread of its own; the taps then do
 * nothing but read the pointer. A key the user interface answered early is not delivered again by
 * the main loop.
 */
class IEarlyInput
{
public:
  virtual ~IEarlyInput() = default;

  /*!
   * \brief Any thread, in the port's order: an XBMC_KEYDOWN, XBMC_KEYUP or XBMC_BUTTON event.
   * \return false if it takes no keys now: the main loop then handles the key without \p seq
   */
  virtual bool OnPortKey(uint64_t seq, const XBMC_Event& event) = 0;
  //! Any thread, in the CEC queue's order: a CEC key. As OnPortKey().
  virtual bool OnCecKey(uint64_t seq, const CKey& key) = 0;
  //! Main thread: the main loop begins (\p done false) and ends handling the key \p seq.
  virtual void OnMainKey(uint64_t seq, bool done) = 0;
  /*!
   * \brief Main thread: the key being handled is about to go to window \p windowId.
   * \return true if it was answered early for another window: it applies to what was on screen
   * when it was pressed, and goes nowhere now
   */
  virtual bool AnsweredElsewhere(int windowId) = 0;
};

//! Main thread: from now on keys go to \p early as well. It must outlive the process's input
//! threads, and the main loop's handling of the keys it took.
void SetEarlyInput(IEarlyInput* early);
//! Any thread.
IEarlyInput* GetEarlyInput();
//! Any thread: the next key's sequence number, from 1.
uint64_t NextEarlySeq();

} // namespace KODI::INPUT

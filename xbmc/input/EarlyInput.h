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
 * nothing but read the pointer.
 */
class IEarlyInput
{
public:
  virtual ~IEarlyInput() = default;

  //! Any thread, in the port's order: an XBMC_KEYDOWN, XBMC_KEYUP or XBMC_BUTTON event.
  virtual void OnPortKey(uint64_t seq, const XBMC_Event& event) = 0;
  //! Any thread, in the CEC queue's order: a CEC key.
  virtual void OnCecKey(uint64_t seq, const CKey& key) = 0;
  //! Main thread: the main loop begins (\p done false) and ends handling the key \p seq.
  virtual void OnMainKey(uint64_t seq, bool done) = 0;
};

//! Main thread: from now on keys go to \p early as well; nullptr for none. It must outlive the
//! process's input threads.
void SetEarlyInput(IEarlyInput* early);
//! Any thread.
IEarlyInput* GetEarlyInput();
//! Any thread: the next key's sequence number, from 1.
uint64_t NextEarlySeq();

} // namespace KODI::INPUT

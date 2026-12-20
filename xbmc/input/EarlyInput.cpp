/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "EarlyInput.h"

#include <atomic>

namespace
{
std::atomic<KODI::INPUT::IEarlyInput*> g_early{nullptr};
std::atomic<uint64_t> g_seq{0};
} // namespace

void KODI::INPUT::SetEarlyInput(IEarlyInput* early)
{
  g_early.store(early, std::memory_order_release);
}

KODI::INPUT::IEarlyInput* KODI::INPUT::GetEarlyInput()
{
  return g_early.load(std::memory_order_acquire);
}

uint64_t KODI::INPUT::NextEarlySeq()
{
  return g_seq.fetch_add(1, std::memory_order_relaxed) + 1;
}

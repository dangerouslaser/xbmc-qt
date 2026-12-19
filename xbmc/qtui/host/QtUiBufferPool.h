/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "QtUiBuffer.h"

#include <functional>
#include <memory>
#include <mutex>
#include <vector>

namespace KODI::QTUI
{

//! A buffer's dma-buf; freed (fds closed, \p free run) when the last reference goes.
struct SBufferMemory
{
  BufferInfo info;
  std::function<void()> free;

  SBufferMemory() = default;
  SBufferMemory(const SBufferMemory&) = delete;
  SBufferMemory& operator=(const SBufferMemory&) = delete;
  ~SBufferMemory();
};

struct SBufferSlot
{
  std::shared_ptr<SBufferMemory> memory;
  int holds{0};
  uint64_t serial{0}; //!< the frame it holds; 0: none
  int fence{-1}; //!< that frame's render-done sync file, -1: signalled
  bool drawing{false};
};

/*!
 * \brief The buffers the host draws into and the holds consumers have on them, shared by the
 * drawing thread and any thread that acquires buffers.
 */
class CBufferPool : public std::enable_shared_from_this<CBufferPool>
{
public:
  ~CBufferPool();

  //! Replace the buffers; old ones are freed once no handle holds them.
  void Reset(std::vector<std::shared_ptr<SBufferMemory>> buffers);

  /*!
   * \brief Choose a buffer to draw into among those nobody holds: one whose readers are done
   * (\p idle) before one still read, then one other than the newest frame (AcquireBuffer()
   * cannot give that while it is drawn over), then the oldest.
   * \return its index, or -1 if every buffer is held
   */
  int BeginDraw(const std::function<bool(const SBufferMemory&)>& idle);

  //! The buffer's draw ended; with \p drawn it holds frame \p fence, which the pool now owns.
  void EndDraw(int index, bool drawn, int fence);

  //! The newest drawn frame, held.
  CQtUiBuffer Acquire();

  std::shared_ptr<SBufferMemory> Memory(int index) const;
  int Count() const;
  //! Whether BeginDraw() would find a buffer.
  bool HasFree() const;

  //! Called on the releasing thread whenever a hold is released; once this returns with
  //! nullptr, no more.
  void SetOnRelease(std::function<void()> onRelease);

private:
  friend struct SBufferHold;

  mutable std::mutex m_mutex;
  std::vector<std::shared_ptr<SBufferSlot>> m_slots;
  uint64_t m_serial{0};
  std::mutex m_releaseMutex;
  std::function<void()> m_onRelease;
};

struct SBufferHold
{
  std::shared_ptr<CBufferPool> pool;
  std::shared_ptr<SBufferSlot> slot;
  std::shared_ptr<SBufferMemory> memory;
  uint64_t serial{0};
  int fence{-1};

  ~SBufferHold();
};

} // namespace KODI::QTUI

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiBufferPool.h"

#include <algorithm>
#include <tuple>
#include <vector>

#include <fcntl.h>
#include <linux/sync_file.h>
#include <sys/ioctl.h>
#include <unistd.h>

using namespace KODI::QTUI;

namespace
{

const BufferInfo NO_BUFFER{};

int Dup(int fd)
{
  return fd >= 0 ? fcntl(fd, F_DUPFD_CLOEXEC, 0) : -1;
}

} // namespace

SBufferMemory::~SBufferMemory()
{
  for (uint32_t i = 0; i < info.planeCount; ++i)
  {
    if (info.planes[i].fd >= 0)
      close(info.planes[i].fd);
  }
  if (free)
    free();
}

SBufferHold::~SBufferHold()
{
  {
    std::lock_guard lock(pool->m_mutex);
    --slot->holds;
  }
  if (fence >= 0)
    close(fence);
  std::lock_guard lock(pool->m_releaseMutex);
  if (pool->m_onRelease)
    pool->m_onRelease();
}

CBufferPool::~CBufferPool()
{
  for (auto& slot : m_slots)
  {
    if (slot->fence >= 0)
      close(slot->fence);
  }
}

void CBufferPool::Reset(std::vector<std::shared_ptr<SBufferMemory>> buffers)
{
  std::vector<std::shared_ptr<SBufferSlot>> old;
  {
    std::lock_guard lock(m_mutex);
    old.swap(m_slots);
    for (auto& memory : buffers)
    {
      auto slot = std::make_shared<SBufferSlot>();
      slot->memory = std::move(memory);
      m_slots.push_back(std::move(slot));
    }
  }
  // Held slots stay alive in their holds; their fences are copies.
  for (auto& slot : old)
  {
    if (slot->fence >= 0)
      close(slot->fence);
    slot->fence = -1;
  }
}

int CBufferPool::BeginDraw(const std::function<bool(const SBufferMemory&)>& idle)
{
  std::lock_guard lock(m_mutex);
  int newest = -1;
  for (int i = 0; i < static_cast<int>(m_slots.size()); ++i)
  {
    if (m_slots[i]->serial > 0 && (newest < 0 || m_slots[i]->serial > m_slots[newest]->serial))
      newest = i;
  }

  int best = -1;
  std::tuple<bool, bool, uint64_t> bestKey;
  for (int i = 0; i < static_cast<int>(m_slots.size()); ++i)
  {
    const SBufferSlot& s = *m_slots[i];
    if (s.holds > 0 || s.drawing)
      continue;
    const std::tuple<bool, bool, uint64_t> key{!idle(*s.memory), i == newest, s.serial};
    if (best < 0 || key < bestKey)
    {
      best = i;
      bestKey = key;
    }
  }
  if (best >= 0)
    m_slots[best]->drawing = true;
  return best;
}

void CBufferPool::EndDraw(int index, bool drawn, int fence)
{
  std::lock_guard lock(m_mutex);
  SBufferSlot& s = *m_slots[index];
  s.drawing = false;
  if (s.fence >= 0)
    close(s.fence);
  s.fence = -1;
  if (drawn)
  {
    s.serial = ++m_serial;
    s.fence = fence;
  }
  else
  {
    // Whatever it held was overwritten, or may have been.
    s.serial = 0;
    if (fence >= 0)
      close(fence);
  }
}

CQtUiBuffer CBufferPool::Acquire()
{
  std::lock_guard lock(m_mutex);
  std::shared_ptr<SBufferSlot> newest;
  for (auto& slot : m_slots)
  {
    if (!slot->drawing && slot->serial > 0 && (!newest || slot->serial > newest->serial))
      newest = slot;
  }
  if (!newest)
    return {};
  ++newest->holds;
  auto hold = std::make_shared<SBufferHold>();
  hold->pool = shared_from_this();
  hold->slot = newest;
  hold->memory = newest->memory;
  hold->serial = newest->serial;
  hold->fence = Dup(newest->fence);
  return CQtUiBuffer(std::move(hold));
}

std::shared_ptr<SBufferMemory> CBufferPool::Memory(int index) const
{
  std::lock_guard lock(m_mutex);
  return m_slots[index]->memory;
}

int CBufferPool::Count() const
{
  std::lock_guard lock(m_mutex);
  return static_cast<int>(m_slots.size());
}

bool CBufferPool::HasFree() const
{
  std::lock_guard lock(m_mutex);
  return std::ranges::any_of(m_slots, [](const auto& slot)
                             { return slot->holds == 0 && !slot->drawing; });
}

void CBufferPool::SetOnRelease(std::function<void()> onRelease)
{
  std::lock_guard lock(m_releaseMutex);
  m_onRelease = std::move(onRelease);
}

// CQtUiBuffer

CQtUiBuffer::CQtUiBuffer() = default;
CQtUiBuffer::~CQtUiBuffer() = default;
CQtUiBuffer::CQtUiBuffer(const CQtUiBuffer& other) = default;
CQtUiBuffer::CQtUiBuffer(CQtUiBuffer&& other) noexcept = default;
CQtUiBuffer& CQtUiBuffer::operator=(const CQtUiBuffer& other) = default;
CQtUiBuffer& CQtUiBuffer::operator=(CQtUiBuffer&& other) noexcept = default;

CQtUiBuffer::CQtUiBuffer(std::shared_ptr<SBufferHold> hold) : m_hold(std::move(hold))
{
}

const BufferInfo& CQtUiBuffer::Info() const
{
  return m_hold ? m_hold->memory->info : NO_BUFFER;
}

uint64_t CQtUiBuffer::Serial() const
{
  return m_hold ? m_hold->serial : 0;
}

int CQtUiBuffer::DupFence() const
{
  return m_hold ? Dup(m_hold->fence) : -1;
}

void CQtUiBuffer::Reset()
{
  m_hold.reset();
}

int64_t KODI::QTUI::SignalledAtNs(int syncFile)
{
  sync_file_info info{};
  if (syncFile < 0 || ioctl(syncFile, SYNC_IOC_FILE_INFO, &info) != 0 || info.status != 1 ||
      info.num_fences == 0)
    return 0;
  std::vector<sync_fence_info> fences(info.num_fences);
  info.sync_fence_info = reinterpret_cast<uint64_t>(fences.data());
  if (ioctl(syncFile, SYNC_IOC_FILE_INFO, &info) != 0)
    return 0;
  uint64_t last = 0;
  for (const sync_fence_info& fence : fences)
    last = std::max<uint64_t>(last, fence.timestamp_ns);
  return static_cast<int64_t>(last);
}

/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "dv_scanout_slots.h"
#include <gbm.h>
#include <cstddef>
#include <cstdint>
#include <vector>

/* The private scanout buffers the Vulkan engine writes (linear ARGB8888, the
 * size of the display mode: the engine's canvas) and their ownership (dv_scanout_slots.h): which one may be
 * written, which one is ready, which one the display scans out, and which one
 * it has taken in a flip that is still to come. Two buffers; three when flips
 * are queued, so that a picture can be written while one is on screen and one
 * is on its way there. */
class CDVPrivateScanout
{
public:
  static constexpr unsigned kMaxBuffers = 3;
  bool Initialize(gbm_device* device, unsigned width, unsigned height, unsigned buffers = 2);
  /* Beside each buffer, an image for the engine's lean pass (dvvk_set_output_image): ARGB8888
   * in the layout GBM picks among `modifiers` (the display plane's). The same slot state
   * covers both. */
  bool InitializeImages(gbm_device* device, const std::vector<uint64_t>& modifiers);
  // Before any of them has been written.
  void CloseImages();
  unsigned Width() const { return m_width; }
  unsigned Height() const { return m_height; }
  bool Begin(uint64_t frame, int64_t pts);
  // image: the engine wrote the slot's image, not its buffer.
  bool Written(dv_scanout_outcome outcome, bool image = false);
  bool Presented(bool success);
  // The display took the ready buffer without waiting for its flip.
  bool Queued();
  // A flip is queued; and: it has completed.
  bool FlipQueued() const { return m_slots.queued >= 0; }
  bool Flipped();
  bool ResetStream();
  // The engine has drained and is destroyed: a write it left unfinished is over.
  void Drained();
  bool Replaced();
  bool CanClose() const;
  bool Close();
  unsigned Buffers() const { return m_buffers; }
  gbm_bo* Buffer(unsigned slot) const { return m_bo[slot]; }
  gbm_bo* Image(unsigned slot) const { return m_image[slot]; }
  unsigned Slot() const { return m_lease.slot; }
  unsigned Packet() const { return m_lease.packet_id; }
  bool Refresh() const { return m_lease.refresh != 0; }
  gbm_bo* ReadyBuffer() const
  {
    return !m_slots.ready ? nullptr : m_drewImage[m_lease.slot] ? m_image[m_lease.slot] : m_bo[m_lease.slot];
  }
  // The slot of the newest picture the display has taken: the queued one, else
  // the one on screen (-1: none of these buffers); and whether the next
  // picture has to carry a metadata refresh.
  int Front() const { return m_slots.queued >= 0 ? m_slots.queued : m_slots.current; }
  bool NextRefresh() const { return m_slots.refresh != 0; }
  const dv_scanout_slots& Slots() const { return m_slots; }
private:
  dv_scanout_slots m_slots{};
  dv_scanout_lease m_lease{};
  bool m_initialized{false};
  unsigned m_buffers{2};
  unsigned m_width{0}, m_height{0};
  gbm_bo* m_bo[kMaxBuffers]{};
  gbm_bo* m_image[kMaxBuffers]{};
  bool m_drewImage[kMaxBuffers]{};
};

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <cstdint>
#include <memory>

namespace KODI::QTUI
{

struct BufferPlane
{
  int fd{-1}; //!< a dma-buf, owned by the buffer: valid while a CQtUiBuffer refers to it
  uint32_t offset{0};
  uint32_t stride{0};
};

/*!
 * \brief One of the host's Vulkan-mode buffers as dma-buf planes, the layout dvvk_dmabuf and
 * EGL_EXT_image_dma_buf_import_modifiers take.
 *
 * Premultiplied RGBA, row 0 at the top (no vertical flip).
 */
struct BufferInfo
{
  //! The same for the same buffer. Buffers made later (resize, device loss) get new ids; an id
  //! is never used twice in a process, so imports may be cached by it.
  uint64_t id{0};
  uint32_t width{0};
  uint32_t height{0};
  uint32_t format{0}; //!< DRM fourcc: DRM_FORMAT_ABGR8888 (bytes R, G, B, A)
  uint64_t modifier{0};
  uint32_t planeCount{0}; //!< 1 to 4; more than one for compressed layouts (AMD DCC, Intel CCS)
  BufferPlane planes[4];
};

struct SBufferHold;

/*!
 * \brief A buffer the host has drawn a frame into, held.
 *
 * While any CQtUiBuffer refers to a buffer, the host does not draw into it again (its dma-buf
 * stays allocated even after a resize replaced it). Copies hold the same buffer; dropping the
 * last one releases it. A consumer keeps the buffer it presents until it presents another.
 *
 * Release a buffer once every GPU read of it has been submitted (for GL: flushed). Reads that
 * are still running then are waited for through the dma-buf's implicit fences, which EGL/GL
 * and the engine attach; a reader that attaches none (KMS scanout) must hold the buffer until
 * it is done with it (for scanout: until the flip that replaces it has completed).
 *
 * Methods may be called on any thread; a handle must not be used by two threads at once.
 */
class CQtUiBuffer
{
public:
  CQtUiBuffer();
  ~CQtUiBuffer();
  CQtUiBuffer(const CQtUiBuffer& other);
  CQtUiBuffer(CQtUiBuffer&& other) noexcept;
  CQtUiBuffer& operator=(const CQtUiBuffer& other);
  CQtUiBuffer& operator=(CQtUiBuffer&& other) noexcept;

  explicit operator bool() const { return m_hold != nullptr; }

  const BufferInfo& Info() const;

  /*!
   * \brief The frame drawn into the buffer: counts every frame the host drew, so an equal
   * serial is the same picture in the same buffer and a greater one a newer picture. 0: empty
   * handle.
   */
  uint64_t Serial() const;

  /*!
   * \brief The fence that signals once the frame is complete, as a new sync file the caller
   * closes, or -1 if it had already signalled when the frame was published.
   *
   * The same fence is attached to the dma-buf as its write fence, so readers that honour
   * implicit sync need not ask for it.
   */
  int DupFence() const;

  //! Release the buffer now.
  void Reset();

private:
  friend class CBufferPool;
  friend class CQtUiGlImport;
  explicit CQtUiBuffer(std::shared_ptr<SBufferHold> hold);

  std::shared_ptr<SBufferHold> m_hold;
};

//! When a sync file signalled (CLOCK_MONOTONIC, ns): its last fence's time; 0 while it has not.
int64_t SignalledAtNs(int syncFile);

} // namespace KODI::QTUI

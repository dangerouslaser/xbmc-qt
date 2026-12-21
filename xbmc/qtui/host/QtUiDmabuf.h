/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#ifdef QTUI_VULKAN
#include "QtUiVulkanDevice.h"
#endif

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct gbm_device;

namespace KODI::QTUI
{

struct SBufferMemory;

#ifdef QTUI_VULKAN
//! What the buffers' layout must suit.
struct SDmabufConstraints
{
  std::vector<uint64_t> egl; //!< modifiers EGL imports as GL_TEXTURE_2D; empty: no EGL
  bool useEgl{false};
  std::vector<uint64_t> consumer; //!< empty: any
  uint32_t maxPlanes{4};
  bool requireScanout{false};
};

//! A buffer allocated by GBM and imported into Vulkan as the image Qt renders into.
struct SDmabufImage
{
  std::shared_ptr<SBufferMemory> memory;
  VkImage image{VK_NULL_HANDLE};
  VkDeviceMemory deviceMemory{VK_NULL_HANDLE};
  //! Owned by VK_QUEUE_FAMILY_FOREIGN_EXT in GENERAL layout between frames; false before the
  //! first frame (contents undefined).
  bool released{false};
};

/*!
 * \brief Allocates the host's buffers through GBM on the device's render node.
 *
 * GBM allocates and Vulkan imports, never the other way round: with radv before Mesa 26.2.5,
 * memory Vulkan exported and GL imported could make a later allocation in the process fail
 * (Mesa issue 16474), and Kodi's GL, the engine and Qt share one GPU address space.
 */
class CDmabufAllocator
{
public:
  bool Create(const SVulkanDevice& vk, std::string& error);

  /*!
   * \brief Choose a layout: compressed multi-plane ones first, then single-plane tiled, then
   * linear, each among the modifiers Vulkan renders to and imports, EGL imports and the
   * consumer takes. A tier is tried with GBM_BO_USE_SCANOUT, then (unless required) without.
   * \param ids the buffers' ids, one buffer each
   */
  bool Allocate(const SVulkanDevice& vk,
                const SDmabufConstraints& constraints,
                int width,
                int height,
                const std::vector<uint64_t>& ids,
                std::vector<SDmabufImage>& images,
                std::string& error);

  //! The Vulkan side of \p image; the dma-buf lives on while anyone refers to its memory.
  static void Free(const SVulkanDevice& vk, SDmabufImage& image);

  bool Scanout() const { return m_scanout; }
  //! LeaveOutAuxiliaryPlanes()'s answer at the last Allocate().
  const std::string& LayoutWhy() const { return m_layoutWhy; }

private:
  bool AllocateOne(const SVulkanDevice& vk,
                   const std::vector<uint64_t>& modifiers,
                   uint32_t flags,
                   int width,
                   int height,
                   uint64_t id,
                   SDmabufImage& image,
                   std::string& error);

  std::shared_ptr<gbm_device> m_gbm;
  bool m_scanout{false};
  std::string m_layoutWhy;
};
#endif

//! A new BufferInfo::id.
uint64_t NextBufferId();

/*!
 * \brief On an Intel device, leave out of \p modifiers the render-compressed layouts, those with
 * an auxiliary plane, if a tiled one without remains: text over transparent showed stray
 * pixels in them (UHD 770). QTUI_PAGE_COMPRESSION=1 keeps them.
 * \return why the pages have the layouts they have, for the log; empty on other devices
 */
std::string LeaveOutAuxiliaryPlanes(gbm_device* gbm, std::vector<uint64_t>& modifiers);

//! Modifiers \p eglDisplay imports DRM_FORMAT_ABGR8888 with as a GL_TEXTURE_2D.
std::vector<uint64_t> EglImportableModifiers(void* eglDisplay);

/*!
 * \brief The fences a writer of \p dmabuf has to wait for (its readers' and writers'), as a
 * sync file; -1 on failure.
 */
int ExportFencesForWrite(int dmabuf);
/*!
 * \brief Whether every reader of \p dmabuf is done with it. \p own is the sync file of the
 * host's last submission: its own work, which may hold fences on every buffer, does not count.
 */
bool ReadersDone(int dmabuf, int own);
//! Attach \p syncFile to \p dmabuf as its write fence.
bool ImportWriteFence(int dmabuf, int syncFile);
//! Whether a sync file has signalled; -1 counts as signalled.
bool Signalled(int syncFile);

std::string ModifierName(uint64_t modifier);

} // namespace KODI::QTUI

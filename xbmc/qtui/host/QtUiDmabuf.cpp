/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiDmabuf.h"

#include "QtUiBufferPool.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <drm_fourcc.h>
#include <fcntl.h>
#include <gbm.h>
#include <linux/dma-buf.h>
#include <linux/sync_file.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/sysmacros.h>
#include <unistd.h>
#include <xf86drm.h>

using namespace KODI::QTUI;

namespace
{

std::atomic<uint64_t> g_nextBufferId{1};

#ifdef QTUI_VULKAN
constexpr VkFormat FORMAT = VK_FORMAT_R8G8B8A8_UNORM; // DRM_FORMAT_ABGR8888
constexpr VkImageUsageFlags USAGE =
    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
    VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;

// Whether Vulkan can import a dma-buf of this modifier as a colour attachment.
bool Importable(const SVulkanDevice& vk, uint64_t modifier)
{
  VkPhysicalDeviceImageDrmFormatModifierInfoEXT mod{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_DRM_FORMAT_MODIFIER_INFO_EXT};
  mod.drmFormatModifier = modifier;
  mod.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  VkPhysicalDeviceExternalImageFormatInfo external{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO, &mod};
  external.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
  VkPhysicalDeviceImageFormatInfo2 info{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2,
                                        &external};
  info.format = FORMAT;
  info.type = VK_IMAGE_TYPE_2D;
  info.tiling = VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT;
  info.usage = USAGE;
  VkExternalImageFormatProperties externalProps{
      VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES};
  VkImageFormatProperties2 props{VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2, &externalProps};
  if (vkGetPhysicalDeviceImageFormatProperties2(vk.physical, &info, &props) != VK_SUCCESS)
    return false;
  return (externalProps.externalMemoryProperties.externalMemoryFeatures &
          VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT) != 0;
}

struct SCandidate
{
  uint64_t modifier;
  uint32_t planes;
};

std::vector<SCandidate> Candidates(const SVulkanDevice& vk, const SDmabufConstraints& c)
{
  VkDrmFormatModifierPropertiesListEXT list{
      VK_STRUCTURE_TYPE_DRM_FORMAT_MODIFIER_PROPERTIES_LIST_EXT};
  VkFormatProperties2 props{VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2, &list};
  vkGetPhysicalDeviceFormatProperties2(vk.physical, FORMAT, &props);
  std::vector<VkDrmFormatModifierPropertiesEXT> modifiers(list.drmFormatModifierCount);
  list.pDrmFormatModifierProperties = modifiers.data();
  vkGetPhysicalDeviceFormatProperties2(vk.physical, FORMAT, &props);

  const auto contains = [](const std::vector<uint64_t>& v, uint64_t m) {
    return std::find(v.begin(), v.end(), m) != v.end();
  };
  std::vector<SCandidate> result;
  for (const auto& m : modifiers)
  {
    if (m.drmFormatModifierPlaneCount > c.maxPlanes ||
        !(m.drmFormatModifierTilingFeatures & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT) ||
        (c.useEgl && !contains(c.egl, m.drmFormatModifier)) ||
        (!c.consumer.empty() && !contains(c.consumer, m.drmFormatModifier)) ||
        !Importable(vk, m.drmFormatModifier))
      continue;
    result.push_back({m.drmFormatModifier, m.drmFormatModifierPlaneCount});
  }
  return result;
}
#endif

} // namespace

uint64_t KODI::QTUI::NextBufferId()
{
  return g_nextBufferId++;
}

std::string KODI::QTUI::ModifierName(uint64_t modifier)
{
  char hex[32];
  std::snprintf(hex, sizeof(hex), "0x%llx", static_cast<unsigned long long>(modifier));
  std::string name = hex;
  if (char* n = drmGetFormatModifierName(modifier))
  {
    name += std::string(" ") + n;
    std::free(n);
  }
  return name;
}

std::string KODI::QTUI::LeaveOutAuxiliaryPlanes(gbm_device* gbm, std::vector<uint64_t>& modifiers)
{
  drmVersionPtr version = drmGetVersion(gbm_device_get_fd(gbm));
  const std::string driver = version && version->name ? version->name : "";
  drmFreeVersion(version);
  if (driver != "i915" && driver != "xe")
    return {};

#ifdef HAVE_DEBUG_TOOLS
  const char* keep = std::getenv("QTUI_PAGE_COMPRESSION");
  if (keep && std::string(keep) == "1")
    return "with auxiliary-plane modifiers: QTUI_PAGE_COMPRESSION=1";
#endif
  const auto planes = [gbm](uint64_t m)
  { return gbm_device_get_format_modifier_plane_count(gbm, GBM_FORMAT_ABGR8888, m); };
  if (std::ranges::none_of(modifiers, [&](uint64_t m) { return planes(m) > 1; }))
    return "no auxiliary-plane modifier offered";
  if (std::ranges::none_of(modifiers, [&](uint64_t m)
                           { return m != DRM_FORMAT_MOD_LINEAR && planes(m) == 1; }))
    return "with auxiliary-plane modifiers: no tiled modifier without one is offered";
  std::erase_if(modifiers, [&](uint64_t m) { return planes(m) > 1; });
  return "without auxiliary-plane modifiers: Intel's render compression showed stray pixels "
         "in text over transparent";
}

std::vector<uint64_t> KODI::QTUI::EglImportableModifiers(void* eglDisplay)
{
  auto query = reinterpret_cast<PFNEGLQUERYDMABUFMODIFIERSEXTPROC>(
      eglGetProcAddress("eglQueryDmaBufModifiersEXT"));
  if (!query || !eglDisplay)
    return {};
  const auto display = static_cast<EGLDisplay>(eglDisplay);
  EGLint count = 0;
  if (!query(display, DRM_FORMAT_ABGR8888, 0, nullptr, nullptr, &count) || count <= 0)
    return {};
  std::vector<EGLuint64KHR> modifiers(count);
  std::vector<EGLBoolean> externalOnly(count);
  query(display, DRM_FORMAT_ABGR8888, count, modifiers.data(), externalOnly.data(), &count);
  std::vector<uint64_t> result;
  for (EGLint i = 0; i < count; ++i)
  {
    if (!externalOnly[i])
      result.push_back(modifiers[i]);
  }
  return result;
}

int KODI::QTUI::ExportFencesForWrite(int dmabuf)
{
  dma_buf_export_sync_file arg{};
  arg.flags = DMA_BUF_SYNC_WRITE;
  arg.fd = -1;
  if (ioctl(dmabuf, DMA_BUF_IOCTL_EXPORT_SYNC_FILE, &arg) != 0)
    return -1;
  return arg.fd;
}

namespace
{
//! The fences in \p syncFile not signalled yet; -1 if the kernel does not say.
int Pending(int syncFile)
{
  sync_file_info info{};
  if (ioctl(syncFile, SYNC_IOC_FILE_INFO, &info) != 0)
    return -1;
  std::vector<sync_fence_info> fences(info.num_fences);
  info.sync_fence_info = reinterpret_cast<uint64_t>(fences.data());
  if (ioctl(syncFile, SYNC_IOC_FILE_INFO, &info) != 0)
    return -1;
  return static_cast<int>(
      std::ranges::count_if(fences, [](const sync_fence_info& f) { return f.status == 0; }));
}
} // namespace

bool KODI::QTUI::ReadersDone(int dmabuf, int own)
{
  const int fences = ExportFencesForWrite(dmabuf);
  if (Signalled(fences))
  {
    if (fences >= 0)
      close(fences);
    return true;
  }
  // A merge keeps one fence per timeline, the latest, so the host's own submissions all become
  // \p own; what else is pending reads the buffer.
  sync_merge_data merge{};
  std::strncpy(merge.name, "qtui", sizeof(merge.name) - 1);
  merge.fd2 = own;
  const bool merged = own >= 0 && ioctl(fences, SYNC_IOC_MERGE, &merge) == 0;
  close(fences);
  if (!merged)
    return false;
  const int pending = Pending(merge.fence);
  close(merge.fence);
  return pending == (Signalled(own) ? 0 : 1);
}

bool KODI::QTUI::ImportWriteFence(int dmabuf, int syncFile)
{
  dma_buf_import_sync_file arg{};
  arg.flags = DMA_BUF_SYNC_WRITE;
  arg.fd = syncFile;
  return ioctl(dmabuf, DMA_BUF_IOCTL_IMPORT_SYNC_FILE, &arg) == 0;
}

bool KODI::QTUI::Signalled(int syncFile)
{
  if (syncFile < 0)
    return true;
  pollfd p{syncFile, POLLIN, 0};
  return poll(&p, 1, 0) == 1;
}

#ifdef QTUI_VULKAN
bool CDmabufAllocator::Create(const SVulkanDevice& vk, std::string& error)
{
  drmDevicePtr device = nullptr;
  std::string node;
  if (drmGetDeviceFromDevId(makedev(vk.renderMajor, vk.renderMinor), 0, &device) == 0)
  {
    if (device->available_nodes & (1 << DRM_NODE_RENDER))
      node = device->nodes[DRM_NODE_RENDER];
    drmFreeDevice(&device);
  }
  if (node.empty())
  {
    error = "no render node for the Vulkan device";
    return false;
  }
  const int fd = open(node.c_str(), O_RDWR | O_CLOEXEC);
  if (fd < 0)
  {
    error = "cannot open " + node;
    return false;
  }
  gbm_device* gbm = gbm_create_device(fd);
  if (!gbm)
  {
    close(fd);
    error = "gbm_create_device failed on " + node;
    return false;
  }
  m_gbm = std::shared_ptr<gbm_device>(gbm, [fd](gbm_device* d) {
    gbm_device_destroy(d);
    close(fd);
  });
  return true;
}

bool CDmabufAllocator::Allocate(const SVulkanDevice& vk,
                                const SDmabufConstraints& constraints,
                                int width,
                                int height,
                                const std::vector<uint64_t>& ids,
                                std::vector<SDmabufImage>& images,
                                std::string& error)
{
  std::vector<SCandidate> candidates = Candidates(vk, constraints);
  std::vector<uint64_t> modifiers;
  for (const SCandidate& c : candidates)
    modifiers.push_back(c.modifier);
  m_layoutWhy = LeaveOutAuxiliaryPlanes(m_gbm.get(), modifiers);
  std::erase_if(candidates, [&](const SCandidate& c)
                { return std::ranges::find(modifiers, c.modifier) == modifiers.end(); });
  std::vector<uint64_t> tiers[3];
  for (const SCandidate& c : candidates)
  {
    const int tier = c.planes > 1 ? 0 : (c.modifier != DRM_FORMAT_MOD_LINEAR ? 1 : 2);
    tiers[tier].push_back(c.modifier);
  }
  if (candidates.empty())
  {
    SDmabufConstraints own = constraints;
    own.consumer.clear();
    error = "no ABGR8888 modifier that Vulkan renders to, EGL imports and the consumer takes "
            "(consumer:";
    for (const uint64_t m : constraints.consumer)
      error += " " + ModifierName(m);
    error += "; Vulkan and EGL:";
    for (const SCandidate& c : Candidates(vk, own))
      error += " " + ModifierName(c.modifier);
    error += ")";
    return false;
  }

  images.clear();
  images.resize(ids.size());
  std::vector<uint64_t> chosen;
  uint32_t flags = 0;
  for (const auto& tier : tiers)
  {
    if (tier.empty())
      continue;
    for (const uint32_t f : {uint32_t{GBM_BO_USE_RENDERING | GBM_BO_USE_SCANOUT},
                             uint32_t{GBM_BO_USE_RENDERING}})
    {
      if (constraints.requireScanout && !(f & GBM_BO_USE_SCANOUT))
        continue;
      if (AllocateOne(vk, tier, f, width, height, ids[0], images[0], error))
      {
        chosen = {images[0].memory->info.modifier};
        flags = f;
        break;
      }
    }
    if (!chosen.empty())
      break;
  }
  if (chosen.empty())
  {
    images.clear();
    return false;
  }
  m_scanout = (flags & GBM_BO_USE_SCANOUT) != 0;
  for (size_t i = 1; i < ids.size(); ++i)
  {
    if (!AllocateOne(vk, chosen, flags, width, height, ids[i], images[i], error))
    {
      for (SDmabufImage& image : images)
        Free(vk, image);
      images.clear();
      return false;
    }
  }
  return true;
}

bool CDmabufAllocator::AllocateOne(const SVulkanDevice& vk,
                                   const std::vector<uint64_t>& modifiers,
                                   uint32_t flags,
                                   int width,
                                   int height,
                                   uint64_t id,
                                   SDmabufImage& image,
                                   std::string& error)
{
  gbm_bo* bo = gbm_bo_create_with_modifiers2(m_gbm.get(), width, height, GBM_FORMAT_ABGR8888,
                                             modifiers.data(),
                                             static_cast<unsigned>(modifiers.size()), flags);
  if (!bo)
  {
    error = "gbm_bo_create_with_modifiers2 failed (errno " + std::to_string(errno) + ")";
    return false;
  }
  auto memory = std::make_shared<SBufferMemory>();
  memory->free = [bo, gbm = m_gbm] { gbm_bo_destroy(bo); };
  BufferInfo& info = memory->info;
  info.id = id;
  info.width = static_cast<uint32_t>(width);
  info.height = static_cast<uint32_t>(height);
  info.format = DRM_FORMAT_ABGR8888;
  info.modifier = gbm_bo_get_modifier(bo);
  const int planes = gbm_bo_get_plane_count(bo);
  if (planes < 1 || planes > 4 || info.modifier == DRM_FORMAT_MOD_INVALID)
  {
    error = "GBM gave " + std::to_string(planes) + " planes, modifier " +
            ModifierName(info.modifier);
    return false;
  }
  info.planeCount = static_cast<uint32_t>(planes);
  VkSubresourceLayout layouts[4]{};
  for (int i = 0; i < planes; ++i)
  {
    info.planes[i].fd = gbm_bo_get_fd_for_plane(bo, i);
    info.planes[i].offset = gbm_bo_get_offset(bo, i);
    info.planes[i].stride = gbm_bo_get_stride_for_plane(bo, i);
    layouts[i].offset = info.planes[i].offset;
    layouts[i].rowPitch = info.planes[i].stride;
    if (info.planes[i].fd < 0)
    {
      error = "gbm_bo_get_fd_for_plane failed";
      return false;
    }
  }

  VkImageDrmFormatModifierExplicitCreateInfoEXT explicitInfo{
      VK_STRUCTURE_TYPE_IMAGE_DRM_FORMAT_MODIFIER_EXPLICIT_CREATE_INFO_EXT};
  explicitInfo.drmFormatModifier = info.modifier;
  explicitInfo.drmFormatModifierPlaneCount = info.planeCount;
  explicitInfo.pPlaneLayouts = layouts;
  VkExternalMemoryImageCreateInfo external{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO,
                                           &explicitInfo};
  external.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
  VkImageCreateInfo imageInfo{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, &external};
  imageInfo.imageType = VK_IMAGE_TYPE_2D;
  imageInfo.format = FORMAT;
  imageInfo.extent = {info.width, info.height, 1};
  imageInfo.mipLevels = 1;
  imageInfo.arrayLayers = 1;
  imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
  imageInfo.tiling = VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT;
  imageInfo.usage = USAGE;
  imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  if (vkCreateImage(vk.device, &imageInfo, nullptr, &image.image) != VK_SUCCESS)
  {
    error = "Vulkan cannot import modifier " + ModifierName(info.modifier);
    image.image = VK_NULL_HANDLE;
    return false;
  }

  VkMemoryRequirements requirements;
  vkGetImageMemoryRequirements(vk.device, image.image, &requirements);
  VkMemoryFdPropertiesKHR fdProps{VK_STRUCTURE_TYPE_MEMORY_FD_PROPERTIES_KHR};
  int type = -1;
  if (vk.GetMemoryFdProperties(vk.device, VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT,
                               info.planes[0].fd, &fdProps) == VK_SUCCESS)
    type = vk.MemoryType(requirements.memoryTypeBits & fdProps.memoryTypeBits);
  VkMemoryDedicatedAllocateInfo dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};
  dedicated.image = image.image;
  VkImportMemoryFdInfoKHR import{VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR, &dedicated};
  import.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
  import.fd = fcntl(info.planes[0].fd, F_DUPFD_CLOEXEC, 0); // the driver owns it on success
  VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &import};
  allocate.allocationSize = requirements.size;
  allocate.memoryTypeIndex = static_cast<uint32_t>(type);
  if (type < 0 || import.fd < 0 ||
      vkAllocateMemory(vk.device, &allocate, nullptr, &image.deviceMemory) != VK_SUCCESS)
  {
    if (import.fd >= 0)
      close(import.fd);
    vkDestroyImage(vk.device, image.image, nullptr);
    image.image = VK_NULL_HANDLE;
    image.deviceMemory = VK_NULL_HANDLE;
    error = "Vulkan cannot import the dma-buf's memory";
    return false;
  }
  if (vkBindImageMemory(vk.device, image.image, image.deviceMemory, 0) != VK_SUCCESS)
  {
    Free(vk, image);
    error = "vkBindImageMemory failed";
    return false;
  }
  image.memory = std::move(memory);
  image.released = false;
  return true;
}

void CDmabufAllocator::Free(const SVulkanDevice& vk, SDmabufImage& image)
{
  if (image.image)
    vkDestroyImage(vk.device, image.image, nullptr);
  if (image.deviceMemory)
    vkFreeMemory(vk.device, image.deviceMemory, nullptr);
  image.image = VK_NULL_HANDLE;
  image.deviceMemory = VK_NULL_HANDLE;
  image.memory.reset();
}
#endif

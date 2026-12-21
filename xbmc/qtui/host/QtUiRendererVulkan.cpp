/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiBufferPool.h"
#include "QtUiDmabuf.h"
#include "QtUiHost.h"
#include "QtUiPlatform.h"
#include "QtUiRenderer.h"
#include "QtUiVulkanDevice.h"

#include <algorithm>
#include <array>

#include <QtGui/QVulkanInstance>
#include <QtQuick/QQuickGraphicsDevice>
#include <QtQuick/QQuickRenderControl>
#include <QtQuick/QQuickRenderTarget>
#include <QtQuick/QQuickWindow>
#include <poll.h>
#include <rhi/qrhi.h>
#include <unistd.h>

using namespace KODI::QTUI;

namespace
{

struct STarget
{
  QRhiTexture* texture{nullptr};
  QRhiRenderPassDescriptor* rpd{nullptr};
  QRhiTextureRenderTarget* rt{nullptr};
};

/*!
 * \brief Vulkan on a device of the host's, rendering into GBM-allocated dma-bufs.
 *
 * Between frames each image belongs to VK_QUEUE_FAMILY_FOREIGN_EXT in GENERAL layout, which
 * any API or process may read; a frame takes it to Qt's queue and gives it back. Before
 * drawing into a buffer, the frame's submission waits for the dma-buf's fences (its readers');
 * after, the frame's semaphore becomes the dma-buf's write fence.
 */
class CVulkanRenderer : public IRenderer
{
public:
  CVulkanRenderer(const VulkanOptions& options,
                  QSize size,
                  std::shared_ptr<CBufferPool> pool,
                  VulkanInfo& info)
    : m_options(options), m_pool(std::move(pool)), m_info(info), m_initialSize(size)
  {
  }

  ~CVulkanRenderer() override { Release(); }

  bool PrepareApplication(std::string& error) override
  {
    if (DebugFail("vulkan"))
    {
      error = "KODI_DEBUG_FAIL=vulkan";
      return false;
    }
    if (m_options.bufferCount < 2 || m_options.bufferCount > 8)
    {
      error = "bufferCount must be 2 to 8";
      return false;
    }
    m_constraints.useEgl = m_options.eglDisplay != nullptr;
    if (m_constraints.useEgl)
      m_constraints.egl = EglImportableModifiers(m_options.eglDisplay);
    if (DebugFail("vulkan-modifiers"))
      m_constraints.egl.clear();
    m_constraints.consumer = m_options.modifiers;
    m_constraints.maxPlanes = static_cast<uint32_t>(std::max(1, m_options.maxPlanes));
    m_constraints.requireScanout = m_options.requireScanout;

    if (!m_instance.Create(m_options.validation, error) ||
        !m_device.Create(m_instance, m_options.drmFd, error) ||
        !m_allocator.Create(m_device, error) || !CreateSemaphores(error) ||
        !AllocateImages(m_initialSize, error))
      return false;
    m_info.device = std::string(m_device.properties.deviceName) + ", " +
                    m_device.driver.driverName + " " + m_device.driver.driverInfo;

    // Qt picks grey antialiasing for distance-field text on OpenGL ES only, subpixel elsewhere;
    // both modes are to draw text alike.
    if (qEnvironmentVariableIsEmpty("QSG_DISTANCEFIELD_ANTIALIASING"))
      qputenv("QSG_DISTANCEFIELD_ANTIALIASING", "gray");
    // A Qt with the asynchronous offscreen frames patch does not wait for each frame's GPU
    // work: its semaphore, which the frame's fence comes from, follows it.
    if (qEnvironmentVariableIsEmpty("QT_VULKAN_ASYNC_OFFSCREEN"))
      qputenv("QT_VULKAN_ASYNC_OFFSCREEN", "1");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Vulkan);
    return true;
  }

  std::unique_ptr<SGuard> Bind() override { return nullptr; }

  bool CreateDevice(QQuickWindow& window, std::string& error) override
  {
    if (DebugFail("vulkan-start"))
    {
      error = "KODI_DEBUG_FAIL=vulkan-start";
      return false;
    }
    if (!m_qtInstance)
    {
      m_qtInstance = std::make_unique<QVulkanInstance>();
      m_qtInstance->setVkInstance(m_instance.instance);
      m_qtInstance->setApiVersion(QVersionNumber(VK_API_VERSION_MAJOR(m_instance.apiVersion),
                                                 VK_API_VERSION_MINOR(m_instance.apiVersion)));
      if (!m_qtInstance->create())
      {
        error = "QVulkanInstance::create failed on the host's VkInstance";
        return false;
      }
      window.setVulkanInstance(m_qtInstance.get());

      // A shared image goes to Qt's queue before Qt's render pass and back to the foreign
      // queue family after it, in Qt's command buffer.
      QObject::connect(&window, &QQuickWindow::beforeRendering, &window,
                       [this, &window] { Transfer(window, true); }, Qt::DirectConnection);
      QObject::connect(&window, &QQuickWindow::afterRendering, &window,
                       [this, &window] { Transfer(window, false); }, Qt::DirectConnection);
      QObject::connect(&window, &QQuickWindow::afterFrameEnd, &window,
                       [this] { m_submitted = true; }, Qt::DirectConnection);
    }

    QRhiVulkanInitParams params;
    params.inst = m_qtInstance.get();
    QRhiVulkanNativeHandles handles;
    handles.physDev = m_device.physical;
    handles.dev = m_device.device;
    handles.gfxQueueFamilyIdx = m_device.queueFamily;
    handles.gfxQueueIdx = 0;
    m_rhi.reset(QRhi::create(QRhi::Vulkan, &params, QRhi::SuppressSmokeTestWarnings, &handles));
    if (!m_rhi)
    {
      error = "Qt could not create its Vulkan renderer on the host's device";
      return false;
    }
    // Wrapped, the QRhi stays the host's: after a device loss the scene graph takes a new one.
    window.setGraphicsDevice(QQuickGraphicsDevice::fromRhi(m_rhi.get()));
    return true;
  }

  bool CreateTargets(QQuickRenderControl& control, QSize size, std::string& error) override
  {
    ReleaseTargets();
    if ((m_images.empty() || m_size != size) && !AllocateImages(size, error))
      return false;

    m_depthStencil = m_rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, size);
    if (!m_depthStencil->create())
    {
      error = "Qt could not create the depth-stencil buffer";
      return false;
    }
    for (const SDmabufImage& image : m_images)
    {
      STarget t;
      t.texture = m_rhi->newTexture(QRhiTexture::RGBA8, size, 1, QRhiTexture::RenderTarget);
      if (!t.texture->createFrom({reinterpret_cast<quint64>(image.image),
                                  image.released ? VK_IMAGE_LAYOUT_GENERAL
                                                 : VK_IMAGE_LAYOUT_UNDEFINED}))
      {
        delete t.texture;
        error = "Qt could not take the buffer's image";
        return false;
      }
      t.rt = m_rhi->newTextureRenderTarget({QRhiColorAttachment(t.texture), m_depthStencil});
      t.rpd = t.rt->newCompatibleRenderPassDescriptor();
      t.rt->setRenderPassDescriptor(t.rpd);
      if (!t.rt->create())
      {
        m_targets.push_back(t);
        error = "Qt could not make a render target of the buffer";
        return false;
      }
      m_targets.push_back(t);
    }
    m_current = -1;
    SetRatio(*control.window(), m_ratio);
    return true;
  }

  void SetRatio(QQuickWindow& window, qreal ratio) override
  {
    m_ratio = ratio;
    if (m_targets.empty())
      return;
    QQuickRenderTarget target =
        QQuickRenderTarget::fromRhiRenderTarget(m_targets[std::max(m_current, 0)].rt);
    target.setDevicePixelRatio(ratio);
    window.setRenderTarget(target);
  }

  bool BeginFrame(QQuickWindow& window) override
  {
    const int index = m_pool->BeginDraw(
        [this](const SBufferMemory& memory)
        { return ReadersDone(memory.info.planes[0].fd, m_lastDone); });
    if (index < 0)
    {
      ++m_info.starved;
      return false;
    }
    m_current = index;
    m_submitted = false;

    QRhiVulkanQueueSubmitParams params{};
    // Whoever still reads the buffer (GL, the engine, another process), and the host's own work.
    const int fd = m_images[index].memory->info.planes[0].fd;
    const bool readersDone = ReadersDone(fd, m_lastDone);
    const int readers = ExportFencesForWrite(fd);
    if (!Signalled(readers))
    {
      // Not one a frame still in flight waits on: the frame three before has completed, as
      // Qt waited for it when it began the last one.
      VkSemaphore& semaphore = m_readers[m_nextReaders];
      VkImportSemaphoreFdInfoKHR import{VK_STRUCTURE_TYPE_IMPORT_SEMAPHORE_FD_INFO_KHR};
      import.semaphore = semaphore;
      import.flags = VK_SEMAPHORE_IMPORT_TEMPORARY_BIT;
      import.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT;
      import.fd = readers;
      if (m_device.ImportSemaphoreFd(m_device.device, &import) == VK_SUCCESS)
      {
        m_nextReaders = (m_nextReaders + 1) % m_readers.size();
        params.waitSemaphoreCount = 1;
        params.waitSemaphores = &semaphore;
        if (!readersDone)
          ++m_info.readerWaits;
      }
      else
      {
        // Not to overwrite what is being read: wait here instead.
        pollfd p{readers, POLLIN, 0};
        poll(&p, 1, -1);
        close(readers);
      }
    }
    else if (readers >= 0)
      close(readers);
    params.signalSemaphoreCount = 1;
    params.signalSemaphores = &m_done;
    m_rhi->setQueueSubmitParams(&params);

    QQuickRenderTarget target = QQuickRenderTarget::fromRhiRenderTarget(m_targets[index].rt);
    target.setDevicePixelRatio(m_ratio);
    window.setRenderTarget(target);
    return true;
  }

  bool EndFrame() override
  {
    m_lost = m_rhi->isDeviceLost() || m_simulateLoss;
    if (m_lost || !m_submitted)
    {
      // Nothing waits on or signals the semaphores now.
      QRhiVulkanQueueSubmitParams none{};
      m_rhi->setQueueSubmitParams(&none);
      m_pool->EndDraw(m_current, false, -1);
      if (m_lost)
        ++m_info.deviceLosses;
      m_simulateLoss = false;
      return false;
    }

    VkSemaphoreGetFdInfoKHR get{VK_STRUCTURE_TYPE_SEMAPHORE_GET_FD_INFO_KHR};
    get.semaphore = m_done;
    get.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT;
    int done = -1;
    // -1 when it has signalled already, as it has if Qt waited for the frame.
    if (m_device.GetSemaphoreFd(m_device.device, &get, &done) != VK_SUCCESS)
      done = -1;
    if (done >= 0)
      ImportWriteFence(m_images[m_current].memory->info.planes[0].fd, done);
    if (m_lastDone >= 0)
      close(m_lastDone);
    m_lastDone = done >= 0 ? dup(done) : -1;
    m_pool->EndDraw(m_current, true, done);
    ++m_info.drawn;
    return true;
  }

  bool DeviceLost() const override { return m_lost; }

  bool ResetDevice(QQuickWindow& window, std::string& error) override
  {
    ReleaseTargets();
    m_rhi.reset();
    FreeImages();
    m_pool->Reset({});
    DestroySemaphores();
    m_device.Destroy();
    m_lost = false;
    m_size = QSize();
    if (!m_device.Create(m_instance, m_options.drmFd, error) ||
        !m_allocator.Create(m_device, error) || !CreateSemaphores(error))
      return false;
    return CreateDevice(window, error);
  }

  void Release() override
  {
    ReleaseTargets();
    m_rhi.reset();
    FreeImages();
    if (m_pool)
      m_pool->Reset({});
    DestroySemaphores();
    m_device.Destroy();
    m_qtInstance.reset();
    m_instance.Destroy();
  }

  void SimulateDeviceLoss() override { m_simulateLoss = true; }

private:
  bool AllocateImages(QSize size, std::string& error)
  {
    FreeImages();
    std::vector<uint64_t> ids;
    for (int i = 0; i < m_options.bufferCount; ++i)
      ids.push_back(NextBufferId());
    if (!m_allocator.Allocate(m_device, m_constraints, size.width(), size.height(), ids,
                              m_images, error))
    {
      if (!m_options.consumersOptional ||
          (m_constraints.consumer.empty() && !m_constraints.requireScanout))
        return false;
      m_info.consumersMissed = error;
      m_constraints.consumer.clear();
      m_constraints.requireScanout = false;
      if (!m_allocator.Allocate(m_device, m_constraints, size.width(), size.height(), ids,
                                m_images, error))
        return false;
    }
    m_size = size;
    std::vector<std::shared_ptr<SBufferMemory>> memories;
    for (const SDmabufImage& image : m_images)
      memories.push_back(image.memory);
    m_pool->Reset(std::move(memories));

    const BufferInfo& info = m_images[0].memory->info;
    m_info.modifier = info.modifier;
    m_info.modifierName = ModifierName(info.modifier);
    m_info.planeCount = info.planeCount;
    m_info.bufferCount = static_cast<int>(m_images.size());
    m_info.scanout = m_allocator.Scanout();
    m_info.layoutWhy = m_allocator.LayoutWhy();
    return true;
  }

  bool CreateSemaphores(std::string& error)
  {
    VkSemaphoreCreateInfo info{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    VkExportSemaphoreCreateInfo exportInfo{VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO};
    exportInfo.handleTypes = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT;
    info.pNext = &exportInfo;
    if (vkCreateSemaphore(m_device.device, &info, nullptr, &m_done) != VK_SUCCESS)
    {
      error = "vkCreateSemaphore failed";
      return false;
    }
    for (VkSemaphore& semaphore : m_readers)
    {
      if (vkCreateSemaphore(m_device.device, &info, nullptr, &semaphore) != VK_SUCCESS)
      {
        error = "vkCreateSemaphore failed";
        return false;
      }
    }
    return true;
  }

  void DestroySemaphores()
  {
    if (m_lastDone >= 0)
      close(m_lastDone);
    m_lastDone = -1;
    if (!m_device.device)
      return;
    vkDestroySemaphore(m_device.device, m_done, nullptr);
    m_done = VK_NULL_HANDLE;
    for (VkSemaphore& semaphore : m_readers)
    {
      vkDestroySemaphore(m_device.device, semaphore, nullptr);
      semaphore = VK_NULL_HANDLE;
    }
  }

  void ReleaseTargets()
  {
    for (STarget& t : m_targets)
    {
      delete t.rt;
      delete t.rpd;
      delete t.texture;
    }
    m_targets.clear();
    delete m_depthStencil;
    m_depthStencil = nullptr;
    m_current = -1;
  }

  void FreeImages()
  {
    if (m_device.device && !m_images.empty())
      vkDeviceWaitIdle(m_device.device);
    for (SDmabufImage& image : m_images)
      CDmabufAllocator::Free(m_device, image);
    m_images.clear();
  }

  // Records the queue family transfer of the current target into Qt's command buffer.
  void Transfer(QQuickWindow& window, bool acquire)
  {
    if (m_current < 0)
      return;
    STarget& t = m_targets[m_current];
    auto* cb = static_cast<QRhiCommandBuffer*>(window.rendererInterface()->getResource(
        &window, QSGRendererInterface::RhiRedirectCommandBuffer));
    if (!cb)
      return;
    cb->beginExternal();
    const auto* native =
        static_cast<const QRhiVulkanCommandBufferNativeHandles*>(cb->nativeHandles());
    SDmabufImage& image = m_images[m_current];

    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.image = image.image;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkPipelineStageFlags dst = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    if (acquire)
    {
      b.srcAccessMask = 0;
      b.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
      b.oldLayout = image.released ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_UNDEFINED;
      b.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
      b.srcQueueFamilyIndex =
          image.released ? VK_QUEUE_FAMILY_FOREIGN_EXT : VK_QUEUE_FAMILY_IGNORED;
      b.dstQueueFamilyIndex = image.released ? m_device.queueFamily : VK_QUEUE_FAMILY_IGNORED;
    }
    else
    {
      b.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
      b.dstAccessMask = 0;
      b.oldLayout = static_cast<VkImageLayout>(t.texture->nativeTexture().layout);
      b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
      b.srcQueueFamilyIndex = m_device.queueFamily;
      b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_FOREIGN_EXT;
      dst = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
    }
    // The semaphore wait for readers is at COLOR_ATTACHMENT_OUTPUT, which ALL_COMMANDS
    // includes, so the acquisition (a layout change: a write) is ordered after it.
    vkCmdPipelineBarrier(native->commandBuffer, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, dst, 0, 0,
                         nullptr, 0, nullptr, 1, &b);
    cb->endExternal();
    image.released = !acquire;
    t.texture->setNativeLayout(acquire ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
                                       : VK_IMAGE_LAYOUT_GENERAL);
  }

  VulkanOptions m_options;
  std::shared_ptr<CBufferPool> m_pool;
  VulkanInfo& m_info;
  QSize m_initialSize;
  SDmabufConstraints m_constraints;
  SVulkanInstance m_instance;
  SVulkanDevice m_device;
  CDmabufAllocator m_allocator;
  std::unique_ptr<QVulkanInstance> m_qtInstance;
  std::unique_ptr<QRhi> m_rhi;
  VkSemaphore m_done{VK_NULL_HANDLE};
  std::array<VkSemaphore, 3> m_readers{};
  size_t m_nextReaders{0};
  int m_lastDone{-1}; //!< the sync file of the last frame
  std::vector<SDmabufImage> m_images;
  std::vector<STarget> m_targets;
  QRhiRenderBuffer* m_depthStencil{nullptr};
  QSize m_size;
  qreal m_ratio{1.0};
  int m_current{-1};
  bool m_submitted{false};
  bool m_lost{false};
  bool m_simulateLoss{false};
};

} // namespace

std::unique_ptr<IRenderer> KODI::QTUI::CreateVulkanRenderer(const VulkanOptions& options,
                                                            QSize size,
                                                            std::shared_ptr<CBufferPool> pool,
                                                            VulkanInfo& info)
{
  return std::make_unique<CVulkanRenderer>(options, size, std::move(pool), info);
}

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiBufferPool.h"
#include "QtUiDmabuf.h"
#include "QtUiGlImport.h"
#include "QtUiHost.h"
#include "QtUiPlatform.h"
#include "QtUiRenderer.h"

#include <algorithm>
#include <cerrno>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <QtGui/QOffscreenSurface>
#include <QtGui/QOpenGLContext>
#include <QtQuick/QQuickGraphicsDevice>
#include <QtQuick/QQuickRenderControl>
#include <QtQuick/QQuickRenderTarget>
#include <QtQuick/QQuickWindow>
#include <drm_fourcc.h>
#include <fcntl.h>
#include <gbm.h>
#include <poll.h>
#include <unistd.h>

#ifndef EGL_DRM_RENDER_NODE_FILE_EXT
#define EGL_DRM_RENDER_NODE_FILE_EXT 0x3377
#endif

using namespace KODI::QTUI;

namespace
{

struct SEgl
{
  PFNEGLCREATESYNCKHRPROC createSync;
  PFNEGLDESTROYSYNCKHRPROC destroySync;
  PFNEGLWAITSYNCKHRPROC waitSync;
  PFNEGLDUPNATIVEFENCEFDANDROIDPROC dupFence;
  PFNEGLDESTROYIMAGEKHRPROC destroyImage;

  SEgl()
    : createSync(reinterpret_cast<PFNEGLCREATESYNCKHRPROC>(eglGetProcAddress("eglCreateSyncKHR"))),
      destroySync(
          reinterpret_cast<PFNEGLDESTROYSYNCKHRPROC>(eglGetProcAddress("eglDestroySyncKHR"))),
      waitSync(reinterpret_cast<PFNEGLWAITSYNCKHRPROC>(eglGetProcAddress("eglWaitSyncKHR"))),
      dupFence(reinterpret_cast<PFNEGLDUPNATIVEFENCEFDANDROIDPROC>(
          eglGetProcAddress("eglDupNativeFenceFDANDROID"))),
      destroyImage(
          reinterpret_cast<PFNEGLDESTROYIMAGEKHRPROC>(eglGetProcAddress("eglDestroyImageKHR")))
  {
  }
  bool Fences() const { return createSync && destroySync && waitSync && dupFence; }
};

std::string RenderNode(EGLDisplay display)
{
  const auto queryDisplay = reinterpret_cast<PFNEGLQUERYDISPLAYATTRIBEXTPROC>(
      eglGetProcAddress("eglQueryDisplayAttribEXT"));
  const auto queryDevice = reinterpret_cast<PFNEGLQUERYDEVICESTRINGEXTPROC>(
      eglGetProcAddress("eglQueryDeviceStringEXT"));
  EGLAttrib device = 0;
  if (!queryDisplay || !queryDevice || !queryDisplay(display, EGL_DEVICE_EXT, &device))
    return {};
  const auto eglDevice = reinterpret_cast<EGLDeviceEXT>(device);
  const char* node = queryDevice(eglDevice, EGL_DRM_RENDER_NODE_FILE_EXT);
  if (!node)
    node = queryDevice(eglDevice, EGL_DRM_DEVICE_FILE_EXT);
  return node ? node : "";
}

struct STarget
{
  std::shared_ptr<SBufferMemory> memory;
  EGLImageKHR image{EGL_NO_IMAGE_KHR};
  GLuint texture{0};
};

/*!
 * \brief OpenGL ES in a context of Qt's own on the host's display, sharing nothing with the
 * host's context, rendering into dma-bufs GBM allocates on the display's GPU. Only the thread
 * that drives Qt ever has the context current.
 */
class CGlBufferRenderer : public IRenderer
{
public:
  CGlBufferRenderer(void* eglDisplay,
                    void* eglContext,
                    const VulkanOptions& options,
                    std::shared_ptr<CBufferPool> pool,
                    VulkanInfo& info)
    : m_display(static_cast<EGLDisplay>(eglDisplay)),
      m_context(eglContext),
      m_count(options.bufferCount),
      m_consumers(options.modifiers),
      m_scanout(options.requireScanout),
      m_optional(options.consumersOptional),
      m_pool(std::move(pool)),
      m_info(info)
  {
    glGetIntegerv(GL_MAJOR_VERSION, &m_major);
    glGetIntegerv(GL_MINOR_VERSION, &m_minor);
  }

  bool PrepareApplication(std::string& error) override
  {
    if (m_major < 3)
    {
      error = "the host context is not OpenGL ES 3";
      return false;
    }
    if (!m_egl.Fences())
    {
      error = "EGL has no native fence sync";
      return false;
    }
    m_eglModifiers = EglImportableModifiers(m_display);
    if (DebugFail("gl-modifiers"))
      m_eglModifiers.clear();
    if (m_eglModifiers.empty())
    {
      error = "EGL imports no ABGR8888 modifier as GL_TEXTURE_2D";
      return false;
    }
    m_modifiers = m_eglModifiers;
    if (!m_consumers.empty())
    {
      std::erase_if(m_modifiers, [this](uint64_t m)
                    { return std::ranges::find(m_consumers, m) == m_consumers.end(); });
      if (m_modifiers.empty())
      {
        error = "no ABGR8888 layout both EGL and the consumers take (consumers:";
        for (const uint64_t m : m_consumers)
          error += " " + ModifierName(m);
        error += "; EGL:";
        for (const uint64_t m : m_eglModifiers)
          error += " " + ModifierName(m);
        error += ")";
        if (!m_optional)
          return false;
        Relax(error);
        error.clear();
      }
    }
    const std::string node = RenderNode(m_display);
    const int fd = node.empty() ? -1 : open(node.c_str(), O_RDWR | O_CLOEXEC);
    gbm_device* gbm = fd >= 0 ? gbm_create_device(fd) : nullptr;
    if (!gbm)
    {
      if (fd >= 0)
        close(fd);
      error = "no GBM device for the EGL display (" + node + ")";
      return false;
    }
    m_gbm = std::shared_ptr<gbm_device>(gbm, [fd](gbm_device* d) {
      gbm_device_destroy(d);
      close(fd);
    });
    LeaveOutAuxiliaryPlanes(gbm, m_eglModifiers);
    m_info.layoutWhy = LeaveOutAuxiliaryPlanes(gbm, m_modifiers);
    SetPlatformHost(m_display, m_context, m_major, m_minor, false);
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
    m_info.device = "OpenGL ES " + std::to_string(m_major) + "." + std::to_string(m_minor);
    m_info.bufferCount = m_count;
    m_info.scanout = m_scanout;
    return true;
  }

  std::unique_ptr<SGuard> Bind() override
  {
    if (m_qtContext)
      m_qtContext->makeCurrent(m_surface.get());
    return std::make_unique<SGuard>();
  }

  bool CreateDevice(QQuickWindow& window, std::string& error) override
  {
    if (DebugFail("gl-start"))
    {
      error = "KODI_DEBUG_FAIL=gl-start";
      return false;
    }
    m_qtContext = std::make_unique<QOpenGLContext>();
    if (!m_qtContext->create())
    {
      error = "could not create Qt's context";
      return false;
    }
    m_surface = std::make_unique<QOffscreenSurface>();
    m_surface->setFormat(m_qtContext->format());
    m_surface->create();
    if (!m_qtContext->makeCurrent(m_surface.get()))
    {
      error = "could not make Qt's context current";
      return false;
    }
    window.setGraphicsDevice(QQuickGraphicsDevice::fromOpenGLContext(m_qtContext.get()));
    return true;
  }

  bool CreateTargets(QQuickRenderControl& control, QSize size, std::string& error) override
  {
    ReleaseTargets();
    std::vector<std::shared_ptr<SBufferMemory>> memories;
    for (int i = 0; i < m_count; ++i)
    {
      STarget t;
      if (!Allocate(size, t, error))
      {
        m_pool->Reset({});
        return false;
      }
      memories.push_back(t.memory);
      m_targets.push_back(std::move(t));
    }
    m_pool->Reset(std::move(memories));
    m_size = size;
    m_current = -1;
    const BufferInfo& info = m_targets[0].memory->info;
    m_info.modifier = info.modifier;
    m_info.modifierName = ModifierName(info.modifier);
    m_info.planeCount = info.planeCount;
    SetRatio(*control.window(), m_ratio);
    return true;
  }

  void SetRatio(QQuickWindow& window, qreal ratio) override
  {
    m_ratio = ratio;
    if (!m_targets.empty())
      window.setRenderTarget(Target(std::max(m_current, 0)));
  }

  bool BeginFrame(QQuickWindow& window) override
  {
    const int index = m_pool->BeginDraw([](const SBufferMemory& memory) {
      const int fences = ExportFencesForWrite(memory.info.planes[0].fd);
      const bool idle = Signalled(fences);
      if (fences >= 0)
        close(fences);
      return idle;
    });
    if (index < 0)
    {
      ++m_info.starved;
      return false;
    }
    m_current = index;
    if (!m_qtContext->makeCurrent(m_surface.get()))
    {
      m_pool->EndDraw(index, false, -1);
      return false;
    }

    // Whoever still reads the buffer: the host's GL, the engine, another process.
    const int readers = ExportFencesForWrite(m_targets[index].memory->info.planes[0].fd);
    if (!Signalled(readers))
    {
      const EGLint attribs[] = {EGL_SYNC_NATIVE_FENCE_FD_ANDROID, readers, EGL_NONE};
      EGLSyncKHR sync = m_egl.createSync(m_display, EGL_SYNC_NATIVE_FENCE_ANDROID, attribs);
      if (sync != EGL_NO_SYNC_KHR)
      {
        // EGL owns the sync file now.
        m_egl.waitSync(m_display, sync, 0);
        m_egl.destroySync(m_display, sync);
        ++m_info.readerWaits;
      }
      else
      {
        pollfd p{readers, POLLIN, 0};
        poll(&p, 1, -1);
        close(readers);
      }
    }
    else if (readers >= 0)
      close(readers);

    window.setRenderTarget(Target(index));
    return true;
  }

  bool EndFrame() override
  {
    EGLSyncKHR sync = m_egl.createSync(m_display, EGL_SYNC_NATIVE_FENCE_ANDROID, nullptr);
    glFlush();
    int done = -1;
    if (sync != EGL_NO_SYNC_KHR)
    {
      done = m_egl.dupFence(m_display, sync);
      m_egl.destroySync(m_display, sync);
    }
    // Without a fence the frame has to be complete when it is published.
    if (done < 0)
      glFinish();
    else
      ImportWriteFence(m_targets[m_current].memory->info.planes[0].fd, done);
    m_pool->EndDraw(m_current, true, done);
    ++m_info.drawn;
    return true;
  }

  bool BeginSync(QQuickWindow&) override { return m_qtContext->makeCurrent(m_surface.get()); }

  void Release() override
  {
    ReleaseTargets();
    if (m_pool)
      m_pool->Reset({});
    if (m_qtContext)
      m_qtContext->doneCurrent();
  }

private:
  void Relax(const std::string& why)
  {
    m_info.consumersMissed = why;
    m_modifiers = m_eglModifiers;
    m_scanout = false;
    m_info.scanout = false;
  }

  bool Allocate(QSize size, STarget& t, std::string& error)
  {
    const auto create = [&]
    {
      return gbm_bo_create_with_modifiers2(
          m_gbm.get(), size.width(), size.height(), GBM_FORMAT_ABGR8888, m_modifiers.data(),
          static_cast<unsigned>(m_modifiers.size()),
          GBM_BO_USE_RENDERING | (m_scanout ? GBM_BO_USE_SCANOUT : 0));
    };
    gbm_bo* bo = create();
    if (!bo && m_optional && (m_scanout || m_modifiers != m_eglModifiers))
    {
      Relax("GBM allocates none of the consumers' layouts for them (errno " +
            std::to_string(errno) + ")");
      bo = create();
    }
    if (!bo)
    {
      error = "gbm_bo_create_with_modifiers2 failed (errno " + std::to_string(errno) + ")";
      return false;
    }
    t.memory = std::make_shared<SBufferMemory>();
    t.memory->free = [bo, gbm = m_gbm] { gbm_bo_destroy(bo); };
    BufferInfo& info = t.memory->info;
    info.id = NextBufferId();
    info.width = static_cast<uint32_t>(size.width());
    info.height = static_cast<uint32_t>(size.height());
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
    for (int i = 0; i < planes; ++i)
    {
      info.planes[i].fd = gbm_bo_get_fd_for_plane(bo, i);
      info.planes[i].offset = gbm_bo_get_offset(bo, i);
      info.planes[i].stride = gbm_bo_get_stride_for_plane(bo, i);
      if (info.planes[i].fd < 0)
      {
        error = "gbm_bo_get_fd_for_plane failed";
        return false;
      }
    }
    t.image = CreateEglImage(m_display, info);
    t.texture = t.image != EGL_NO_IMAGE_KHR ? CreateImageTexture(t.image) : 0;
    if (t.texture == 0)
    {
      if (t.image != EGL_NO_IMAGE_KHR)
        m_egl.destroyImage(m_display, t.image);
      error = "Qt's context cannot render into modifier " + ModifierName(info.modifier);
      return false;
    }
    return true;
  }

  QQuickRenderTarget Target(int index) const
  {
    QQuickRenderTarget target =
        QQuickRenderTarget::fromOpenGLTexture(m_targets[index].texture, m_size);
    target.setDevicePixelRatio(m_ratio);
    // Buffers have row 0 at the top.
    target.setMirrorVertically(true);
    return target;
  }

  void ReleaseTargets()
  {
    for (STarget& t : m_targets)
    {
      glDeleteTextures(1, &t.texture);
      m_egl.destroyImage(m_display, t.image);
    }
    m_targets.clear();
  }

  EGLDisplay m_display;
  void* m_context;
  GLint m_major{0};
  GLint m_minor{0};
  int m_count;
  std::vector<uint64_t> m_consumers;
  bool m_scanout;
  bool m_optional;
  std::shared_ptr<CBufferPool> m_pool;
  VulkanInfo& m_info;
  SEgl m_egl;
  std::vector<uint64_t> m_eglModifiers;
  std::vector<uint64_t> m_modifiers;
  std::shared_ptr<gbm_device> m_gbm;
  std::unique_ptr<QOpenGLContext> m_qtContext;
  std::unique_ptr<QOffscreenSurface> m_surface;
  std::vector<STarget> m_targets;
  QSize m_size;
  qreal m_ratio{1.0};
  int m_current{-1};
};

} // namespace

std::unique_ptr<IRenderer> KODI::QTUI::CreateGlBufferRenderer(void* eglDisplay,
                                                              void* eglContext,
                                                              const VulkanOptions& options,
                                                              std::shared_ptr<CBufferPool> pool,
                                                              VulkanInfo& info)
{
  return std::make_unique<CGlBufferRenderer>(eglDisplay, eglContext, options,
                                             std::move(pool), info);
}

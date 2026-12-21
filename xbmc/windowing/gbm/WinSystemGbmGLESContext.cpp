/*
 *  Copyright (C) 2005-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "WinSystemGbmGLESContext.h"
#include "cores/VideoPlayer/VideoRenderers/DVPresenterFrame.h"
#include "cores/VideoPlayer/VideoRenderers/DVPrivateOverlay.h"
#include "cores/VideoPlayer/VideoRenderers/DVEngineSettings.h"
#include "cores/VideoPlayer/VideoRenderers/DVPrivateVulkan.h"

#include "OptionalsReg.h"
#include "ServiceBroker.h"
#include "cores/RetroPlayer/process/gbm/RPProcessInfoGbm.h"
#include "cores/RetroPlayer/rendering/VideoRenderers/RPRendererDMAOpenGLES.h"
#include "cores/RetroPlayer/rendering/VideoRenderers/RPRendererFBO.h"
#include "cores/RetroPlayer/rendering/VideoRenderers/RPRendererOpenGLES.h"
#include "cores/VideoPlayer/DVDCodecs/DVDFactoryCodec.h"
#include "cores/VideoPlayer/DVDCodecs/Video/DVDVideoCodecDRMPRIME.h"
#include "cores/VideoPlayer/Process/gbm/ProcessInfoGBM.h"
#include "cores/VideoPlayer/VideoRenderers/HwDecRender/RendererDRMPRIME.h"
#include "cores/VideoPlayer/VideoRenderers/HwDecRender/RendererDRMPRIMEGLES.h"
#include "cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.h"
#include "cores/VideoPlayer/VideoRenderers/RenderFactory.h"
#include "guilib/GUIComponent.h"
#include "guilib/GUIWindowManager.h"
#include "rendering/gles/GuiCompositeShaderGLES.h"
#include "rendering/gles/ScreenshotSurfaceGLES.h"

extern "C"
{
#include <libavutil/pixfmt.h>
}
#include "utils/BufferObjectFactory.h"
#include "utils/DMAHeapBufferObject.h"
#include "utils/DumbBufferObject.h"
#include "utils/FrameStats.h"
#include "utils/GBMBufferObject.h"
#include "utils/UDMABufferObject.h"
#include "utils/XTimeUtils.h"
#include "utils/log.h"
#include "windowing/WindowSystemFactory.h"

#include <algorithm>
#include <cerrno>
#include <mutex>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>
#ifdef HAVE_DVBRIDGE
#include "ServiceBroker.h"
#include "application/ApplicationComponents.h"
#include "application/ApplicationPlayer.h"
#include "cores/VideoPlayer/DVDCodecs/Video/DVPlaybackPolicy.h"
#include "cores/VideoPlayer/DVDCodecs/Video/DVOutputSettings.h"
#include "cores/VideoPlayer/DVDCodecs/Video/DVStreamTelemetry.h"
#include "cores/VideoPlayer/DVDCodecs/Video/DVHDR10PlusToDovi.h"
#if defined(HAVE_LIBVA)
#include "cores/VideoPlayer/DVDCodecs/Video/VAAPI.h"
#endif
#include "cores/VideoPlayer/DVDStreamInfo.h"
#include "cores/VideoSettings.h"
#include "drm/DRMAtomic.h"
#include "dialogs/GUIDialogKaiToast.h"
#include "messaging/ApplicationMessenger.h"
#include "resources/LocalizeStrings.h"
#include "resources/ResourcesComponent.h"
#include "settings/DisplaySettings.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "settings/lib/Setting.h"
#include "utils/StringUtils.h"
#include "windowing/GraphicContext.h"

#include <atomic>
#include <chrono>
#endif

#include <drm_fourcc.h>
#include <gbm.h>
#include <linux/dma-buf.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

using namespace KODI::WINDOWING::GBM;

using namespace std::chrono_literals;

CWinSystemGbmGLESContext::CWinSystemGbmGLESContext()
  : CWinSystemGbmEGLContext(EGL_PLATFORM_GBM_MESA, "EGL_MESA_platform_gbm")
{
}

CWinSystemGbmGLESContext::~CWinSystemGbmGLESContext()
{
#ifdef HAVE_DVBRIDGE
  HoldPresenter("the window system ends");
  m_presenter.reset();
#endif
}

void CWinSystemGbmGLESContext::Register()
{
  CWindowSystemFactory::RegisterWindowSystem(CreateWinSystem, "gbm");
}

std::unique_ptr<CWinSystemBase> CWinSystemGbmGLESContext::CreateWinSystem()
{
  return std::make_unique<CWinSystemGbmGLESContext>();
}

bool CWinSystemGbmGLESContext::InitWindowSystem()
{
#ifdef HAVE_DVBRIDGE
  // Settings > Player > Dolby Vision engine switches, before anything reads them.
  DVEngineSettings::Register();
#endif
  VIDEOPLAYER::CRendererFactory::ClearRenderer();
  CDVDFactoryCodec::ClearHWAccels();
  CLinuxRendererGLES::Register();
  RETRO::CRPProcessInfoGbm::Register();
  RETRO::CRPProcessInfoGbm::RegisterRendererFactory(new RETRO::CRendererFactoryDMAOpenGLES);
  RETRO::CRPProcessInfoGbm::RegisterRendererFactory(new RETRO::CRendererFactoryOpenGLES);
  RETRO::CRPProcessInfoGbm::RegisterRendererFactory(new RETRO::CRendererFactoryFBO);

  // GLES 3.0 required for 10-bit texture format support (GL_RGB10_A2, GL_R16UI, etc.)
  // Fall back to GLES 2.0 for devices that don't support GLES 3.0 (e.g. lima driver)
  if (!CWinSystemGbmEGLContext::InitWindowSystemEGL(EGL_OPENGL_ES3_BIT, EGL_OPENGL_ES_API))
  {
    if (!CWinSystemGbmEGLContext::InitWindowSystemEGL(EGL_OPENGL_ES2_BIT, EGL_OPENGL_ES_API))
    {
      return false;
    }
  }

#ifdef HAVE_DVBRIDGE
  bool atomic = std::dynamic_pointer_cast<CDRMAtomic>(m_DRM) != nullptr;
#ifdef HAVE_DEBUG_TOOLS
  // KODI_DEBUG_FAIL=present (debug): as without atomic modesetting
  if (const char* debugFail = std::getenv("KODI_DEBUG_FAIL"))
    atomic = atomic &&
             ("," + std::string(debugFail) + ",").find(",present,") == std::string::npos;
#endif
  if (CDVPresenter::Enabled() && !atomic)
    CLog::Log(LOGWARNING, "Presenter: off, the display has no atomic modesetting");
  else if (CDVPresenter::Enabled())
  {
    if (!m_presenter)
      m_presenter = std::make_unique<CDVPresenter>([this] { return PresenterRefresh(); });
    // The display is the presenter's while it is engaged: anyone else changing it parks it.
    m_DRM->SetClaim(
        [this]
        {
          if (m_presenter->Engaged() && !m_presenter->OnPresenterThread())
            HoldPresenter("the display changes");
        });
  }
#endif

  bool general, deepColor;
  m_vaapiProxy.reset(GBM::VaapiProxyCreate(m_DRM->GetRenderNodeFileDescriptor()));
  GBM::VaapiProxyConfig(m_vaapiProxy.get(), m_eglContext.GetEGLDisplay());
  GBM::VAAPIRegisterRenderGLES(m_vaapiProxy.get(), general, deepColor);

  if (general)
  {
    GBM::VAAPIRegister(m_vaapiProxy.get(), deepColor);
  }

  CRendererDRMPRIMEGLES::Register();
  CRendererDRMPRIME::Register();
  CDVDVideoCodecDRMPRIME::Register();
  VIDEOPLAYER::CProcessInfoGBM::Register();

  CScreenshotSurfaceGLES::Register();

  CBufferObjectFactory::ClearBufferObjects();
  CDumbBufferObject::Register();
#if defined(HAS_GBM_BO_MAP)
  CGBMBufferObject::Register();
#endif
#if defined(HAVE_LINUX_MEMFD) && defined(HAVE_LINUX_UDMABUF)
  CUDMABufferObject::Register();
#endif
#if defined(HAVE_LINUX_DMA_HEAP)
  CDMAHeapBufferObject::Register();
#endif

  return true;
}

bool CWinSystemGbmGLESContext::SetFullScreen(bool fullScreen,
                                             RESOLUTION_INFO& res,
                                             bool blankOtherDisplays)
{
  bool swap = true;
#ifdef HAVE_DVBRIDGE
  HoldPresenter("the mode changes");
  // One HDMI change per transition, when the raster size stays the same: a DV stop held for
  // this refresh restore restores its signal in this mode change, and a refresh switch for a
  // stream that will use native output leaves the mode to the bridge's first commit. Both
  // happen in CompleteModeset().
  const bool sameSize = res.iWidth == m_nWidth && res.iHeight == m_nHeight;
  // The menu output stays through a refresh change, except one for a video that will not use
  // native output: that restores the signal in the mode change, as a held stop does.
  const bool keepMenu = m_dvMenu && sameSize &&
                        (DVBRIDGE::NativeOutputExpected() || !DVBRIDGE::VideoModesetExpected());
  if (m_dvMenu && sameSize && !keepMenu)
    m_dvExitPending = true;
  m_dvMenuFailed = false;
  m_dvRestoreWithModeset = m_dvExitPending && sameSize;
  m_dvExitPending = false;
  if (!m_dvRestoreWithModeset && !keepMenu)
  {
    if (!EndDVBridge())
      return false;
    m_dvBridge.reset();
  }
  m_dvMenuModeset = keepMenu;
  // (SDR output has no signal change to join with the mode's: its mode is set as any other.)
  m_dvModesetDeferred = !keepMenu && !m_dvRestoreWithModeset && sameSize && res.iWidth == 3840 &&
                        res.iHeight == 2160 && DVBRIDGE::NativeOutputExpected() &&
                        DVOutput() != DVBRIDGE::OutputMode::SDR;
  swap = !m_dvRestoreWithModeset && !m_dvModesetDeferred && !keepMenu;
#endif
  if (res.iWidth != m_nWidth || res.iHeight != m_nHeight)
  {
    CLog::Log(LOGDEBUG, "CWinSystemGbmGLESContext::{} - resolution changed, creating a new window",
              __FUNCTION__);
    CreateNewWindow("", fullScreen, res);
  }

  if (swap && !m_eglContext.TrySwapBuffers())
  {
    CEGLUtils::Log(LOGERROR, "eglSwapBuffers failed");
    throw std::runtime_error("eglSwapBuffers failed");
  }

  CWinSystemGbm::SetFullScreen(fullScreen, res, blankOtherDisplays);
  CRenderSystemGLES::ResetRenderSystem(res.iWidth, res.iHeight);

  return true;
}

#if defined(HAVE_DVBRIDGE) && defined(HAVE_DEBUG_TOOLS)
namespace
{
// Debugging: the rows of a linear scanout buffer the display shows, written as they are.
void DumpScanout(gbm_bo* bo, int64_t pts, const std::string& path)
{
  const int fd = bo ? gbm_bo_get_fd(bo) : -1;
  if (fd < 0)
    return;
  const uint32_t stride = gbm_bo_get_stride(bo), height = gbm_bo_get_height(bo);
  const size_t row = static_cast<size_t>(gbm_bo_get_width(bo)) * 4, size = size_t{stride} * height;
  void* map = mmap(nullptr, size, PROT_READ, MAP_SHARED, fd, 0);
  FILE* file = map != MAP_FAILED ? fopen(path.c_str(), "wb") : nullptr;
  if (file)
  {
    dma_buf_sync sync{DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ};
    ioctl(fd, DMA_BUF_IOCTL_SYNC, &sync);
    for (uint32_t y = 0; y < height; ++y)
      fwrite(static_cast<const char*>(map) + size_t{y} * stride, 1, row, file);
    sync.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ;
    ioctl(fd, DMA_BUF_IOCTL_SYNC, &sync);
    fclose(file);
  }
  CLog::Log(LOGINFO, "Scanout dump: {} {} (pts={})", path, file ? "written" : "failed", pts);
  if (map != MAP_FAILED)
    munmap(map, size);
  close(fd);
}

// A tiled one's planes (new descriptors, closed by DumpScanoutGL): the CPU cannot read its layout.
CEGLImage::EglAttrs ScanoutPlanes(gbm_bo* bo)
{
  CEGLImage::EglAttrs attrs;
  attrs.width = static_cast<int>(gbm_bo_get_width(bo));
  attrs.height = static_cast<int>(gbm_bo_get_height(bo));
  attrs.format = gbm_bo_get_format(bo);
  const int planes = gbm_bo_get_plane_count(bo);
  for (int i = 0; i < std::min(planes, CEGLImage::MAX_NUM_PLANES); ++i)
    attrs.planes[i] = {gbm_bo_get_fd_for_plane(bo, i), static_cast<int>(gbm_bo_get_offset(bo, i)),
                       static_cast<int>(gbm_bo_get_stride_for_plane(bo, i)), gbm_bo_get_modifier(bo)};
  return attrs;
}

// Read through GL in the same bytes as DumpScanout: imported with its modifier and read back from
// a framebuffer. The GL context must be current.
void DumpScanoutGL(EGLDisplay display, const CEGLImage::EglAttrs& attrs, int64_t pts,
                   const std::string& path)
{
  CEGLImage image(display);
  std::vector<uint8_t> pixels;
  GLint framebuffer = 0, texture = 0;
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &framebuffer);
  glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
  GLuint tex = 0, fbo = 0;
  if (attrs.planes[0].fd >= 0 && image.CreateImage(attrs))
  {
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    image.UploadImage(GL_TEXTURE_2D);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE)
    {
      pixels.resize(size_t{4} * attrs.width * attrs.height);
      glReadPixels(0, 0, attrs.width, attrs.height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
      // RGBA to XRGB8888's bytes (B, G, R, X)
      for (size_t i = 0; i < pixels.size(); i += 4)
        std::swap(pixels[i], pixels[i + 2]);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glBindTexture(GL_TEXTURE_2D, texture);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    image.DestroyImage();
  }
  for (const auto& plane : attrs.planes)
    if (plane.fd >= 0)
      close(plane.fd);
  FILE* file = !pixels.empty() ? fopen(path.c_str(), "wb") : nullptr;
  if (file)
  {
    fwrite(pixels.data(), 1, pixels.size(), file);
    fclose(file);
  }
  CLog::Log(LOGINFO, "Scanout dump: {} {} (pts={}, modifier {:#x}, through GL)", path,
            file ? "written" : "failed", pts, attrs.planes[0].modifier);
}
} // namespace

void DVBRIDGE::RequestScanoutDump(const std::string& path)
{
  if (auto* window = dynamic_cast<CWinSystemGbmGLESContext*>(CServiceBroker::GetWinSystem()))
    window->RequestScanoutDump(path);
}
#endif

bool CWinSystemGbmGLESContext::GetNextPresentation(int64_t& timeNs, int64_t& periodNs)
{
#ifdef HAVE_DVBRIDGE
  if (m_presenter && m_presenter->Engaged() && m_presenterGui)
  {
    // From the vertical blank the presenter read last: the driver would answer only after the
    // commit in progress. The presenter has been idle when that is older than a second.
    periodNs = m_presenterPeriodNs;
    if (periodNs <= 0)
      return false;
    const int64_t now = std::chrono::duration_cast<std::chrono::nanoseconds>(
                            std::chrono::steady_clock::now().time_since_epoch())
                            .count();
    int64_t vblank = m_guiVBlankNs;
    if (now - vblank > 1'000'000'000)
    {
      uint64_t sequence = 0, ns = 0;
      if (!m_DRM->VBlank(sequence, ns))
        return false;
      vblank = static_cast<int64_t>(ns);
    }
    vblank += std::max<int64_t>(now - vblank, 0) / periodNs * periodNs;
    // A page waiting or being committed is shown first: the next one a refresh later.
    timeNs = vblank + (m_guiPages.Undecided() ? 2 : 1) * periodNs;
    return true;
  }
  if (m_presenter && m_presenter->Engaged() && m_presenter->NextPresentation(timeNs, periodNs))
  {
    // Until its first refresh after engaging, the presenter's last vertical blank is from before
    // it parked, perhaps in another mode: the driver's is used then.
    const int64_t now = std::chrono::duration_cast<std::chrono::nanoseconds>(
                            std::chrono::steady_clock::now().time_since_epoch())
                            .count();
    if (now - timeNs < periodNs)
      return true;
  }
#endif
  return CWinSystemGbmEGLContext::GetNextPresentation(timeNs, periodNs);
}

void CWinSystemGbmGLESContext::PresentRender(bool rendered, bool videoLayer)
{
  if (!m_bRenderCreated)
    return;
  CFrameStats::Enter(CFrameStats::Phase::PRESENT_SWAP);

#ifdef HAVE_DVBRIDGE
  // The bridge paths below return before the display reset at the end of this function. A
  // pending reset is still due once its delay has passed: without it VideoPlayer and ActiveAE
  // stay in their display-lost state while the bridge keeps presenting the held frame.
  const auto sendPendingDisplayReset = [this]()
  {
    if (m_dispReset && m_dispResetTimer.IsTimePast())
    {
      CLog::Log(LOGDEBUG,
                "CWinSystemGbmGLESContext::PresentRender - Sending display reset to all clients");
      m_dispReset = false;
      CWinSystemGbm::OnResetDisplay();
    }
  };

#ifdef HAVE_DEBUG_TOOLS
  {
    std::unique_lock lock(m_scanoutDumpLock);
    if (m_scanoutDumpPlanes)
      DumpScanoutGL(GetEGLDisplay(), *std::exchange(m_scanoutDumpPlanes, {}), m_scanoutDumpPts,
                    std::exchange(m_scanoutDump, {}));
  }
#endif

  if (m_presenter)
  {
    if (m_presenter->Engaged() &&
        !(m_presenterGui ? PresenterGuiSteady(videoLayer) : PresenterSteady(false)))
      HoldPresenter("the output changes");
    if (m_presenterWasEngaged && !m_presenter->Engaged())
      ResumeFromPresenter();
  }

  if (m_dvExitPending)
  {
    m_dvRestorePending = false;
    if (!m_dvExitDeadline.IsTimePast())
    {
      // Hold the last DV frame until the refresh restore: GUI pixels must never be scanned
      // out under the DV signal.
      CFrameStats::Enter(CFrameStats::Phase::PRESENT_SLEEP);
      KODI::TIME::Sleep(10ms);
      sendPendingDisplayReset();
      return;
    }
    CLog::Log(LOGINFO, "DVBridge: no refresh restore followed the stop, restoring the signal alone");
    if (EndDVBridge())
      m_dvBridge.reset();
    sendPendingDisplayReset();
    return;
  }

  if (m_dvMenu)
  {
    m_dvRestorePending = false;
    PresentDVMenu(rendered);
    sendPendingDisplayReset();
    return;
  }
  if (m_dvRestorePending && m_dvState.Captured())
  {
    // The signal is still the tunnel's and no GUI page is shown under it. The restore is
    // tried again, spaced by the output's retry delay like any rejected commit.
    auto drm = std::dynamic_pointer_cast<CDRMAtomic>(m_DRM);
    if ((!drm || drm->DVRetryReady()) && EndDVBridge())
    {
      m_dvBridge.reset();
      CLog::Log(LOGINFO, "DVBridge: normal display restored on a later attempt");
    }
    else
    {
      CFrameStats::Enter(CFrameStats::Phase::PRESENT_SLEEP);
      KODI::TIME::Sleep(10ms);
    }
    sendPendingDisplayReset();
    return;
  }
  if (m_dvState.Captured())
  {
    if (m_presenter && m_presenter->Engaged())
    {
      PresentWithPresenter();
      sendPendingDisplayReset();
      return;
    }
    if (PresentDVFrame())
    {
      if (m_presenter && m_presenterRetry.IsTimePast() && PresenterSteady(true))
        EngagePresenter();
    }
    else
    {
      // No commit paced this pass (no picture yet, one the engine does not take, a rejected
      // commit or its retry delay): without a pause the main loop would spin.
      CFrameStats::Enter(CFrameStats::Phase::PRESENT_SLEEP);
      KODI::TIME::Sleep(10ms);
    }
    sendPendingDisplayReset();
    return;
  }

  if (m_dvModesetDeferred)
  {
    if (!m_dvModesetDeadline.IsTimePast())
    {
      // The selected mode waits for the bridge's first commit; a GUI flip would commit it now
      // and make the TV change mode twice.
      CFrameStats::Enter(CFrameStats::Phase::PRESENT_SLEEP);
      KODI::TIME::Sleep(10ms);
      sendPendingDisplayReset();
      return;
    }
    m_dvModesetDeferred = false;
    CLog::Log(LOGINFO, "DVBridge: native output did not start, committing the refresh change alone");
  }

  if (m_presenter && m_presenter->Engaged() && m_presenterGui)
  {
    PresentGuiWithPresenter(rendered);
    sendPendingDisplayReset();
    return;
  }
#endif

  if (rendered || videoLayer)
  {
    // A frame committed without waiting reaches the screen a vblank later
    bool async = !videoLayer && m_eglFence && !m_lowLatencyPresentation;
    if (rendered)
    {
#if defined(EGL_ANDROID_native_fence_sync) && defined(EGL_KHR_fence_sync)
      if (async)
      {
        int fd = m_DRM->TakeOutFenceFd();
        if (fd != -1)
        {
          m_eglFence->CreateKMSFence(fd);
          m_eglFence->WaitSyncGPU();
        }

        m_eglFence->CreateGPUFence();
      }
#endif

      if (!m_eglContext.TrySwapBuffers())
      {
        CEGLUtils::Log(LOGERROR, "eglSwapBuffers failed");
        throw std::runtime_error("eglSwapBuffers failed");
      }

#if defined(EGL_ANDROID_native_fence_sync) && defined(EGL_KHR_fence_sync)
      if (async)
      {
        int fd = m_eglFence->FlushFence();
        m_DRM->SetInFenceFd(fd);

        CFrameStats::Enter(CFrameStats::Phase::PRESENT_FENCE);
        m_eglFence->WaitSyncCPU();
      }
#endif
    }

    CFrameStats::Enter(CFrameStats::Phase::PRESENT_COMMIT);
    CWinSystemGbm::FlipPage(rendered, videoLayer, async);
#ifdef HAVE_DVBRIDGE
    if (rendered)
      ReleaseShownGuiPage();
    if (m_presenter && rendered && m_presenterRetry.IsTimePast() && PresenterGuiSteady(videoLayer))
      EngageGuiPresenter();
#endif
  }
  else
  {
    CFrameStats::Enter(CFrameStats::Phase::PRESENT_SLEEP);
    KODI::TIME::Sleep(10ms);
  }

  if (m_dispReset && m_dispResetTimer.IsTimePast())
  {
    m_dispReset = false;
    CWinSystemGbm::OnResetDisplay();
  }
}

#ifdef HAVE_DVBRIDGE
bool CWinSystemGbmGLESContext::PresentDVFrame()
{
  bool presented = false;
  // EGL's window framebuffer has a bottom-left GL origin, while transport
  // metadata is indexed from the top-left of the HDMI raster.
  auto drm = std::dynamic_pointer_cast<CDRMAtomic>(m_DRM);
  bool queued = false;
  if (m_dvFrame && m_dvBridge && m_dvBridge->Held())
  {
    // The picture on screen was asked for again: there is nothing to commit. The refresh
    // still passes here, as it does inside a blocking commit, so the main loop keeps its pace.
    if (drm)
      drm->WaitDVRefresh();
    presented = drm != nullptr;
  }
  else if (m_dvFrame && m_dvBridge && m_dvBridge->GetPrivateScanout())
  {
    // The engine's picture: HDR10 when it made one (its signal), else Dolby Vision; or an
    // ordinary SDR picture, whose state has no signal to change (SetSignal, SetHDR10Plus).
    DVBRIDGE::TunnelHDR10Signal signal;
    const bool hdr10 = DVBRIDGE::playbackTunnelHDR10.load() && DVBRIDGE::CurrentTunnelHDR10(signal);
    if (DVBRIDGE::playbackTunnelHDR10.load() && !hdr10 && !m_dvTunnelHDR10Warned)
    {
      m_dvTunnelHDR10Warned = true;
      CLog::Log(LOGWARNING, "DVBridge: HDR10 asked for, but the engine made a Dolby Vision picture; sent as Dolby Vision");
    }
    // Dolby Vision -> HDR10+: the picture's HDR10+ packet in the same commit as the picture.
    // Turning HDR10+ on or off is a modeset for the kernel.
    const bool hdr10plus = hdr10 && DVBRIDGE::playbackTunnelHDR10Plus.load();
    DVBRIDGE::TunnelHDR10PlusPacket packet;
    if (hdr10plus)
      packet = DVBRIDGE::CurrentTunnelHDR10Plus();
    // Player-led Dolby Vision: the picture the engine made so (DVBRIDGE_TUNNEL_FORMAT lldv).
    const bool lldvOutput = DVBRIDGE::playbackTunnelLLDV.load();
    const bool lldv = lldvOutput && DVBRIDGE::pictureLLDV.load();
    if (lldvOutput && !lldv && !m_dvTunnelLLDVWarned)
    {
      m_dvTunnelLLDVWarned = true;
      CLog::Log(LOGWARNING, "DVBridge: player-led Dolby Vision asked for, but the engine made a "
                "Dolby Vision picture; sent as Dolby Vision");
    }
    bool toggled = false;
    bool signalChanged = false;
    presented = drm && m_dvState.SetSignal(*drm, hdr10 ? &signal : nullptr, lldv, signalChanged) &&
                m_dvState.SetHDR10Plus(*drm, hdr10plus ? &packet : nullptr, toggled);
    const bool packetStaged = presented && m_dvState.HDR10PlusStaged();
    // (e.g. the first HDR10 picture after the startup signal's Dolby Vision black frame)
    if (presented && (toggled || signalChanged))
      drm->RequireDVModeset();
    // An SDR picture's gamut is signalled with it (the connector's Colorspace); changing it
    // is a modeset for the kernel.
    const bool sdrBT2020 = !m_dvState.Tunnel() && DVBRIDGE::pictureSDRBT2020.load();
    bool gamutChanged = false;
    presented = presented && m_dvState.SetSDRGamut(*drm, sdrBT2020, gamutChanged);
    if (presented && gamutChanged)
      drm->RequireDVModeset();
    // DV_PRIVATE_NONBLOCK=1: a picture of a stable scanout is queued instead of waited for,
    // so the next one is prepared while the GPU finishes this one. It is committed one
    // refresh after its preparation began (the queued flip's completion is that refresh),
    // always, so every picture takes the same two refreshes from the render manager's
    // choice to the screen (GetFrameLatencyAdjustment). A mode or signal change and
    // HDR10+ output commit blocking as ever, after the queued flip.
    const bool queue = presented && DVQueueing() && drm->DVScanoutStable() && !packetStaged;
    if (queue)
      drm->WaitDVRefresh();
    presented = presented && FlipDVBridgePage(m_dvState, false, m_dvBridge->GetPrivateScanout(),
                                              queue ? &queued : nullptr);
#ifdef HAVE_DEBUG_TOOLS
    if (presented)
    {
      std::unique_lock lock(m_scanoutDumpLock);
      int64_t pts = 0;
      gbm_bo* bo = m_dvBridge->GetPrivateScanout(&pts);
      const uint64_t modifier = bo ? gbm_bo_get_modifier(bo) : DRM_FORMAT_MOD_INVALID;
      if (bo && !m_scanoutDump.empty() && !m_scanoutDumpPlanes)
      {
        if (modifier == DRM_FORMAT_MOD_LINEAR || modifier == DRM_FORMAT_MOD_INVALID)
          DumpScanout(bo, pts, std::exchange(m_scanoutDump, {}));
        // GL is the main thread's: it reads the presenter's picture in its next PresentRender
        else if (m_presenter && m_presenter->OnPresenterThread())
        {
          m_scanoutDumpPlanes = ScanoutPlanes(bo);
          m_scanoutDumpPts = pts;
        }
        else
          DumpScanoutGL(GetEGLDisplay(), ScanoutPlanes(bo), pts, std::exchange(m_scanoutDump, {}));
      }
    }
#endif
    if (packetStaged)
      TunnelHDR10PlusPresented(presented);
    else if (hdr10)
      TunnelHDR10Presented(presented);
    else if (lldvOutput)
      TunnelLLDVPresented(presented && lldv);
    else if (sdrBT2020)
      SDRBT2020Presented(presented);
  }
  if (m_dvBridge)
    m_dvBridge->Presented(presented, queued);
  m_dvFrame = false;
  if (presented)
    m_dvModesetDeferred = false;
  return presented;
}

bool CWinSystemGbmGLESContext::PresenterSteady(bool engaging) const
{
  const auto drm = std::dynamic_pointer_cast<CDRMAtomic>(m_DRM);
  return m_presenterSource.load() && drm && m_dvBridge && m_dvVideo && m_dvState.Captured() &&
         !m_dvMenu && !m_dvStartup && !m_dvExitPending && !m_dvRestorePending &&
         !m_dvModesetDeferred && m_nativeGuiCoverage &&
         m_guiBufferCount == CDVGuiMailbox::kSlots && m_guiRasterReady && !DVQueueing() &&
         (!engaging || drm->DVScanoutStable());
}

namespace
{
int64_t RefreshPeriodNs(const drmModeModeInfo* mode)
{
  return mode && mode->clock ? int64_t{mode->htotal} * mode->vtotal * 1000000 / mode->clock : 0;
}
} // namespace

void CWinSystemGbmGLESContext::EngagePresenter()
{
  m_presenterPeriodNs = RefreshPeriodNs(m_DRM->GetSelectedMode());
  if (m_presenterPeriodNs <= 0)
    return;
  m_presenterGui = false;
  m_guiBuffers[m_guiSlot].clean = m_guiFboClean;
  m_guiMailbox.Start({m_guiSlot, m_guiFboClean, m_guiWrites});
  m_guiSlotDrawn = false;
  m_presenterUnprepared = 0;
  m_presenterSource.load()->SetPresenterEngaged(true);
  m_presenterWasEngaged = true;
  m_presenterGaveBack = false;
  m_presenter->Engage();
}

void CWinSystemGbmGLESContext::HoldPresenter(const char* reason)
{
  if (!m_presenter)
    return;
  m_presenter->Park(reason);
  if (auto* source = m_presenterSource.load())
    source->SetPresenterEngaged(false);
  if (!m_presenter->OnPresenterThread())
    DropGuiPages(m_guiPages.CloseExternal());
}

void CWinSystemGbmGLESContext::ResumeFromPresenter()
{
  HoldPresenter("resumed");
  if (m_presenterGui)
  {
    SettleGuiPages();
    // A page the presenter did not take is drawn again and committed here.
    if (auto page = m_guiPages.Withdraw())
    {
      DropGuiPage(std::move(page->external));
      GuiPageNotShown();
    }
    m_guiPageShownFlips = 0;
  }
  // The newest complete GUI: one drawn this frame and not yet published, else the last published.
  else if (m_guiSlotDrawn)
    m_guiSlot = m_guiDrawSlot;
  else
  {
    m_guiSlot = m_guiMailbox.Latest().slot;
    m_guiFboClean = m_guiBuffers[m_guiSlot].clean;
  }
  m_guiSlotDrawn = false;
  m_presenterWasEngaged = false;
  if (m_presenter->TakeYielded())
  {
    m_presenterRetry.Set(3s);
    m_presenterGaveBack = true;
  }
  if (m_presenterRefused.exchange(false))
  {
    if (m_presenterRefusedPage)
    {
      m_overlayPagesRefused = true;
      m_overlayPage.reset();
    }
    else
      RefuseGuiLayout();
  }
}

void CWinSystemGbmGLESContext::PresentWithPresenter()
{
  if (m_guiSlotDrawn && m_guiRasterReady)
  {
    // Implicit sync: flushed, the GUI's writes are fenced on the buffer the engine reads.
    glFlush();
    m_guiBuffers[m_guiDrawSlot].clean = m_guiFboClean;
    m_guiMailbox.Publish(m_guiFboClean, m_guiWrites);
  }
  m_guiSlotDrawn = false;
  m_presenter->MainDone();
  CFrameStats::CScope stats(CFrameStats::Phase::PRESENT_WAIT);
  m_presenter->WaitRefresh(100ms);
}

bool CWinSystemGbmGLESContext::PresenterRefresh()
{
  if (m_presenterGui)
    return PresenterGuiRefresh();
  using clock = std::chrono::steady_clock;
  const auto ms = [](clock::duration duration)
  { return std::chrono::duration<double, std::milli>(duration).count(); };
  auto drm = std::dynamic_pointer_cast<CDRMAtomic>(m_DRM);
  IDVPresenterSource* source = m_presenterSource.load();
  if (!drm || !m_dvBridge || !source)
    return false;
  CDVPresenter::Refreshed refreshed;

  // The main loop's iteration for this refresh, until a quarter of it (2 to 6 ms) has passed.
  // (steady_clock is CLOCK_MONOTONIC, the clock of the vertical blank's time.)
  const auto start = clock::now();
  uint64_t sequence = 0, vblank = 0;
  const auto wait = std::chrono::nanoseconds(std::clamp<int64_t>(
      m_presenterPeriodNs / 4, 2'000'000, 6'000'000));
  const auto deadline = drm->VBlank(sequence, vblank)
                            ? clock::time_point(std::chrono::nanoseconds(vblank) + wait)
                            : start + wait;
  refreshed.mainLate = !m_presenter->WaitMain(deadline);
  refreshed.waitMainMs = ms(clock::now() - start);

  const auto prepare = clock::now();
  DVPresenterFrame frame;
  refreshed.picture = source->PresenterTake(frame);
  const CDVGuiMailbox::Frame gui = m_guiMailbox.Take(refreshed.guiNew);
  dvbridge_geometry geometry;
  DVPictureView view;
  bool placed;
  {
    std::unique_lock lock(m_presenterPlacement);
    geometry = m_presenterGeometry;
    view = m_presenterView;
    placed = m_presenterPlaced;
  }
  m_dvFrame = false;
  // A page drawn outside the main loop is taken only for a picture it goes with, and once drawn:
  // the picture does not wait for it.
  CGuiPageMailbox::External page;
  const auto decide = [&](bool shown, uint64_t sequence, uint64_t ns)
  {
    if (!page)
      return;
    if (page->decided)
      page->decided(shown, static_cast<int64_t>(ns));
    m_guiPages.Decided({0, shown, sequence});
  };
  // An unplaced picture is prepared at its last place with none of it shown, where the engine can.
  if (!placed && geometry.width > 0 && geometry.height > 0 &&
      (CDVPrivateVulkan::FrameFlags() & DVVK_FRAME_NO_PICTURE))
  {
    view.noPicture = true;
    placed = true;
  }
  if (refreshed.picture && placed && drm->DVRetryReady())
  {
    std::vector<CGuiPageMailbox::External> late;
    bool early = false;
    if (auto taken = m_guiPages.Take(static_cast<int64_t>(vblank) + m_presenterPeriodNs,
                                     m_presenterPeriodNs, late, early, true))
      page = std::move(taken->external);
    DropGuiPages(std::move(late));
    if (page)
    {
      if (page->taken)
        page->taken();
      if (page->fenceFd >= 0)
        close(std::exchange(page->fenceFd, -1));
      refreshed.guiNew = true;
    }
    // The pages' overlay until the main loop draws a GUI after them.
    const bool pages = page || (m_overlayPage && gui.writes <= m_overlayGuiWrites);
    DVPrivateOverlay overlay =
        !pages  ? GuiOverlay(gui.slot, gui.empty, gui.writes)
        : page  ? PageOverlay(*page, ++m_overlayWrites)
                : PageOverlay(*m_overlayPage, m_overlayWrites);
    m_dvFrame = m_dvBridge->PrepareHardware(frame.layer, frame.enhancement.get(), frame.metadata,
                                            geometry, view, &overlay,
                                            drm->DVScanoutStable() && !m_dvModesetDeferred);
    if (!m_dvFrame && m_dvBridge->TakeOverlayRefused())
    {
      decide(false, 0, 0);
      m_presenterRefusedPage = pages;
      m_presenterRefused = true;
      return false;
    }
    if (m_dvFrame && (page || !pages))
      m_overlayPage = page;
  }
  // A picture the engine does not prepare again and again (the engine needs the main thread
  // to start again, or this video is not its): the main loop presents.
  if (refreshed.picture && !m_dvFrame && ++m_presenterUnprepared > 3)
  {
    decide(false, 0, 0);
    return false;
  }
  if (m_dvFrame)
    m_presenterUnprepared = 0;
  refreshed.prepareMs = ms(clock::now() - prepare);

  const auto commit = clock::now();
  const bool shown = m_dvFrame;
  if (m_dvFrame)
  {
    refreshed.held = m_dvBridge->Held();
    if (!PresentDVFrame())
    {
      CLog::Log(LOGWARNING, "Presenter: the commit failed");
      decide(false, 0, 0);
      return false;
    }
    refreshed.committed = !refreshed.held;
  }
  else
    drm->WaitDVRefresh();
  refreshed.commitMs = ms(clock::now() - commit);

  if (drm->VBlank(sequence, vblank))
    m_presenter->Shown(sequence, vblank, m_presenterPeriodNs);
  decide(shown, sequence, vblank);
  m_presenter->Account(refreshed);
  return true;
}

bool CWinSystemGbmGLESContext::PresenterGuiSteady(bool videoLayer) const
{
  const auto& player = CServiceBroker::GetAppComponents().GetComponent<CApplicationPlayer>();
  return std::dynamic_pointer_cast<CDRMAtomic>(m_DRM) && !m_DRM->UseVrr() && !m_dvBridge &&
         !m_dvState.Captured() && !m_dvMenu && !m_dvExitPending && !m_dvRestorePending &&
         !m_dvModesetDeferred && !videoLayer && !m_videoLayerBridge && player &&
         !player->IsPlayingVideo() && !player->IsRenderingVideo();
}

void CWinSystemGbmGLESContext::EngageGuiPresenter()
{
  m_presenterPeriodNs = RefreshPeriodNs(m_DRM->GetSelectedMode());
  if (m_presenterPeriodNs <= 0)
    return;
  // The main loop's own last commit is accounted to it before the presenter commits.
  m_DRM->FinishReports();
  m_presenterGui = true;
  m_presenterWasEngaged = true;
  m_presenter->Engage();
}

void CWinSystemGbmGLESContext::PresentGuiWithPresenter(bool rendered)
{
  SettleGuiPages();
  if (!rendered)
  {
    // Nothing new: nothing is committed, and the presenter sleeps.
    CFrameStats::Enter(CFrameStats::Phase::PRESENT_SLEEP);
    KODI::TIME::Sleep(10ms);
    return;
  }
  if (!m_eglContext.TrySwapBuffers())
  {
    CEGLUtils::Log(LOGERROR, "eglSwapBuffers failed");
    throw std::runtime_error("eglSwapBuffers failed");
  }
  // The surface keeps its three newest pages: the one shown, the one being committed and this
  // one. Implicit sync: the commit waits in the kernel for the drawing of the page.
  gbm_bo* bo = m_GBM->GetDevice().GetSurface().LockFrontBuffer().Get();
  uint64_t sequence = 0, ns = 0;
  m_DRM->VBlank(sequence, ns);
  CFrameStats::Committed(sequence);
  const uint64_t serial = ++m_guiPageSerial;
  m_guiPages.Publish({bo, serial, nullptr});
  m_presenter->MainDone();
  // Taken, it is committed after the page before it was shown: the next page is drawn meanwhile.
  CFrameStats::CScope stats(CFrameStats::Phase::PRESENT_WAIT);
  while (m_presenter->Engaged() && !m_guiPages.WaitTaken(serial, 20ms))
    ;
}

void CWinSystemGbmGLESContext::SettleGuiPages()
{
  CGuiPageMailbox::Fate fate;
  while (m_guiPages.TakeFate(fate))
  {
    if (fate.shown)
      CFrameStats::Flipped(fate.sequence);
    else
      GuiPageNotShown();
  }
}

void CWinSystemGbmGLESContext::GuiPageNotShown()
{
  uint64_t sequence = 0, ns = 0;
  m_DRM->VBlank(sequence, ns);
  CFrameStats::Flipped(sequence);
  CServiceBroker::GetGUI()->GetWindowManager().MarkDirty();
}

bool CWinSystemGbmGLESContext::PresenterGuiRefresh()
{
  using clock = std::chrono::steady_clock;
  const auto ms = [](clock::duration duration)
  { return std::chrono::duration<double, std::milli>(duration).count(); };
  auto drm = std::dynamic_pointer_cast<CDRMAtomic>(m_DRM);
  if (!drm)
    return false;
  CDVPresenter::Refreshed refreshed;
  // For the vertical blank after the last: committed now, a page is shown then.
  bool early = false;
  const auto take = [&]
  {
    uint64_t sequence = 0, vblank = 0;
    if (drm->VBlank(sequence, vblank))
      m_guiVBlankNs = static_cast<int64_t>(vblank);
    std::vector<CGuiPageMailbox::External> late;
    auto page = m_guiPages.Take(static_cast<int64_t>(vblank) + m_presenterPeriodNs,
                                m_presenterPeriodNs, late, early);
    DropGuiPages(std::move(late));
    return page;
  };
  auto page = take();
  if (!page && !early)
  {
    const auto start = clock::now();
    if (!m_presenter->WaitMain())
    {
      m_guiRefreshIdle = true;
      return true;
    }
    refreshed.waitMainMs = ms(clock::now() - start);
    page = take();
  }
  if (!page)
  {
    if (early)
      drm->WaitVBlank();
    m_guiRefreshIdle = true;
    return true;
  }
  refreshed.guiNew = true;

  const auto commit = clock::now();
  bool shown = false;
  uint64_t flipNs = 0;
  if (IGuiPageSink::Page* external = page->external.get())
  {
    if (external->taken)
      external->taken();
    const uint32_t fb =
        m_guiPageFramebuffers->Get(*external, m_guiPageShown ? m_guiPageShown->bufferId : 0);
    const int fence = std::exchange(external->fenceFd, -1);
    if (fb)
      shown = drm->CommitFramebuffer(fb, fence, flipNs);
    else
    {
      if (fence >= 0)
        close(fence);
      m_guiPagesFailed = true;
      CLog::Log(LOGWARNING, "Presenter: Qt's pages stay off from now on: the display takes no "
                            "framebuffer for them; the main loop draws the GUI");
    }
  }
  else
    shown = drm->CommitPage(page->bo, true, false, false);
  refreshed.commitMs = ms(clock::now() - commit);
  uint64_t sequence = 0, vblank = 0;
  if (drm->VBlank(sequence, vblank))
    m_guiVBlankNs = static_cast<int64_t>(vblank);
  // The commit may return a refresh after the one it was shown at.
  if (flipNs && flipNs <= vblank && m_presenterPeriodNs > 0)
  {
    sequence -= std::llround(static_cast<double>(vblank - flipNs) / m_presenterPeriodNs);
    vblank = flipNs;
  }
  if (page->external)
  {
    if (page->external->decided)
      page->external->decided(shown, static_cast<int64_t>(vblank));
    // Shown, the page before it is off the screen.
    if (shown)
      m_guiPageShown = std::move(page->external);
  }
  else if (shown)
    m_guiPageShown.reset();
  m_guiPages.Decided({page->serial, shown, sequence});
  if (!shown)
  {
    CLog::Log(LOGWARNING, "Presenter: the GUI commit failed");
    return false;
  }
  refreshed.committed = true;
  // A GUI that did not change for a refresh or longer missed nothing meanwhile.
  const bool idle = std::exchange(m_guiRefreshIdle, false);
  m_presenter->Shown(sequence, vblank, m_presenterPeriodNs,
                     !idle && refreshed.waitMainMs * 1e6 < 1.5 * m_presenterPeriodNs);
  m_presenter->Account(refreshed);
  return true;
}

std::vector<uint64_t> CWinSystemGbmGLESContext::ScanoutModifiers(uint32_t format)
{
  CDRMPlane* plane = m_DRM->GetGuiPlane() ? m_DRM->GetGuiPlane() : m_DRM->GetVideoPlane();
  if (!plane)
    return {};
  // Pages are shown without blending: their alpha is ignored.
  return plane->GetModifiersForFormat(format == DRM_FORMAT_ABGR8888 ? DRM_FORMAT_XBGR8888
                                                                    : format);
}

bool CWinSystemGbmGLESContext::NextPageTime(int64_t& timeNs, int64_t& periodNs)
{
  if (!GetNextPresentation(timeNs, periodNs))
    return false;
  // With video, the engine takes the pages for the next refresh once the main loop is done, at
  // most a quarter of a refresh after the last one: too soon for a page asked now to be drawn.
  if (m_presenter && m_presenter->Engaged() && !m_presenterGui)
    timeNs += periodNs;
  return true;
}

bool CWinSystemGbmGLESContext::OpenPages(uint32_t width, uint32_t height)
{
  if (!m_presenter || !m_presenter->Engaged())
    return false;
  if (!m_presenterGui)
  {
    // With video the pages are the engine's GUI overlay, while nothing else is drawn into it.
    if (!m_nativeGuiCoverage || (m_dvOverlays && !m_dvOverlaysInPages) ||
        m_overlayPagesRefused || m_guiHalf ||
        width != static_cast<uint32_t>(m_nWidth) || height != static_cast<uint32_t>(m_nHeight))
      return false;
    m_overlayGuiWrites = m_guiWrites;
    m_guiPages.OpenExternal();
    return true;
  }
  if (m_guiPagesFailed || width != static_cast<uint32_t>(m_nWidth) ||
      height != static_cast<uint32_t>(m_nHeight))
    return false;
  if (!m_guiPageFramebuffers)
    m_guiPageFramebuffers = std::make_unique<CGuiPageFramebuffers>(m_DRM->GetFileDescriptor());
  m_guiPages.OpenExternal();
  return true;
}

bool CWinSystemGbmGLESContext::PagesOpen()
{
  // Subtitles the pages do not draw, and the debug overlay, are drawn by the main loop.
  return m_guiPages.ExternalOpen() &&
         (m_presenterGui ||
          ((!m_dvOverlays || m_dvOverlaysInPages) && !m_overlayPagesRefused));
}

bool CWinSystemGbmGLESContext::PublishPage(Page page)
{
  if (page.format == DRM_FORMAT_ABGR8888)
    page.format = DRM_FORMAT_XBGR8888;
  auto external = std::make_shared<Page>(std::move(page));
  if (!m_guiPages.PublishExternal(external))
  {
    if (external->fenceFd >= 0)
      close(external->fenceFd);
    return false;
  }
  m_presenter->MainDone();
  return true;
}

void CWinSystemGbmGLESContext::ClosePages()
{
  DropGuiPages(m_guiPages.CloseExternal());
}

void CWinSystemGbmGLESContext::DropGuiPages(std::vector<CGuiPageMailbox::External> pages)
{
  for (auto& page : pages)
    DropGuiPage(std::move(page));
}

void CWinSystemGbmGLESContext::DropGuiPage(CGuiPageMailbox::External page)
{
  if (!page)
    return;
  if (page->fenceFd >= 0)
    close(std::exchange(page->fenceFd, -1));
  if (page->decided)
    page->decided(false, 0);
}

void CWinSystemGbmGLESContext::ReleaseShownGuiPage()
{
  // A page from outside stays held until the main loop's page after next has replaced it on
  // screen: the next may not have been shown yet.
  if (m_guiPageShown && ++m_guiPageShownFlips >= 2)
    m_guiPageShown.reset();
}

void CWinSystemGbmGLESContext::ReleaseDVPresenterSource(IDVPresenterSource* source)
{
  if (m_presenterSource.load() != source)
    return;
  HoldPresenter("the video ends");
  m_presenterSource = nullptr;
}

void CWinSystemGbmGLESContext::PlaceDVPicture(const dvbridge_geometry* geometry,
                                              const DVPictureView& view)
{
  std::unique_lock lock(m_presenterPlacement);
  m_presenterPlaced = geometry != nullptr;
  if (geometry)
  {
    m_presenterGeometry = *geometry;
    m_presenterView = view;
  }
}

bool CWinSystemGbmGLESContext::DVQueueing() const
{
  return CDRMAtomic::DVNonblock() && m_dvState.Captured() && m_dvVideo && !m_dvMenu &&
         !m_dvStartup && !m_dvExitPending &&
         !(DVBRIDGE::playbackTunnelHDR10Plus.load() && !DVBRIDGE::playbackHDR10PlusFallback.load());
}
#endif

float CWinSystemGbmGLESContext::GetFrameLatencyAdjustment()
{
#ifdef HAVE_DVBRIDGE
  // Queued flips put one refresh between a picture's preparation and its commit
  // (PresentRender): the render manager chooses each picture that much earlier.
  if (DVQueueing())
  {
    const float fps = GetGfxContext().GetFPS();
    if (fps > 0.0f)
      return -1000.0f / fps;
  }
#endif
  return CWinSystemGbmEGLContext::GetFrameLatencyAdjustment();
}

bool CWinSystemGbmGLESContext::SetGuiCompositing(int colorTransfer)
{
#ifdef HAVE_DVBRIDGE
  // Renderer teardown turns compositing off; held DV output still needs it.
  if ((m_dvMenu || m_dvStartup) && colorTransfer == 0)
    return m_guiCompositing;
#endif
  m_guiColorTransfer = colorTransfer;
  m_guiCompositing = (colorTransfer != 0);

  if (m_guiCompositing)
  {
    if (!m_compositeShader)
    {
      std::string defines;
      m_compositeShaderLimited = UseLimitedColor()
#ifdef HAVE_DVBRIDGE
                                 && !m_dvState.Captured()
#endif
          ;
      if (m_compositeShaderLimited)
        defines += "#define KODI_LIMITED_RANGE 1\n";
      m_compositeShader = std::make_unique<CGuiCompositeShaderGLES>(defines);
      if (!m_compositeShader->CompileAndLink())
      {
        CLog::Log(LOGERROR, "CWinSystemGbmGLESContext: failed to compile GUI composite shader");
        m_compositeShader.reset();
        m_guiCompositing = false;
        return false;
      }
    }

    if (!m_compositeShader->CreateLUTs(colorTransfer))
    {
      CLog::Log(LOGERROR, "CWinSystemGbmGLESContext: failed to create LUTs");
      m_compositeShader.reset();
      m_guiCompositing = false;
      return false;
    }
  }
  else
  {
    CleanupGuiFbo();
    m_guiHalfFbo.Cleanup();
    m_guiHalf = false;
    m_guiHalfBound = false;
    m_guiRasterReady = true;
    m_nativeGuiCoverage = false;
    m_guiFboWidth = 0;
    m_guiFboHeight = 0;
    m_guiFboAttachDepth = false;
    m_compositeShader.reset();
  }

  return m_guiCompositing;
}

void CWinSystemGbmGLESContext::ScaleGuiRaster(bool viewport)
{
  GLint box[4];
  glGetIntegerv(viewport ? GL_VIEWPORT : GL_SCISSOR_BOX, box);
  const GLint left = static_cast<GLint>(std::floor(box[0] / 2.0));
  const GLint bottom = static_cast<GLint>(std::floor(box[1] / 2.0));
  const GLint right = static_cast<GLint>(std::ceil((box[0] + box[2]) / 2.0));
  const GLint top = static_cast<GLint>(std::ceil((box[1] + box[3]) / 2.0));
  if (viewport)
    glViewport(left, bottom, right - left, top - bottom);
  else
    glScissor(left, bottom, right - left, top - bottom);
}

void CWinSystemGbmGLESContext::SetViewPort(const CRect& viewPort)
{
  CRenderSystemGLES::SetViewPort(viewPort);
  if (m_guiHalfBound)
  {
    ScaleGuiRaster(true);
    ScaleGuiRaster(false);
  }
}

void CWinSystemGbmGLESContext::SetScissors(const CRect& rect)
{
  CRenderSystemGLES::SetScissors(rect);
  if (m_guiHalfBound)
    ScaleGuiRaster(false);
}

namespace
{
constexpr const char* GUI_LAYOUT_NAMES[] = {"compressed", "tiled", "linear", "the driver's"};

// The modifiers EGL can draw ABGR8888 into (not external-only); empty when it cannot say.
std::vector<uint64_t> RenderableModifiers(EGLDisplay display)
{
  std::vector<uint64_t> result;
  if (!CEGLUtils::HasExtension(display, "EGL_EXT_image_dma_buf_import_modifiers"))
    return result;
  auto query = reinterpret_cast<PFNEGLQUERYDMABUFMODIFIERSEXTPROC>(
      eglGetProcAddress("eglQueryDmaBufModifiersEXT"));
  EGLint count = 0;
  if (!query || query(display, DRM_FORMAT_ABGR8888, 0, nullptr, nullptr, &count) != EGL_TRUE ||
      count <= 0)
    return result;
  std::vector<EGLuint64KHR> modifiers(count);
  std::vector<EGLBoolean> external(count);
  if (query(display, DRM_FORMAT_ABGR8888, count, modifiers.data(), external.data(), &count) !=
      EGL_TRUE)
    return result;
  for (EGLint i = 0; i < count; ++i)
    if (!external[i] && modifiers[i] != DRM_FORMAT_MOD_INVALID)
      result.push_back(modifiers[i]);
  return result;
}
} // namespace

bool CWinSystemGbmGLESContext::ShareGuiFbo(int width, int height, std::string& failure)
{
  failure.clear();
  gbm_device* device = GetGBMDevice().Get();
  if (!device || !m_guiFbo.IsValid())
  {
    failure = StringUtils::Format("setup: GBM device {}, GUI FBO {}", device ? "open" : "none",
                                  m_guiFbo.IsValid() ? "valid" : "invalid");
    return false;
  }
  // Best first: compressed (its metadata in the planes after the first), tiled in one plane,
  // linear. Without a modifier list from EGL: the driver's layout if it names it, else linear.
  std::vector<uint64_t> layouts[GUI_LAYOUT_COUNT];
  const std::vector<uint64_t> renderable = RenderableModifiers(m_eglContext.GetEGLDisplay());
  for (const uint64_t modifier : renderable)
  {
    if (modifier == DRM_FORMAT_MOD_LINEAR)
      continue;
    const int planes =
        gbm_device_get_format_modifier_plane_count(device, GBM_FORMAT_ABGR8888, modifier);
    if (planes > 1 && planes <= static_cast<int>(DVPrivateOverlay::kMaxPlanes))
      layouts[GUI_COMPRESSED].push_back(modifier);
    else if (planes == 1)
      layouts[GUI_TILED].push_back(modifier);
  }
  if (renderable.empty())
    layouts[GUI_DRIVER].push_back(DRM_FORMAT_MOD_INVALID);
  layouts[GUI_LINEAR].push_back(DRM_FORMAT_MOD_LINEAR);
  for (const GuiLayout layout : {GUI_COMPRESSED, GUI_TILED, GUI_DRIVER, GUI_LINEAR})
  {
    if (layouts[layout].empty() || (m_guiLayoutsRefused & (1u << layout)))
      continue;
    std::string why;
    GuiBuffer& first = m_guiBuffers[0];
    first.texture = m_guiFbo.Texture();
    if (ShareGuiBuffer(device, width, height, layout, layouts[layout], first, why))
    {
      m_guiBufferCount = 1;
      CLog::Log(LOGINFO,
                "Private native GUI raster shared with the Vulkan engine: {}x{} {} layout, "
                "modifier={:#x}, {} planes{}{}",
                width, height, GUI_LAYOUT_NAMES[layout], first.modifier, first.planes,
                failure.empty() ? "" : "; not taken: ", failure);
      failure.clear();
      // The presenter's: two more of the same layout.
      if (m_presenter)
      {
        const std::vector<uint64_t> modifier{first.modifier};
        for (unsigned slot = 1; slot < CDVGuiMailbox::kSlots; ++slot)
        {
          GuiBuffer& buffer = m_guiBuffers[slot];
          glGenTextures(1, &buffer.texture);
          glBindTexture(GL_TEXTURE_2D, buffer.texture);
          glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
          glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
          glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
          glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
          glBindTexture(GL_TEXTURE_2D, 0);
          if (!ShareGuiBuffer(device, width, height, layout, modifier, buffer, why))
          {
            CLog::Log(LOGWARNING, "Presenter: no GUI buffer {} ({}); the main loop presents", slot,
                      why);
            break;
          }
          m_guiBufferCount = slot + 1;
        }
        // The framebuffer draws into the first again.
        if (m_guiFbo.BeginRender())
        {
          glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                                 first.texture, 0);
          glBindFramebuffer(GL_FRAMEBUFFER, 0);
        }
        m_guiSlot = m_guiAttached = 0;
      }
      return true;
    }
    failure += StringUtils::Format("{}{} layout: {}", failure.empty() ? "" : "; ",
                                   GUI_LAYOUT_NAMES[layout], why);
    ReleaseGuiBuffer();
  }
  if (failure.empty())
    failure = "every layout was refused by the engine";
  return false;
}

void CWinSystemGbmGLESContext::RefuseGuiLayout()
{
  // The engine cannot read this layout: the GUI is drawn again into the next one.
  CLog::Log(LOGWARNING, "Private native GUI raster: the Vulkan engine refused the {} layout",
            GUI_LAYOUT_NAMES[m_guiLayout]);
  m_guiLayoutsRefused |= 1u << m_guiLayout;
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  CleanupGuiFbo();
  m_guiRasterReady = false;
  CServiceBroker::GetGUI()->GetWindowManager().MarkDirty();
}

bool CWinSystemGbmGLESContext::ShareGuiBuffer(gbm_device* device,
                                              int width,
                                              int height,
                                              GuiLayout layout,
                                              const std::vector<uint64_t>& modifiers,
                                              GuiBuffer& buffer,
                                              std::string& failure)
{
  auto create = reinterpret_cast<PFNEGLCREATEIMAGEKHRPROC>(eglGetProcAddress("eglCreateImageKHR"));
  using Target = void (*)(GLenum, void*);
  auto target = reinterpret_cast<Target>(eglGetProcAddress("glEGLImageTargetTexture2DOES"));
  if (!create || !target)
  {
    failure = StringUtils::Format("eglCreateImageKHR {}, glEGLImageTargetTexture2DOES {}",
                                  create ? "found" : "missing", target ? "found" : "missing");
    return false;
  }
  if (layout == GUI_DRIVER || layout == GUI_LINEAR)
    buffer.bo = gbm_bo_create(device, width, height, GBM_FORMAT_ABGR8888,
                            GBM_BO_USE_RENDERING | (layout == GUI_LINEAR ? GBM_BO_USE_LINEAR : 0));
  else
    buffer.bo = gbm_bo_create_with_modifiers2(device, width, height, GBM_FORMAT_ABGR8888,
                                            modifiers.data(), modifiers.size(),
                                            GBM_BO_USE_RENDERING);
  if (!buffer.bo)
  {
    failure = StringUtils::Format("GBM buffer failed (errno {})", errno);
    return false;
  }
  m_guiLayout = layout;
  buffer.modifier = gbm_bo_get_modifier(buffer.bo);
  if (layout == GUI_LINEAR && buffer.modifier == DRM_FORMAT_MOD_INVALID)
    buffer.modifier = DRM_FORMAT_MOD_LINEAR;
  const int planes = gbm_bo_get_plane_count(buffer.bo);
  if (planes < 1 || planes > static_cast<int>(DVPrivateOverlay::kMaxPlanes) ||
      (layout == GUI_DRIVER && (planes != 1 || buffer.modifier == DRM_FORMAT_MOD_INVALID)))
  {
    failure = StringUtils::Format("{} planes, modifier {:#x}", planes, buffer.modifier);
    return false;
  }
  buffer.planes = static_cast<uint32_t>(planes);
  for (int plane = 0; plane < planes; ++plane)
  {
    buffer.strides[plane] = gbm_bo_get_stride_for_plane(buffer.bo, plane);
    buffer.offsets[plane] = gbm_bo_get_offset(buffer.bo, plane);
  }
  buffer.fd = gbm_bo_get_fd(buffer.bo);
  if (buffer.fd < 0)
  {
    failure = StringUtils::Format("dma-buf fd: gbm_bo_get_fd {} (errno {})", buffer.fd, errno);
    return false;
  }
  static constexpr EGLint names[DVPrivateOverlay::kMaxPlanes][5] = {
      {EGL_DMA_BUF_PLANE0_FD_EXT, EGL_DMA_BUF_PLANE0_OFFSET_EXT, EGL_DMA_BUF_PLANE0_PITCH_EXT,
       EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT},
      {EGL_DMA_BUF_PLANE1_FD_EXT, EGL_DMA_BUF_PLANE1_OFFSET_EXT, EGL_DMA_BUF_PLANE1_PITCH_EXT,
       EGL_DMA_BUF_PLANE1_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE1_MODIFIER_HI_EXT},
      {EGL_DMA_BUF_PLANE2_FD_EXT, EGL_DMA_BUF_PLANE2_OFFSET_EXT, EGL_DMA_BUF_PLANE2_PITCH_EXT,
       EGL_DMA_BUF_PLANE2_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE2_MODIFIER_HI_EXT},
      {EGL_DMA_BUF_PLANE3_FD_EXT, EGL_DMA_BUF_PLANE3_OFFSET_EXT, EGL_DMA_BUF_PLANE3_PITCH_EXT,
       EGL_DMA_BUF_PLANE3_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE3_MODIFIER_HI_EXT}};
  std::vector<EGLint> attrs{EGL_WIDTH, width, EGL_HEIGHT, height, EGL_LINUX_DRM_FOURCC_EXT,
                            DRM_FORMAT_ABGR8888};
  for (int plane = 0; plane < planes; ++plane)
    attrs.insert(attrs.end(),
                 {names[plane][0], buffer.fd, names[plane][1],
                  static_cast<EGLint>(buffer.offsets[plane]), names[plane][2],
                  static_cast<EGLint>(buffer.strides[plane]), names[plane][3],
                  static_cast<EGLint>(buffer.modifier & 0xffffffff), names[plane][4],
                  static_cast<EGLint>(buffer.modifier >> 32)});
  attrs.push_back(EGL_NONE);
  buffer.image = create(m_eglContext.GetEGLDisplay(), EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, nullptr,
                      attrs.data());
  if (buffer.image == EGL_NO_IMAGE_KHR)
  {
    failure = StringUtils::Format("EGL image: eglCreateImageKHR error {:#x} (modifier {:#x}, {} "
                                  "planes, stride {}, offset {})",
                                  static_cast<unsigned>(eglGetError()), buffer.modifier, planes,
                                  buffer.strides[0], buffer.offsets[0]);
    return false;
  }
  // The texture takes the buffer as its storage (its sampling state stays).
  GLint texture, framebuffer;
  glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &framebuffer);
  glBindTexture(GL_TEXTURE_2D, buffer.texture);
  target(GL_TEXTURE_2D, buffer.image);
  glBindTexture(GL_TEXTURE_2D, texture);
  const bool begun = m_guiFbo.BeginRender();
  bool complete = begun;
  GLenum status = 0;
  if (complete)
  {
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, buffer.texture, 0);
    status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    complete = status == GL_FRAMEBUFFER_COMPLETE;
  }
  glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
  if (!complete)
  {
    failure = begun ? StringUtils::Format("framebuffer: status {:#x} (modifier {:#x})", status,
                                          buffer.modifier)
                    : "framebuffer: the GUI FBO could not be bound";
    return false;
  }
  // (an error can also be one an earlier GL call left pending)
  if (const GLenum error = glGetError(); error != GL_NO_ERROR)
  {
    failure = StringUtils::Format("GL error {:#x} pending (modifier {:#x})", error, buffer.modifier);
    return false;
  }
  return true;
}

void CWinSystemGbmGLESContext::ReleaseGuiBuffer()
{
  auto destroy = reinterpret_cast<PFNEGLDESTROYIMAGEKHRPROC>(eglGetProcAddress("eglDestroyImageKHR"));
  for (unsigned slot = 0; slot < CDVGuiMailbox::kSlots; ++slot)
  {
    GuiBuffer& buffer = m_guiBuffers[slot];
    // The first texture is the framebuffer's (it goes with it).
    if (slot > 0 && buffer.texture)
      glDeleteTextures(1, &buffer.texture);
    if (buffer.image != EGL_NO_IMAGE_KHR && destroy)
      destroy(m_eglContext.GetEGLDisplay(), buffer.image);
    if (buffer.fd >= 0)
      close(buffer.fd);
    if (buffer.bo)
      gbm_bo_destroy(buffer.bo);
    buffer = GuiBuffer{};
  }
  m_guiBufferCount = 0;
  m_guiSlot = m_guiAttached = 0;
}

void CWinSystemGbmGLESContext::CleanupGuiFbo()
{
#ifdef HAVE_DVBRIDGE
  HoldPresenter("the GUI buffers change");
#endif
  ++m_guiWrites;
  // The texture goes first, then its storage.
  m_guiFbo.Cleanup();
  ReleaseGuiBuffer();
}

bool CWinSystemGbmGLESContext::CanReuseGuiComposite() const
{
#ifdef HAVE_DVBRIDGE
  const char* enabled = std::getenv("DV_PRIVATE_GUI_CACHE");
  return enabled && std::strcmp(enabled, "1") == 0 && m_nativeGuiCoverage &&
         m_dvState.Captured() && !m_dvMenu && !m_dvDebugOverlay && m_guiRasterReady &&
         m_guiFbo.IsValid() && m_guiFboWidth == m_nWidth && m_guiFboHeight == m_nHeight;
#else
  return false;
#endif
}

bool CWinSystemGbmGLESContext::BeginGuiComposite(bool guiWillRender)
{
#ifdef HAVE_DVBRIDGE
  if (m_presenterWasEngaged && !m_presenter->Engaged())
    ResumeFromPresenter();
  m_guiSlotDrawn = false;
  UpdateDVMenu();
  // The engine shows pages drawn outside the main loop: the main loop draws no GUI.
  if (m_presenter && m_presenter->Engaged() && !m_presenterGui && m_guiPages.ExternalOpen())
    guiWillRender = false;
#endif
  if (!m_guiCompositing)
    return false;

  bool nativeCoverage = false;
  bool captured = false;
#ifdef HAVE_DVBRIDGE
  // The Vulkan engine composes the GUI over the video (native coverage alpha).
  captured = m_dvState.Captured();
  nativeCoverage = captured && !m_dvMenu;
#endif
  // the range is a compile time define, rebuild the shader when it changes (Dolby Vision
  // output does not use the shader)
  if (!captured && m_compositeShader && m_compositeShaderLimited != UseLimitedColor())
  {
    m_compositeShader.reset();
    if (!SetGuiCompositing(m_guiColorTransfer))
      return false;
    // a skipped GUI walk would leave the GUI plane with the old range
    if (!guiWillRender)
      CServiceBroker::GetGUI()->GetWindowManager().MarkDirty();
  }
  if (nativeCoverage != m_nativeGuiCoverage)
    m_guiFboClean = false;
  m_nativeGuiCoverage = nativeCoverage;
  m_guiWillRender = guiWillRender;
  if (guiWillRender || m_dvOverlays)
    ++m_guiRevision;

  int width = m_nWidth;
  int height = m_nHeight;
  const char* half = std::getenv("DV_PRIVATE_GUI_HALF");
  const bool guiHalf = nativeCoverage && width == 3840 && height == 2160 && half &&
                       std::strcmp(half, "1") == 0;
  if (guiHalf != m_guiHalf)
  {
    m_guiFboClean = false;
    m_guiRasterReady = false;
    CLog::Log(LOGINFO, "Private native GUI raster: {}x{}; movie and output {}x{}",
              guiHalf ? width / 2 : width, guiHalf ? height / 2 : height, width, height);
  }
  m_guiHalf = guiHalf;

  // Shared with the Vulkan engine (the GUI has its canvas's size);
  // DV_VULKAN_GUI_COPY=1 keeps the per-frame copy (for comparison).
  const char* copy = std::getenv("DV_VULKAN_GUI_COPY");
  const bool share = nativeCoverage && !(copy && std::strcmp(copy, "1") == 0) && !m_guiShareFailed;
  // create or recreate FBO if size or attachments changed
  const bool attachDepth = GetEnabledFrontToBackRendering();
  if (!m_guiFbo.IsValid() || m_guiFboWidth != width || m_guiFboHeight != height ||
      m_guiFboAttachDepth != attachDepth || share != (m_guiBufferCount > 0))
  {
    ++m_guiRevision;
    CleanupGuiFbo();

    if (!m_guiFbo.Initialize())
    {
      CLog::Log(LOGERROR, "CWinSystemGbmGLESContext: failed to initialize GUI FBO");
      return false;
    }

    if (!m_guiFbo.CreateAndBindToTexture(GL_TEXTURE_2D, width, height, GL_RGBA))
    {
      CLog::Log(LOGERROR, "CWinSystemGbmGLESContext: failed to create GUI FBO texture {}x{}", width,
                height);
      CleanupGuiFbo();
      return false;
    }

    if (attachDepth && !m_guiFbo.AttachDepthBuffer(width, height))
    {
      CLog::Log(LOGERROR,
                "CWinSystemGbmGLESContext: failed to attach depth buffer to GUI FBO {}x{}", width,
                height);
      CleanupGuiFbo();
      return false;
    }

    std::string failure;
    if (share && !ShareGuiFbo(width, height, failure))
    {
      // The engine copies the texture instead.
      CLog::Log(LOGWARNING, "Private native GUI raster: no shared buffer ({}); the Vulkan engine "
                "copies it", failure);
      m_guiShareFailed = true;
      CleanupGuiFbo();
      if (!m_guiFbo.Initialize() || !m_guiFbo.CreateAndBindToTexture(GL_TEXTURE_2D, width, height, GL_RGBA) ||
          (attachDepth && !m_guiFbo.AttachDepthBuffer(width, height)))
      {
        CleanupGuiFbo();
        return false;
      }
    }

    m_guiFboWidth = width;
    m_guiFboHeight = height;
    m_guiFboAttachDepth = attachDepth;
    m_guiFboClean = false; // fresh FBO is undefined, force a clear
    CLog::Log(LOGDEBUG, "CWinSystemGbmGLESContext: created GUI FBO {}x{}", width, height);
  }

  // When GUI render is being skipped, leave the FBO bind/clear out: nothing
  // will draw into it this frame. The FBO's prior sRGB GUI content is
  // implicitly preserved across the skipped frame as a side effect.
  //! @todo The preserved sRGB FBO is currently not leveraged: D2P reuses the
  //! post-PQ GUI plane back buffer directly via display HW, and single-plane
  //! never reaches !guiWillRender (the dirty-driven skip is gated on
  //! IsRenderingVideoLayer). Future single-plane "gate, don't move" work
  //! lets the GUI walk skip while CompositeGui still runs each video frame,
  //! re-using this cached sRGB FBO as the composite source.
  if (!guiWillRender)
  {
    if (CanReuseGuiComposite() && (++m_guiReusedFrames <= 3 || m_guiReusedFrames % 120 == 0))
      CLog::Log(LOGINFO, "Private native GUI cache: reused_frames={} empty={}",
                m_guiReusedFrames, m_guiFboClean);
    return true;
  }

#ifdef HAVE_DVBRIDGE
  // With the presenter the GUI is drawn into the buffer neither it nor its next frame holds.
  if (m_guiBufferCount > 1)
  {
    const unsigned slot =
        m_presenter && m_presenter->Engaged() ? m_guiMailbox.Back() : m_guiSlot;
    if (slot != m_guiAttached && m_guiFbo.BeginRender())
    {
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                             m_guiBuffers[slot].texture, 0);
      m_guiAttached = slot;
      m_guiFboClean = m_guiBuffers[slot].clean;
    }
    m_guiDrawSlot = slot;
    m_guiSlotDrawn = true;
  }
#endif
  // From here GL draws into the GUI framebuffer: the clear below, the GUI pass (subtitles
  // and the debug overlay included) and the half-resolution upscale in EndGuiComposite().
  ++m_guiWrites;
  m_guiRasterReady = false;
  if (m_guiHalf && !m_guiHalfFbo.IsValid())
  {
    if (!m_guiHalfFbo.Initialize() ||
        !m_guiHalfFbo.CreateAndBindToTexture(GL_TEXTURE_2D, width / 2, height / 2, GL_RGBA) ||
        (GetEnabledFrontToBackRendering() &&
         !m_guiHalfFbo.AttachDepthBuffer(width / 2, height / 2)))
    {
      m_guiHalfFbo.Cleanup();
      CLog::Log(LOGERROR, "Private native GUI: failed to create half-resolution framebuffer");
      return false;
    }
  }
  if (!(m_guiHalf ? m_guiHalfFbo : m_guiFbo).BeginRender())
    return false;
  if (m_guiHalf)
  {
    glGetIntegerv(GL_VIEWPORT, m_guiSavedViewport);
    glGetIntegerv(GL_SCISSOR_BOX, m_guiSavedScissor);
    m_guiHalfBound = true;
    ScaleGuiRaster(true);
    ScaleGuiRaster(false);
  }

  // Clear only when the FBO holds stale content; idle frames are already clean.
  if (!m_guiFboClean)
  {
    const GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
    if (m_guiHalf)
      glDisable(GL_SCISSOR_TEST);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    if (m_guiHalf && scissor)
      glEnable(GL_SCISSOR_TEST);
    m_guiFboClean = true;
  }

  return true;
}

void CWinSystemGbmGLESContext::EndGuiComposite()
{
  if (m_guiHalfBound)
  {
    GLint source = 0;
    m_guiHalfFbo.BeginRender();
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &source);
    const GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
    glDisable(GL_SCISSOR_TEST);
    if (m_guiFbo.BeginRender())
    {
      glBindFramebuffer(GL_READ_FRAMEBUFFER, source);
      glBlitFramebuffer(0, 0, m_guiFboWidth / 2, m_guiFboHeight / 2,
                        0, 0, m_guiFboWidth, m_guiFboHeight, GL_COLOR_BUFFER_BIT, GL_LINEAR);
      m_guiRasterReady = glGetError() == GL_NO_ERROR;
      if (!m_guiRasterReady)
        CLog::Log(LOGERROR, "Private native GUI: half-resolution upscale failed");
    }
    m_guiHalfBound = false;
    glViewport(m_guiSavedViewport[0], m_guiSavedViewport[1],
               m_guiSavedViewport[2], m_guiSavedViewport[3]);
    glScissor(m_guiSavedScissor[0], m_guiSavedScissor[1],
              m_guiSavedScissor[2], m_guiSavedScissor[3]);
    if (scissor)
      glEnable(GL_SCISSOR_TEST);
  }
  else if (m_guiWillRender)
    m_guiRasterReady = true;
  const char* coverage = std::getenv("DV_PRIVATE_GUI_COVERAGE");
  if (coverage && std::strcmp(coverage, "1") == 0 && m_nativeGuiCoverage &&
      m_guiWillRender && m_guiRasterReady && m_guiFboWidth > 0 && m_guiFboHeight > 0)
  {
    // Intrusive, bounded readback: never enable during performance measurements.
    static unsigned samples = 0;
    static unsigned rendered = 0;
    if (samples < 3 && ++rendered % 30 == 0)
    {
      ++samples;
      GLint buffer, alignment, rowLength, skipRows, skipPixels;
      glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &buffer);
      glGetIntegerv(GL_PACK_ALIGNMENT, &alignment);
      glGetIntegerv(GL_PACK_ROW_LENGTH, &rowLength);
      glGetIntegerv(GL_PACK_SKIP_ROWS, &skipRows);
      glGetIntegerv(GL_PACK_SKIP_PIXELS, &skipPixels);
      glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
      glPixelStorei(GL_PACK_ALIGNMENT, 1);
      glPixelStorei(GL_PACK_ROW_LENGTH, 0);
      glPixelStorei(GL_PACK_SKIP_ROWS, 0);
      glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
      const int width = m_guiFboWidth, height = m_guiFboHeight;
      std::vector<unsigned char> pixels(static_cast<size_t>(width) * height * 4);
      glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
      const GLenum error = glGetError();
      glBindBuffer(GL_PIXEL_PACK_BUFFER, buffer);
      glPixelStorei(GL_PACK_ALIGNMENT, alignment);
      glPixelStorei(GL_PACK_ROW_LENGTH, rowLength);
      glPixelStorei(GL_PACK_SKIP_ROWS, skipRows);
      glPixelStorei(GL_PACK_SKIP_PIXELS, skipPixels);
      const int columns = (width + 15) / 16, rows = (height + 15) / 16;
      std::vector<unsigned char> tiles(static_cast<size_t>(columns) * rows);
      unsigned occupied = 0, touched = 0;
      int left = width, right = -1, bottom = height, top = -1;
      for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
          if (pixels[(static_cast<size_t>(y) * width + x) * 4 + 3])
          {
            ++occupied;
            left = std::min(left, x); right = std::max(right, x);
            bottom = std::min(bottom, y); top = std::max(top, y);
            for (int dx = -1; dx <= 1; ++dx)
              tiles[(y / 16) * columns + std::clamp(x + dx, 0, width - 1) / 16] = 1;
          }
      for (const auto tile : tiles)
        touched += tile;
      CLog::Log(LOGINFO, "Private GUI coverage: sample={} size={}x{} alpha_pixels={} "
                "bounds_gl={},{},{},{} halo_tiles={}/{} gl_error={}", samples,
                width, height, occupied, left, bottom, right, top, touched,
                columns * rows, error);
    }
  }
  if (m_guiWillRender)
    m_guiFbo.EndRender();

  // When the GUI render is skipped this frame, Flip(hasRendered=false, ...)
  // will skip eglSwapBuffers and the back-buffer contents never reach the
  // screen. Clearing it is pure waste. Gate on D2P because single-plane
  // never reaches !m_guiWillRender (the dirty-driven skip is gated on
  // IsRenderingVideoLayer()), so this is the only path that triggers.
  const bool isD2P = m_DRM && m_DRM->GetVideoPlane() != nullptr && m_DRM->GetGuiPlane() != nullptr;
  if (isD2P && !m_guiWillRender)
    return;

  // Native Dolby Vision output presents the engine's buffers: the back buffer is not swapped
  // while it lasts and nothing draws into it (the GUI goes to its framebuffer, the video to
  // the engine). One clear when it begins keeps it black for whatever reads it; EndDVBridge()
  // clears it again before the swap that ends the output.
  if (m_nativeGuiCoverage && m_nativeBackBufferCleared)
    return;
  m_nativeBackBufferCleared = m_nativeGuiCoverage;

  // Clear the backbuffer before video renders. In the FBO compositing path,
  // video renders in the RenderEx pass with clear=false, so DrawBlackBars is
  // never called. Without this clear, letterbox areas retain stale content
  // from the swap chain when the display resolution doesn't change between
  // GUI and video playback.
  glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
  glClear(GL_COLOR_BUFFER_BIT);
}

// CompositeGui is the last GL operation in the frame (called just before EndRender).
// GL state (blend mode, active texture, vertex arrays) is not restored afterward;
// the next frame's rendering sets its own state.
void CWinSystemGbmGLESContext::CompositeGui()
{
  if (!m_guiFbo.IsValid() || !m_guiFbo.IsBound() || !m_compositeShader)
    return;

  // Only update m_guiFboClean when GUI render fired this frame; otherwise the
  // FBO is in the same state as the previous frame and the flag stays as-is.
  // m_guiFboClean meaning depends on context:
  //   single-plane: "FBO is empty/clean" (no composite work needed)
  //   D2P:          "FBO is empty/clean AND back buffer cache is invalid"
  if (m_guiWillRender)
  {
    const bool guiEmpty = (GetGUIElementCount() == 0)
#ifdef HAVE_DVBRIDGE
                         && !(m_nativeGuiCoverage && m_dvOverlays)
#endif
                         ;
    m_guiFboClean = guiEmpty;
    if (guiEmpty)
      return;
  }
  else if (m_guiFboClean)
  {
    return;
  }

  // D2P with no new render: the cached PQ frame is already in the GUI plane
  // back buffer from the prior composite. Skip the shader pass entirely; Flip
  // will skip eglSwapBuffers too (hasRendered==false because Render was not
  // called), and the display HW keeps scanning out the cached frame while the
  // video plane updates independently via atomic commit.
  if (!m_guiWillRender && m_DRM && m_DRM->GetVideoPlane() != nullptr &&
      m_DRM->GetGuiPlane() != nullptr)
    return;

#ifdef HAVE_DVBRIDGE
  // Dolby Vision output takes the GUI texture itself: the Vulkan engine composes it over the
  // video, the menu output packs it.
  if (m_nativeGuiCoverage || m_dvState.Captured())
    return;
#endif

  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, m_guiFbo.Texture());

  glEnable(GL_BLEND);

  // In D2P, the GUI plane is composited against a separate video plane by
  // the display HW. The default glBlendFunc also blends the alpha channel,
  // leaving the GUI plane buffer with src.a^2; the hardware composite then
  // reads that squared alpha and translucent GUI pixels render at the
  // wrong opacity. Replace the stored alpha so the hardware sees src.a.
  if (m_DRM->GetVideoPlane() && m_DRM->GetGuiPlane())
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ZERO);
  else
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

  // set up orthographic projection (screen coords, Y-down)
  float w = static_cast<float>(m_guiFboWidth);
  float h = static_cast<float>(m_guiFboHeight);

  // BEGIN GUI target projection (also exercised by the GPU orientation regression).
  GLfloat proj[16] = {2.0f / w, 0, 0, 0, 0, -2.0f / h, 0, 0, 0, 0, -1, 0, -1.0f, 1.0f, 0, 1};
  // END GUI target projection

  m_compositeShader->SetProjection(proj);
  m_compositeShader->Enable();

  GLint posLoc = m_compositeShader->GetPosLoc();
  GLint texLoc = m_compositeShader->GetTexLoc();

  GLfloat vert[4][2] = {{0, 0}, {w, 0}, {w, h}, {0, h}};
  GLfloat tex[4][2] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
  GLubyte idx[4] = {0, 1, 3, 2};

  glVertexAttribPointer(posLoc, 2, GL_FLOAT, GL_FALSE, 0, vert);
  glVertexAttribPointer(texLoc, 2, GL_FLOAT, GL_FALSE, 0, tex);
  glEnableVertexAttribArray(posLoc);
  glEnableVertexAttribArray(texLoc);

  glDrawElements(GL_TRIANGLE_STRIP, 4, GL_UNSIGNED_BYTE, idx);

  glDisableVertexAttribArray(posLoc);
  glDisableVertexAttribArray(texLoc);

  m_compositeShader->Disable();
}

bool CWinSystemGbmGLESContext::DestroyRenderSystem()
{
  CleanupGuiFbo();
  m_guiHalfFbo.Cleanup();
  m_guiFboWidth = 0;
  m_guiFboHeight = 0;
  m_guiFboAttachDepth = false;
  m_compositeShader.reset();
  m_guiCompositing = false;
  return CRenderSystemGLES::DestroyRenderSystem();
}

#ifdef HAVE_DVBRIDGE
namespace
{
bool NativeDVEligible(bool source, bool software, bool interlaced, bool stereo,
                      unsigned plain = DVBRIDGE::PLAIN_NONE)
{
  if (!source || software)
    return false;
  auto* window = dynamic_cast<CWinSystemGbmGLESContext*>(CServiceBroker::GetWinSystem());
  // The Vulkan engine is the only Dolby Vision renderer: without it (its library missing, or it
  // did not start), Dolby Vision titles play as plain base-layer video. The output is the
  // selected one, or the one this connection has in its place (DVOutput); a video without
  // Dolby Vision (plain) has the SDR output alone, or the engine's own for an SDR or HDR10
  // video shown as it is.
  const bool available =
      window && CDVPrivateVulkan::Usable() &&
      (plain == DVBRIDGE::PLAIN_SDR     ? DVBRIDGE::EngineSDROutput()
       : plain == DVBRIDGE::PLAIN_HDR10 ? DVBRIDGE::EngineHDR10Output()
       : plain ? window->PlainSourceSDR(plain == DVBRIDGE::PLAIN_HLG)
               : window->DVOutput() != DVBRIDGE::OutputMode::Disabled);
  return DVBRIDGE::Eligible(available, available, source, software, interlaced, stereo);
}
} // namespace

namespace
{
// The picture sizes the Vulkan engine takes (CDVBridgeGLES::SourceEligible unscaled): decided
// when the video opens, so another size plays as the base layer instead of not at all. An
// unknown size is left to the per-picture check.
bool SourceSizeSupported(unsigned width, unsigned height, bool enhancement)
{
  const unsigned align = enhancement ? 4 : 2;
  return !width || !height ||
         (width <= 3840 && height <= 2160 && width % align == 0 && height % align == 0);
}
} // namespace

namespace
{
// The stream WantsNativeOutput() last announced, and the playback it belonged to. The
// player, the codec factory, the codec and the demuxer each ask, and ask again at seeks: the
// answer is a query, and only a new stream starts the telemetry over and is logged.
struct AnnouncedStream
{
  uint64_t playback{0};
  unsigned profile{0}, level{0}, major{0}, minor{0}, compatibility{0}, width{0}, height{0};
  bool bl{false}, el{false}, rpu{false}, software{false}, interlaced{false}, stereo{false};
  bool eligible{false}, mastering{false}, light{false};
  int mode{0};
  int maxLuminance[2]{}, minLuminance[2]{};
  unsigned maxCLL{0}, maxFALL{0};
  bool operator==(const AnnouncedStream&) const = default;
};
std::mutex announcedMutex;
AnnouncedStream announced;
bool announcedAny{false};
// Counts the videos that have ended (SetVideoOutput without a picture).
std::atomic<uint64_t> playbacksEnded{0};
} // namespace

bool DVBRIDGE::WantsNativeOutput(const CDVDStreamInfo& stream)
{
  const bool software = (stream.codecOptions & CODEC_FORCE_SOFTWARE) != 0;
  const bool sized = SourceSizeSupported(stream.width, stream.height, stream.dovi.dv_profile == 7);
  // A base layer Kodi shows as HDR itself: Profile 7 (HDR10), and Profile 8 with an HDR10 (1,
  // 6) or HLG (4) compatible one. Not Profile 5 (Dolby's own colours) nor the SDR-compatible ones.
  if (stream.dovi.dv_profile)
  {
    const unsigned compatible = stream.dovi.dv_bl_signal_compatibility_id;
    DVBRIDGE::playbackBaseLayerHDR.store(
        stream.dovi.dv_profile == 7 ? 1
        : stream.dovi.dv_profile == 5 ? 0
        : compatible == 1 || compatible == 6 ? 1
        : compatible == 4 ? 2
        : 0);
  }
  const bool eligible = sized && NativeDVEligible(stream.dovi.dv_profile != 0, software,
                          stream.interlaced, !stream.stereo_mode.empty());
  AnnouncedStream now;
  now.playback = playbacksEnded.load();
  now.profile = stream.dovi.dv_profile;
  now.level = stream.dovi.dv_level;
  now.major = stream.dovi.dv_version_major;
  now.minor = stream.dovi.dv_version_minor;
  now.compatibility = stream.dovi.dv_bl_signal_compatibility_id;
  now.width = static_cast<unsigned>(stream.width);
  now.height = static_cast<unsigned>(stream.height);
  now.bl = stream.dovi.bl_present_flag;
  now.el = stream.dovi.el_present_flag;
  now.rpu = stream.dovi.rpu_present_flag;
  now.software = software;
  now.interlaced = stream.interlaced;
  now.stereo = !stream.stereo_mode.empty();
  now.eligible = eligible;
  if (auto* window = dynamic_cast<CWinSystemGbmGLESContext*>(CServiceBroker::GetWinSystem()))
    now.mode = static_cast<int>(window->DVOutput());
  if (const auto* mastering = stream.masteringMetadata.get(); mastering && mastering->has_luminance)
  {
    now.mastering = true;
    now.maxLuminance[0] = mastering->max_luminance.num;
    now.maxLuminance[1] = mastering->max_luminance.den;
    now.minLuminance[0] = mastering->min_luminance.num;
    now.minLuminance[1] = mastering->min_luminance.den;
  }
  if (const auto* light = stream.contentLightMetadata.get())
  {
    now.light = true;
    now.maxCLL = light->MaxCLL;
    now.maxFALL = light->MaxFALL;
  }
  {
    std::lock_guard<std::mutex> lock(announcedMutex);
    if (announcedAny && now == announced)
      return eligible;
    announced = now;
    announcedAny = true;
  }
  if (!software)
  {
    StreamTelemetry::Begin(stream.dovi.dv_profile, stream.dovi.dv_level,
        stream.dovi.dv_version_major, stream.dovi.dv_version_minor,
        stream.dovi.bl_present_flag, stream.dovi.el_present_flag, stream.dovi.rpu_present_flag);
    StreamTelemetry::StaticMetadata(stream.masteringMetadata.get(), stream.contentLightMetadata.get());
  }
  if (stream.dovi.dv_profile && !sized)
    CLog::Log(LOGWARNING, "DVBridge: the Vulkan engine does not take {}x{} Dolby Vision pictures; playing the base layer",
              stream.width, stream.height);
  if (stream.dovi.dv_profile && DiagnosticsEnabled())
    CLog::Log(LOGINFO, "DVBridge stream candidate: profile={} level={} compatibility={} size={}x{} native_eligible={} software={} interlaced={} stereo={} mode={} output={} (selection probe, not active output)",
        stream.dovi.dv_profile, stream.dovi.dv_level, stream.dovi.dv_bl_signal_compatibility_id,
        stream.width, stream.height, eligible,
        (stream.codecOptions & CODEC_FORCE_SOFTWARE) != 0, stream.interlaced,
        !stream.stereo_mode.empty(), static_cast<int>(playbackMode.load()), now.mode);
  return eligible;
}

bool DVBRIDGE::ConvertsHDR10Plus()
{
  return playbackHDR10PlusToDV.load() && DolbyVisionOutput() && DVHDR10PlusToDovi::Available();
}

bool DVBRIDGE::ExpectsHDR10PlusOutput(const CDVDStreamInfo& stream)
{
  return stream.dovi.dv_profile == 0 && stream.hdr10Plus && ConvertsHDR10Plus() &&
         SourceSizeSupported(stream.width, stream.height, false) &&
         NativeDVEligible(true, (stream.codecOptions & CODEC_FORCE_SOFTWARE) != 0,
                          stream.interlaced, !stream.stereo_mode.empty());
}

namespace
{
std::atomic<bool> nativeOutputExpected{false};
} // namespace

void DVBRIDGE::ExpectNativeOutput(bool expected)
{
  nativeOutputExpected = expected;
}

bool DVBRIDGE::NativeOutputExpected()
{
  return nativeOutputExpected.load();
}

namespace
{
std::atomic<bool> videoModesetExpected{false};
} // namespace

void DVBRIDGE::ExpectVideoModeset(bool expected)
{
  videoModesetExpected = expected;
}

bool DVBRIDGE::VideoModesetExpected()
{
  return videoModesetExpected.load();
}

namespace
{
// The Vulkan engine reads decoded VAAPI surfaces. Any other picture (software decoding, or a
// CPU filter's copy) has no route to the tunnel and plays as ordinary video.
bool DecodedSurface(const VideoPicture& picture)
{
#if defined(HAVE_LIBVA)
  const auto* buffer = dynamic_cast<const VAAPI::CVaapiRenderPicture*>(picture.videoBuffer);
  return buffer && buffer->procPic.videoSurface != VA_INVALID_ID;
#else
  return false;
#endif
}
} // namespace

bool DVBRIDGE::WantsNativeOutput(const VideoPicture* picture)
{
  return picture &&
         SourceSizeSupported(picture->iWidth, picture->iHeight,
                             picture->doviEnhancement || picture->doviElSkipped) &&
         NativeDVEligible(picture->doviMetadata.Data() != nullptr, !DecodedSurface(*picture),
                          (picture->iFlags & DVP_FLAG_INTERLACED) != 0,
                          !picture->stereoMode.empty(), picture->doviPlain);
}

bool CWinSystemGbmGLESContext::DVBridgeRequested(const VideoPicture* picture)
{
  return DVBRIDGE::WantsNativeOutput(picture);
}

int CWinSystemGbmGLESContext::VideoOutputBitDepth(const VideoPicture* picture) const
{
  if (!DVBridgeRequested(picture))
    return CWinSystemGbmEGLContext::VideoOutputBitDepth(picture);
  // The tunnel's 8-bit RGB raster.
  return 8;
}

namespace
{
// Whether an HDR10 tunnel commit ever worked on this connection (1), or the
// kernel refused every one (2: an LSPCON in level-shifter mode offers the
// format but takes only Dolby Vision, linux-9931).
std::atomic<int> tunnelHDR10Verdict{0};
} // namespace

bool CWinSystemGbmGLESContext::SupportsTunnelHDR10()
{
  if (tunnelHDR10Verdict.load() == 2 || !IsHDRDisplay() ||
      !GetDisplayHDRCapabilities().SupportsHDR10())
    return false;
  // linux-9928's DVBRIDGE_TUNNEL_FORMAT with an hdr10 value: native HDMI connectors (gen12+
  // Intel, amdgpu). The converter routes (linux-9930's DP connectors) have no such property.
  auto drm = std::dynamic_pointer_cast<CDRMAtomic>(m_DRM);
  const auto* mode = m_DRM ? m_DRM->GetSelectedMode() : nullptr;
  auto* connector = m_DRM ? m_DRM->GetConnector() : nullptr;
  return drm && connector && connector->IsConnected() && CDVBridgeState::SupportsHDR10(*connector) &&
         mode && mode->hdisplay == 3840 && mode->vdisplay == 2160 &&
         !(mode->flags & DRM_MODE_FLAG_INTERLACE) && CDVPrivateVulkan::HasHDR10();
}

namespace
{
// Whether a commit with an HDR10+ packet ever worked on this connection (1), or the kernel
// refused every one (2): the option is withdrawn until Kodi restarts.
std::atomic<int> tunnelHDR10PlusVerdict{0};
} // namespace

bool CWinSystemGbmGLESContext::SupportsTunnelHDR10Plus()
{
  if (tunnelHDR10PlusVerdict.load() == 2 || DisplayHDR10PlusVersion() < 0 || !SupportsTunnelHDR10())
    return false;
  auto* connector = m_DRM ? m_DRM->GetConnector() : nullptr;
  return connector && CDVBridgeState::SupportsHDR10Plus(*connector) && CDVPrivateVulkan::HasHDR10Plus();
}

bool CWinSystemGbmGLESContext::SupportsTunnelLLDV(DVBRIDGE::LLDVTarget* target)
{
  // DV_LLDV_BITS (native-dv.env): 12 useful bits (the default) or 10 in the 12-bit carrier.
  const char* bits = std::getenv("DV_LLDV_BITS");
  const bool tenBits = bits && std::strcmp(bits, "10") == 0;
  const char* enabled = std::getenv("DV_LLDV_OUTPUT");
  const auto* mode = m_DRM ? m_DRM->GetSelectedMode() : nullptr;
  auto* connector = m_DRM ? m_DRM->GetConnector() : nullptr;
  dvvk_lldv_display display{};
  std::string missing;
  if (enabled && std::strcmp(enabled, "0") == 0)
    missing = "DV_LLDV_OUTPUT=0";
  else if (DVBRIDGE::lldvUnavailable.load())
    missing = "refused before in this Kodi run";
  else if (!std::dynamic_pointer_cast<CDRMAtomic>(m_DRM) || !connector || !connector->IsConnected())
    missing = "no connected atomic DRM output";
  else if (!CDVBridgeState::SupportsLLDV(*connector))
    missing = "the connector has no DVBRIDGE_TUNNEL_FORMAT lldv";
  else if (!mode || mode->hdisplay != 3840 || mode->vdisplay != 2160 ||
           (mode->flags & DRM_MODE_FLAG_INTERLACE))
    missing = "the display mode is not progressive 3840x2160";
  else if (!CDVPrivateVulkan::HasLLDV(tenBits))
    missing = tenBits ? "the engine library has no player-led output with 10 useful bits"
                      : "the engine library has no player-led output";
  else if (!DisplayLowLatencyDolbyVision())
    missing = "the TV's EDID has no Dolby Vision block with the low-latency interface";
  else
  {
    const auto block = DisplayDolbyVisionBlock();
    if (CDVPrivateVulkan::LLDVDisplay(block.data(), block.size(), display) != 0)
    {
      static constexpr const char* reasons[] = {
          "", "not a Dolby Vision VSVDB the engine reads", "its version has no player-led target",
          "the TV does not take low-latency 4:2:2", "its luminance is invalid",
          "its primaries are invalid", "its primaries are outside BT.2020"};
      missing = StringUtils::Format("the TV's Dolby Vision block gives no target: {} (status {})",
                                    display.status < 7 ? reasons[display.status] : "unknown",
                                    display.status);
    }
  }
  DVBRIDGE::LLDVTarget lldv;
  if (missing.empty())
  {
    lldv.peakNits = static_cast<float>(display.peak_nits);
    lldv.minNits = static_cast<float>(display.min_nits);
    for (unsigned i = 0; i < 3; ++i)
      for (unsigned j = 0; j < 2; ++j)
        lldv.primaries[i][j] = static_cast<float>(display.primaries[i][j]);
    lldv.edidVersion = display.version;
    lldv.bits = tenBits ? 10 : 12;
  }
  // Asked often (the settings, the OSD, each picture's output): said when it changes.
  static std::mutex lock;
  static std::string reported;
  const std::string now = missing.empty()
      ? StringUtils::Format("available: the TV's target {:.0f} / {:.4f} cd/m2, primaries "
                            "R {:.4f},{:.4f} G {:.4f},{:.4f} B {:.4f},{:.4f}, VSVDB version {}, "
                            "{} useful bits (the block says {} for its low-latency 4:2:2)",
                            lldv.peakNits, lldv.minNits, lldv.primaries[0][0],
                            lldv.primaries[0][1], lldv.primaries[1][0], lldv.primaries[1][1],
                            lldv.primaries[2][0], lldv.primaries[2][1], lldv.edidVersion,
                            lldv.bits, display.flags & DVVK_VSVDB_422_12 ? 12 : 10)
      : "not available: " + missing;
  {
    std::lock_guard guard(lock);
    if (reported != now)
    {
      reported = now;
      CLog::Log(LOGINFO, "DVBridge output: player-led Dolby Vision {}", now);
    }
  }
  if (!missing.empty())
    return false;
  if (target)
    *target = lldv;
  return true;
}

bool CWinSystemGbmGLESContext::TunnelHDR10Selected()
{
  const auto mode = DVOutput();
  return mode == DVBRIDGE::OutputMode::HDR10 || mode == DVBRIDGE::OutputMode::HDR10Plus;
}

bool CWinSystemGbmGLESContext::ShowsHDR(bool hlg)
{
  const auto component = CServiceBroker::GetSettingsComponent();
  const auto settings = component ? component->GetSettings() : nullptr;
  if (!settings || !settings->GetBool(SETTING_WINSYSTEM_IS_HDR_DISPLAY) || !IsHDRDisplay())
    return false;
  const auto display = GetDisplayHDRCapabilities();
  return hlg ? display.SupportsHLG() : display.SupportsHDR10();
}

bool CWinSystemGbmGLESContext::SupportsSDROutput(bool anyDisplay)
{
  // DV_SDR_OUTPUT=0 (native-dv.env): no SDR output at all, selected or as the fallback.
  const char* enabled = std::getenv("DV_SDR_OUTPUT");
  if ((enabled && std::strcmp(enabled, "0") == 0) || !std::dynamic_pointer_cast<CDRMAtomic>(m_DRM))
    return false;
  // An ordinary picture on the bridge's scanout: a progressive mode of a size the engine
  // takes as its canvas (dvvk_create_canvas: both sides multiples of 4, 64 to 4096).
  const auto* mode = m_DRM->GetSelectedMode();
  auto* connector = m_DRM->GetConnector();
  const auto sized = [](unsigned value) { return value >= 64 && value <= 4096 && value % 4 == 0; };
  return connector && connector->IsConnected() && mode && sized(mode->hdisplay) &&
         sized(mode->vdisplay) &&
         !(mode->flags & (DRM_MODE_FLAG_INTERLACE | DRM_MODE_FLAG_DBLSCAN)) &&
         CDVPrivateVulkan::HasSDR() && (anyDisplay || CDVPrivateVulkan::SDRDisplayUsable());
}

namespace
{
// Whether an SDR commit in BT.2020 ever worked on this connection (1), or the kernel refused
// every one (2: not asked for again until Kodi restarts).
std::atomic<int> sdrBT2020Verdict{0};
} // namespace

bool CWinSystemGbmGLESContext::SDRBT2020()
{
  // DV_SDR_BT2020=1 (BT.2020 colours). The picture is BT.2020 only where the link says so: the
  // driver signals BT.2020 RGB (the connector's Colorspace) and the display takes it (its
  // EDID's colorimetry block), as CroqueMr's CB1 asks; else BT.709, as without the setting.
  const char* wanted = std::getenv("DV_SDR_BT2020");
  if (!wanted || std::strcmp(wanted, "1") != 0)
    return false;
  auto* connector = m_DRM ? m_DRM->GetConnector() : nullptr;
  const char* missing =
      !(CDVPrivateVulkan::SDRFlags() & DVVK_SDR_BT2020) ? "the engine library has no BT.2020"
      : !connector || !connector->GetPropertyEnumValue("Colorspace", "BT2020_RGB")
          ? "the driver cannot signal BT.2020 RGB on this connector (Colorspace)"
      : !DisplayBT2020RGB() ? "the display's EDID does not list BT.2020 RGB"
      : sdrBT2020Verdict.load() == 2 ? "this connection refused it before"
                                     : nullptr;
  if (missing)
  {
    CLog::Log(LOGINFO, "DVBridge output: SDR in BT.709, not BT.2020: {}", missing);
    return false;
  }
  return true;
}

void CWinSystemGbmGLESContext::SDRBT2020Presented(bool presented)
{
  if (presented)
  {
    sdrBT2020Verdict = 1;
    m_dvSDRBT2020Failures = 0;
    return;
  }
  // Three refused commits, so that the link settling does not count; BT.709 from the next
  // picture, and where none ever worked, for the rest of the Kodi run.
  if (++m_dvSDRBT2020Failures < 3 || !DVBRIDGE::playbackSDRBT2020.exchange(false))
    return;
  if (sdrBT2020Verdict.load() == 0)
    sdrBT2020Verdict = 2;
  CLog::Log(LOGERROR, "DVBridge: the kernel refuses the SDR picture in BT.2020 on this "
            "connection; BT.709 for the rest of this video{}",
            sdrBT2020Verdict.load() == 2 ? " and until Kodi restarts" : "");
  auto& strings = CServiceBroker::GetResourcesComponent().GetLocalizeStrings();
  CGUIDialogKaiToast::QueueNotification(CGUIDialogKaiToast::Warning, strings.Get(45010),
                                        strings.Get(45160));
}

bool CWinSystemGbmGLESContext::PlainSourceSDR(bool hlg)
{
  // DV_SDR_HDR_SOURCES=0 (native-dv.env): HDR10, HDR10+ and HLG videos stay Kodi's. The video
  // OSD's SDR (playbackPlainSDR) takes them also where Kodi would show them as HDR.
  const char* enabled = std::getenv("DV_SDR_HDR_SOURCES");
  return !(enabled && std::strcmp(enabled, "0") == 0) && DVBRIDGE::playbackHDRSourcesSDR.load() &&
         (DVBRIDGE::playbackPlainSDR.load() || !ShowsHDR(hlg)) && SupportsSDROutput() &&
         DVHDR10PlusToDovi::StaticFunction() != nullptr;
}

bool DVBRIDGE::PlainSourceOutput(bool hlg)
{
  auto* window = dynamic_cast<CWinSystemGbmGLESContext*>(CServiceBroker::GetWinSystem());
  return window && window->PlainSourceSDR(hlg) && CDVPrivateVulkan::Usable();
}

bool DVBRIDGE::EngineVideo()
{
  return playbackEngineVideo.load();
}

bool DVBRIDGE::EngineSDROutput()
{
  auto* window = dynamic_cast<CWinSystemGbmGLESContext*>(CServiceBroker::GetWinSystem());
  return EngineVideo() && window && window->SupportsSDROutput() && CDVPrivateVulkan::Usable() &&
         (CDVPrivateVulkan::SDRFlags() & DVVK_SDR_VIDEO) && DVHDR10PlusToDovi::SDRFunction();
}

bool DVBRIDGE::EngineHDR10Output()
{
  auto* window = dynamic_cast<CWinSystemGbmGLESContext*>(CServiceBroker::GetWinSystem());
  return EngineVideo() && window && window->ShowsHDR(false) && window->SupportsTunnelHDR10() &&
         CDVPrivateVulkan::Usable() &&
         (DVHDR10PlusToDovi::Library().hdr10Flags & DVVK_HDR10_SOURCE) &&
         DVHDR10PlusToDovi::StaticFunction();
}

const char* DVBRIDGE::EngineVideoRefuses(const CVideoSettings& settings)
{
  // The engine crops, places, enlarges and adjusts the picture (dvvk_set_view); it does not
  // rotate it. Non-linear stretch is linear, as in Kodi's GLES renderer.
  if (settings.m_Orientation != 0)
    return "a rotation is set";
  if (!CDVPrivateVulkan::HasView() &&
      (settings.m_ViewMode != ViewModeNormal || settings.m_CustomZoomAmount != 1.0f ||
       settings.m_CustomPixelRatio != 1.0f || settings.m_CustomVerticalShift != 0.0f ||
       settings.m_Brightness != 50.0f || settings.m_Contrast != 50.0f))
    return "a zoom, view mode, brightness or contrast is set, which this engine library does not "
           "show (no dvvk_set_view)";
  return nullptr;
}

void DVBRIDGE::DeclineEngineVideo(const char* reason)
{
  CDVPrivateVulkan::TitleDeclined(reason);
}

bool DVBRIDGE::DolbyVisionOutput()
{
  auto* window = dynamic_cast<CWinSystemGbmGLESContext*>(CServiceBroker::GetWinSystem());
  return window && window->DVOutput() == OutputMode::Standard;
}

bool DVBRIDGE::SDROutputAvailable(const std::string& /*condition*/, const std::string& /*value*/,
                                  const std::shared_ptr<const CSetting>& /*setting*/)
{
  auto* window = dynamic_cast<CWinSystemGbmGLESContext*>(CServiceBroker::GetWinSystem());
  return window && window->SupportsSDROutput(true);
}

bool DVBRIDGE::SDRTargetAvailable(const std::string& condition, const std::string& value,
                                  const std::shared_ptr<const CSetting>& setting)
{
  constexpr uint32_t targets = DVVK_SDR_POWER | DVVK_SDR_BLACK;
  const auto settings = CServiceBroker::GetSettingsComponent()->GetSettings();
  return SDROutputAvailable(condition, value, setting) &&
         ((CDVPrivateVulkan::SDRFlags() & targets) == targets ||
          settings->GetInt("dvbridge.sdrtarget") != 0);
}

bool DVBRIDGE::SDRBT2020Available(const std::string& condition, const std::string& value,
                                  const std::shared_ptr<const CSetting>& setting)
{
  const auto settings = CServiceBroker::GetSettingsComponent()->GetSettings();
  return SDROutputAvailable(condition, value, setting) &&
         ((CDVPrivateVulkan::SDRFlags() & DVVK_SDR_BT2020) || settings->GetBool("dvbridge.sdrbt2020"));
}

bool DVBRIDGE::HDR10TargetAvailable(const std::string& /*condition*/,
                                    const std::string& /*value*/,
                                    const std::shared_ptr<const CSetting>& /*setting*/)
{
  auto* window = dynamic_cast<CWinSystemGbmGLESContext*>(CServiceBroker::GetWinSystem());
  const auto settings = CServiceBroker::GetSettingsComponent()->GetSettings();
  return (window && window->SupportsTunnelHDR10() &&
          (CDVPrivateVulkan::TargetFlags() & DVVK_HDR10_TARGET)) ||
         settings->GetInt("dvbridge.hdr10method") != 0;
}

void DVBRIDGE::HDR10TargetOptions(const std::shared_ptr<const CSetting>& setting,
                                  IntegerSettingOptions& list,
                                  int& /*current*/)
{
  // The engine's ranges for the display: peak 50 to 10000 cd/m2, black 0 to 0.5 cd/m2 (in
  // 0.0001 cd/m2).
  const std::string id = setting ? setting->GetId() : "";
  if (id == "dvbridge.hdr10peak")
    for (const int nits : {50, 100, 150, 200, 250, 300, 350, 400, 450, 500, 600, 700, 800, 900,
                           1000, 1100, 1200, 1300, 1400, 1500, 1600, 1800, 2000, 2500, 3000, 4000,
                           5000, 10000})
      list.emplace_back(StringUtils::Format("{} nits", nits), nits);
  else if (id == "dvbridge.hdr10blackcustom")
    for (const int black : {0, 1, 2, 5, 10, 20, 50, 100, 200, 500, 1000, 2000, 5000})
      list.emplace_back(StringUtils::Format("{:g}", black / 10000.0), black);
}

void DVBRIDGE::SDRCustomOptions(const std::shared_ptr<const CSetting>& setting,
                                IntegerSettingOptions& list,
                                int& /*current*/)
{
  // The engine's ranges for CB1's custom display: white 20 to 500 cd/m2, a pure power of 1.8
  // to 2.8 (thousandths), black 0 (a true zero) to 5 cd/m2 (thousandths).
  const std::string id = setting ? setting->GetId() : "";
  if (id == "dvbridge.sdrcustomwhite")
    for (const int nits : {20, 30, 40, 48, 50, 60, 70, 80, 90, 100, 120, 140, 160, 180, 200, 250,
                           300, 350, 400, 450, 500})
      list.emplace_back(std::to_string(nits), nits);
  else if (id == "dvbridge.sdrcustomgamma")
    for (int gamma = 1800; gamma <= 2800; gamma += 50)
      list.emplace_back(StringUtils::Format("{:.2f}", gamma / 1000.0), gamma);
  else if (id == "dvbridge.sdrcustomblack")
    for (const int black : {0, 5, 10, 20, 50, 100, 200, 500, 1000, 2000, 5000})
      list.emplace_back(StringUtils::Format("{:g}", black / 1000.0), black);
}

DVBRIDGE::OutputMode CWinSystemGbmGLESContext::DVOutput()
{
  using Mode = DVBRIDGE::OutputMode;
  const Mode selected = DVBRIDGE::playbackMode.load();
  const bool fallback = DVBRIDGE::playbackFallback.load();
  // Player-led Dolby Vision only where selected; where it is not here, the fallback goes on as
  // for Dolby Vision on a TV without it (the HDR10 conversion, then SDR).
  const bool playerLed = selected == Mode::PlayerLed;
  if (playerLed && SupportsTunnelLLDV())
    return selected;
  if (selected == Mode::Disabled || (selected == Mode::Standard && SupportsNativeDVOutput()))
    return selected;
  if (selected != Mode::SDR)
  {
    // The HDR10 conversion: selected (HDR10+ is HDR10 where the TV has no HDR10+), or in
    // place of Dolby Vision on a TV without it.
    if (((selected != Mode::Standard && !playerLed) || fallback) && SupportsTunnelHDR10())
      return selected == Mode::Standard || playerLed ? Mode::HDR10 : selected;
    if (!fallback)
      return Mode::Disabled;
    // A display that shows HDR gets an HDR base layer from Kodi as it is: more of the
    // picture than its SDR conversion.
    if (const int base = DVBRIDGE::playbackBaseLayerHDR.load(); base && ShowsHDR(base == 2))
      return Mode::Disabled;
  }
  return SupportsSDROutput() ? Mode::SDR : Mode::Disabled;
}

void CWinSystemGbmGLESContext::ReportFallback(DVBRIDGE::OutputMode selected,
                                              DVBRIDGE::OutputMode output)
{
  static std::atomic<unsigned> reported{0};
  const bool playerLed = selected == DVBRIDGE::OutputMode::PlayerLed;
  const unsigned bit = 1u << (static_cast<unsigned>(output) + (playerLed ? 8 : 0));
  CLog::Log(LOGINFO, "DVBridge output: mode {} is not available on this display; using {} "
            "(Automatic fallback)", static_cast<int>(selected), static_cast<int>(output));
  if (reported.fetch_or(bit) & bit)
    return;
  auto& strings = CServiceBroker::GetResourcesComponent().GetLocalizeStrings();
  const bool sdr = output == DVBRIDGE::OutputMode::SDR;
  CGUIDialogKaiToast::QueueNotification(
      CGUIDialogKaiToast::Info, strings.Get(45010),
      strings.Get(playerLed ? (sdr ? 45169 : 45168) : (sdr ? 45136 : 45137)));
}

void CWinSystemGbmGLESContext::TunnelHDR10PlusPresented(bool presented)
{
  if (presented)
  {
    tunnelHDR10PlusVerdict = 1;
    m_dvTunnelHDR10PlusFailures = 0;
    return;
  }
  // The kernel refuses the packets (another sink after a hotplug, a VSVDB version it does not
  // take): HDR10 for the rest of the title, the property cleared with the next picture. Three
  // refused commits, so that the link settling does not count; where none ever worked the
  // option is withdrawn too.
  if (++m_dvTunnelHDR10PlusFailures < 3 || DVBRIDGE::playbackHDR10PlusFallback.exchange(true))
    return;
  if (tunnelHDR10PlusVerdict.load() == 0)
    tunnelHDR10PlusVerdict = 2;
  CLog::Log(LOGERROR, "DVBridge: the kernel refuses HDR10+ packets on this connection; HDR10 for the "
            "rest of this video{}", tunnelHDR10PlusVerdict.load() == 2
                ? ", and Convert Dolby Vision to HDR10+ is unavailable until Kodi restarts" : "");
  auto& strings = CServiceBroker::GetResourcesComponent().GetLocalizeStrings();
  CGUIDialogKaiToast::QueueNotification(CGUIDialogKaiToast::Warning, strings.Get(45010),
                                        strings.Get(45125));
}

void CWinSystemGbmGLESContext::TunnelHDR10Presented(bool presented)
{
  if (presented)
  {
    tunnelHDR10Verdict = 1;
    m_dvTunnelHDR10Failures = 0;
    return;
  }
  // A connection that never took one: the kernel refuses the format here. Give the title back
  // to plain playback (the option is hidden from now on). Ten attempted commits, so that a
  // few failures while the link settles do not count (frames held back by the HDMI recovery
  // are not attempted).
  if (tunnelHDR10Verdict.load() != 0 || ++m_dvTunnelHDR10Failures < 10)
    return;
  tunnelHDR10Verdict = 2;
  CLog::Log(LOGERROR, "DVBridge: this connection refuses HDR10 through the tunnel; Convert Dolby "
            "Vision to HDR10 is unavailable until Kodi restarts, the title plays without conversion");
  auto& strings = CServiceBroker::GetResourcesComponent().GetLocalizeStrings();
  CGUIDialogKaiToast::QueueNotification(CGUIDialogKaiToast::Error, strings.Get(45010),
                                        strings.Get(45101));
  DVBRIDGE::RestartForOutput();
}

void CWinSystemGbmGLESContext::TunnelLLDVPresented(bool presented)
{
  if (presented)
  {
    m_dvTunnelLLDVFailures = 0;
    return;
  }
  // The kernel refuses the format here (its own test of the TV's Dolby block, the link), or the
  // picture is not player-led. Ten attempted commits in a row, so that the link settling does
  // not count (frames held back by the HDMI recovery are not attempted); then the title
  // restarts with the fallback's output and player-led is not offered until Kodi restarts.
  if (++m_dvTunnelLLDVFailures < 10 || DVBRIDGE::lldvUnavailable.exchange(true))
    return;
  CLog::Log(LOGERROR, "DVBridge: {} player-led Dolby Vision commits in a row refused on this "
            "connection (DVBRIDGE_TUNNEL_FORMAT lldv); not offered again until Kodi restarts, "
            "the title restarts with the Automatic fallback's output", m_dvTunnelLLDVFailures);
  auto& strings = CServiceBroker::GetResourcesComponent().GetLocalizeStrings();
  CGUIDialogKaiToast::QueueNotification(CGUIDialogKaiToast::Error, strings.Get(45010),
                                        strings.Get(45170));
  DVBRIDGE::RestartForOutput();
}

void DVBRIDGE::OutputModeOptions(const std::shared_ptr<const CSetting>& setting,
                                 IntegerSettingOptions& list, int& current)
{
  // Dolby Vision and Off always; the conversions only where this connection has them.
  auto& strings = CServiceBroker::GetResourcesComponent().GetLocalizeStrings();
  auto* window = dynamic_cast<CWinSystemGbmGLESContext*>(CServiceBroker::GetWinSystem());
  list.emplace_back(strings.Get(45012), static_cast<int>(OutputMode::Standard));
  if (window && window->SupportsTunnelLLDV())
    list.emplace_back(strings.Get(45167), static_cast<int>(OutputMode::PlayerLed));
  if (window && window->SupportsTunnelHDR10())
    list.emplace_back(strings.Get(45013), static_cast<int>(OutputMode::HDR10));
  if (window && window->SupportsTunnelHDR10Plus())
    list.emplace_back(strings.Get(45120), static_cast<int>(OutputMode::HDR10Plus));
  if (window && window->SupportsSDROutput())
    list.emplace_back(strings.Get(45126), static_cast<int>(OutputMode::SDR));
  list.emplace_back(strings.Get(45014), static_cast<int>(OutputMode::Disabled));
}

bool DVBRIDGE::HDR10PlusToDVAvailable(const std::string& /*condition*/,
                                      const std::string& /*value*/,
                                      const std::shared_ptr<const CSetting>& /*setting*/)
{
  // A Dolby Vision TV on this connection and an engine with the conversion.
  auto* window = dynamic_cast<CWinSystemGbmGLESContext*>(CServiceBroker::GetWinSystem());
  return window && window->SupportsNativeDVOutput() && CDVPrivateVulkan::Usable() &&
         DVHDR10PlusToDovi::Available();
}

namespace
{
using DVBRIDGE::TitleOutput;

// The video OSD's Output mode: what the playing video is, the outputs this display and the
// engine have for it now (the tests of the Output mode setting and of the HDR10+ conversion),
// and the one it has.
struct TitleChoices
{
  TitleOutput source{TitleOutput::None}; // DolbyVision, HDR10, HDR10Plus, HLG; None: SDR
  std::vector<TitleOutput> offered;
  TitleOutput current{TitleOutput::None};
};

TitleChoices PlayingTitleChoices()
{
  TitleChoices choices;
  const auto player = CServiceBroker::GetAppComponents().GetComponent<CApplicationPlayer>();
  auto* window = dynamic_cast<CWinSystemGbmGLESContext*>(CServiceBroker::GetWinSystem());
  if (!window || !player || !player->IsPlayingVideo())
    return choices;
  VideoStreamInfo info;
  player->GetVideoStreamInfo(CURRENT_STREAM, info);
  // The stream says HDR10 for an HDR10+ video too: its pictures say HDR10+.
  switch (info.hdrType)
  {
    case StreamHdrType::HDR_TYPE_DOLBYVISION:
      choices.source = TitleOutput::DolbyVision;
      break;
    case StreamHdrType::HDR_TYPE_HDR10:
    case StreamHdrType::HDR_TYPE_HDR10PLUS:
      choices.source = info.hdrType == StreamHdrType::HDR_TYPE_HDR10PLUS ||
                               DVBRIDGE::playbackSourceHDR10Plus.load()
                           ? TitleOutput::HDR10Plus
                           : TitleOutput::HDR10;
      break;
    case StreamHdrType::HDR_TYPE_HLG:
      choices.source = TitleOutput::HLG;
      break;
    default:
      return choices;
  }
  const bool engine = CDVPrivateVulkan::Usable();
  const bool dolbyVision = engine && window->SupportsNativeDVOutput();
  {
    std::lock_guard lock(DVBRIDGE::detail::titleLock);
    choices.current = DVBRIDGE::detail::title.output;
  }
  if (choices.source == TitleOutput::DolbyVision)
  {
    // The Output mode setting's outputs (OutputModeOptions), Dolby Vision where the TV has it.
    if (dolbyVision)
      choices.offered.push_back(TitleOutput::DolbyVision);
    if (engine && window->SupportsTunnelLLDV())
      choices.offered.push_back(TitleOutput::PlayerLed);
    if (window->SupportsTunnelHDR10())
      choices.offered.push_back(TitleOutput::HDR10);
    if (window->SupportsTunnelHDR10Plus())
      choices.offered.push_back(TitleOutput::HDR10Plus);
    if (window->SupportsSDROutput())
      choices.offered.push_back(TitleOutput::SDR);
    if (choices.current != TitleOutput::None || !engine)
      return choices;
    switch (window->DVOutput())
    {
      case DVBRIDGE::OutputMode::Standard:
        choices.current = TitleOutput::DolbyVision;
        break;
      case DVBRIDGE::OutputMode::PlayerLed:
        choices.current = TitleOutput::PlayerLed;
        break;
      case DVBRIDGE::OutputMode::HDR10:
        choices.current = TitleOutput::HDR10;
        break;
      case DVBRIDGE::OutputMode::HDR10Plus:
        // (HDR10 on a TV without HDR10+, or after a picture HDR10+ could not represent)
        choices.current = window->SupportsTunnelHDR10Plus() &&
                                  !DVBRIDGE::playbackHDR10PlusFallback.load()
                              ? TitleOutput::HDR10Plus
                              : TitleOutput::HDR10;
        break;
      case DVBRIDGE::OutputMode::SDR:
        choices.current = TitleOutput::SDR;
        break;
      default:
        break;
    }
    return choices;
  }
  // A video without Dolby Vision: itself where Kodi shows it as HDR, Dolby Vision on the
  // HDR10+ and HDR10 conversions' terms (HDR10PlusToDVAvailable), the SDR output.
  const bool hlg = choices.source == TitleOutput::HLG;
  const auto convertStatic = DVHDR10PlusToDovi::StaticFunction();
  if (window->ShowsHDR(hlg))
    choices.offered.push_back(choices.source);
  const bool toDolbyVision = choices.source == TitleOutput::HDR10Plus
                                 ? DVHDR10PlusToDovi::Available()
                                 : choices.source == TitleOutput::HDR10 && convertStatic;
  if (dolbyVision && toDolbyVision)
    choices.offered.push_back(TitleOutput::DolbyVision);
  const char* sources = std::getenv("DV_SDR_HDR_SOURCES");
  if (!(sources && std::strcmp(sources, "0") == 0) && window->SupportsSDROutput() && convertStatic)
    choices.offered.push_back(TitleOutput::SDR);
  if (choices.current != TitleOutput::None)
    return choices;
  if (choices.source == TitleOutput::HDR10Plus && DVBRIDGE::playbackHDR10PlusToDV.load() &&
      DVBRIDGE::DolbyVisionOutput() && dolbyVision)
    choices.current = TitleOutput::DolbyVision;
  else if (DVBRIDGE::PlainSourceOutput(hlg))
    choices.current = TitleOutput::SDR;
  else if (window->ShowsHDR(hlg))
    choices.current = choices.source;
  return choices;
}
} // namespace

void DVBRIDGE::RestartForOutput()
{
  detail::outputRestart.store(true);
  CServiceBroker::GetAppMessenger()->PostMsg(TMSG_MEDIA_RESTART);
}

bool DVBRIDGE::TitleOutputOffered()
{
  return PlayingTitleChoices().offered.size() >= 2;
}

int DVBRIDGE::TitleOutputCurrent()
{
  return static_cast<int>(PlayingTitleChoices().current);
}

void DVBRIDGE::TitleOutputOptions(const std::shared_ptr<const CSetting>& /*setting*/,
                                  IntegerSettingOptions& list,
                                  int& /*current*/)
{
  auto& strings = CServiceBroker::GetResourcesComponent().GetLocalizeStrings();
  const auto choices = PlayingTitleChoices();
  const bool dolbyVision = choices.source == TitleOutput::DolbyVision;
  for (const auto output : choices.offered)
  {
    int label = 45126; // Convert to SDR
    switch (output)
    {
      case TitleOutput::DolbyVision:
        label = dolbyVision ? 45124 : 45145; // Dolby Vision, Convert to Dolby Vision
        break;
      case TitleOutput::HDR10:
        label = dolbyVision ? 45013 : 45142; // Convert to HDR10, HDR10 (original)
        break;
      case TitleOutput::HDR10Plus:
        label = dolbyVision ? 45120 : 45143; // Convert to HDR10+, HDR10+ (original)
        break;
      case TitleOutput::HLG:
        label = 45144; // HLG (original)
        break;
      case TitleOutput::PlayerLed:
        label = 45167; // Dolby Vision (player-led)
        break;
      default:
        break;
    }
    list.emplace_back(strings.Get(label), static_cast<int>(output));
  }
}

bool DVBRIDGE::SelectTitleOutput(int value)
{
  const auto choices = PlayingTitleChoices();
  const auto output = static_cast<TitleOutput>(value);
  if (output == choices.current ||
      std::find(choices.offered.begin(), choices.offered.end(), output) == choices.offered.end())
    return false;
  detail::TitleOverride title;
  title.output = output;
  if (choices.source == TitleOutput::DolbyVision)
    title.mode = output == TitleOutput::HDR10       ? OutputMode::HDR10
                 : output == TitleOutput::HDR10Plus ? OutputMode::HDR10Plus
                 : output == TitleOutput::SDR       ? OutputMode::SDR
                 : output == TitleOutput::PlayerLed ? OutputMode::PlayerLed
                                                    : OutputMode::Standard;
  else
  {
    // (the conversions to Dolby Vision are the Dolby Vision output's)
    title.mode = OutputMode::Standard;
    title.hdr10PlusToDV = output == TitleOutput::DolbyVision &&
                          choices.source == TitleOutput::HDR10Plus;
    title.hdr10ToDV = output == TitleOutput::DolbyVision && choices.source == TitleOutput::HDR10;
    title.plainSDR = output == TitleOutput::SDR;
  }
  // HDR10 <-> HDR10+ of a Dolby Vision video through the tunnel: the engine and the window
  // follow these within the title, as they do for the HDR10+ fallback (WantedOutputMode).
  // Anything else is another signal: the title restarts where it is, as for StartFailed().
  const auto tunnelHDR10 = [](TitleOutput o)
  { return o == TitleOutput::HDR10 || o == TitleOutput::HDR10Plus; };
  const bool live = choices.source == TitleOutput::DolbyVision && tunnelHDR10(choices.current) &&
                    tunnelHDR10(output) && playbackTunnelHDR10.load() && !playbackSDR.load() &&
                    !playbackHDR10PlusFallback.load();
  {
    std::lock_guard lock(detail::titleLock);
    title.path = detail::titlePath;
    detail::title = title;
  }
  detail::titleState = live ? 2 : 1;
  CLog::Log(LOGINFO, "DVBridge: video OSD: this title's output {} -> {} ({}; the settings are "
            "unchanged)", TitleOutputName(choices.current), TitleOutputName(output),
            live ? "switched while it plays" : "the title restarts where it is");
  if (live)
  {
    playbackMode.store(title.mode);
    playbackTunnelHDR10Plus.store(output == TitleOutput::HDR10Plus);
    return false;
  }
  DVBRIDGE::RestartForOutput();
  return true;
}

bool CWinSystemGbmGLESContext::BeginDVBridge()
{
  const auto failure = [this](const char* stage) {
    if (DVBRIDGE::DiagnosticsEnabled() &&
        m_dvSetupFailures.Record(DVBRIDGE::DiagnosticNowMs(), stage))
      CLog::Log(LOGERROR, "DVBridge setup: stage={} failures={} size={}x{} depth={} renderable={}",
          stage, m_dvSetupFailures.Count(), m_nWidth, m_nHeight,
          GetOutputBitDepth(), m_renderableType);
    return false;
  };
  // An output already begun stays what it is; a new one is the video's (DVOutput; the SDR
  // output for a video without Dolby Vision). The tunnel is 3840x2160; SDR output takes
  // the mode's size where the engine does.
  const auto output = m_dvPlainVideo == DVBRIDGE::PLAIN_HDR10 ? DVBRIDGE::OutputMode::HDR10
                     : m_dvPlainVideo                       ? DVBRIDGE::OutputMode::SDR
                                                            : DVOutput();
  const bool sdr = m_dvState.Captured() ? !m_dvState.Tunnel()
                                        : output == DVBRIDGE::OutputMode::SDR;
  const auto sized = [](int value) { return value >= 64 && value <= 4096 && value % 4 == 0; };
  if ((sdr ? !sized(m_nWidth) || !sized(m_nHeight) : m_nWidth != 3840 || m_nHeight != 2160) ||
      GetOutputBitDepth() != 8 || m_renderableType != EGL_OPENGL_ES3_BIT)
    return failure("output-format");
  if (m_dvState.Captured())
  {
    // Video takes the output as it is, also one a refused restore left behind.
    const bool ready = m_dvBridge && m_guiCompositing && m_compositeShader;
    if (ready)
      m_dvRestorePending = false;
    return ready;
  }
  auto drm = std::dynamic_pointer_cast<CDRMAtomic>(m_DRM);
  if (!drm)
    return failure("atomic-output-unavailable");
  if (!m_dvBridge)
    m_dvBridge = std::make_unique<CDVBridgeGLES>();
  if (!m_dvBridge->Initialize())
    return failure("renderer-init");
  m_dvBridge->SetCanvas(m_nWidth, m_nHeight);
  if (!m_dvState.Captured() && !m_dvState.Capture(*drm, !sdr))
    return failure("drm-state-capture");
  if (output != DVBRIDGE::playbackMode.load() && !m_dvPlainVideo)
    ReportFallback(DVBRIDGE::playbackMode.load(), output);
  // SDR output: the engine converts, the scanout is an ordinary picture (BT.2020 where asked
  // for and the link has it).
  const bool bt2020 = sdr && m_dvPlainVideo != DVBRIDGE::PLAIN_SDR && SDRBT2020();
  DVBRIDGE::playbackSDRBT2020.store(bt2020);
  m_dvSDRBT2020Failures = 0;
  if (DVBRIDGE::playbackSDR.exchange(sdr) != sdr && sdr)
    CLog::Log(LOGINFO, "DVBridge output: SDR (Vulkan engine, an ordinary RGB picture, {}x{}{}{})",
              m_nWidth, m_nHeight, bt2020 ? ", BT.2020 (Colorspace BT2020_RGB)" : "",
              m_dvPlainVideo ? "; a video without Dolby Vision" : "");
  // Player-led Dolby Vision: the tunnel with the engine mapping to the TV's own target.
  DVBRIDGE::LLDVTarget lldvTarget;
  const bool tunnelLLDV =
      !sdr && output == DVBRIDGE::OutputMode::PlayerLed && SupportsTunnelLLDV(&lldvTarget);
  if (tunnelLLDV)
    DVBRIDGE::SetLLDVTarget(lldvTarget);
  m_dvTunnelLLDVFailures = 0;
  if (DVBRIDGE::playbackTunnelLLDV.exchange(tunnelLLDV) != tunnelLLDV && tunnelLLDV)
    CLog::Log(LOGINFO, "DVBridge output: player-led Dolby Vision through the tunnel (Vulkan "
              "engine, DVBRIDGE_TUNNEL_FORMAT lldv, {} useful bits)", lldvTarget.bits);
  // HDR10 through the tunnel is the tunnel's output with the engine in HDR10.
  const bool hdr10Source = !sdr && m_dvPlainVideo == DVBRIDGE::PLAIN_HDR10;
  DVBRIDGE::playbackHDR10Source.store(hdr10Source);
  const bool tunnelHDR10 = !sdr && (TunnelHDR10Selected() || hdr10Source);
  // HDR10+ on top where asked for and the TV has it (else HDR10), with the TV's version.
  const bool tunnelHDR10Plus = tunnelHDR10 && !hdr10Source &&
                               DVBRIDGE::playbackMode.load() == DVBRIDGE::OutputMode::HDR10Plus &&
                               SupportsTunnelHDR10Plus();
  DVBRIDGE::playbackHDR10PlusFlags.store(
      DisplayHDR10PlusVersion() >= 1 ? static_cast<uint32_t>(DVVK_HDR10PLUS_V1) : 0u);
  const bool plusChanged = DVBRIDGE::playbackTunnelHDR10Plus.exchange(tunnelHDR10Plus) != tunnelHDR10Plus;
  if ((DVBRIDGE::playbackTunnelHDR10.exchange(tunnelHDR10) != tunnelHDR10 || plusChanged) && !sdr)
    CLog::Log(LOGINFO, "DVBridge output: {}", tunnelHDR10Plus
              ? "HDR10+ through the tunnel (Vulkan engine, DVBRIDGE_TUNNEL_FORMAT hdr10, HDR10PLUS_METADATA)"
              : tunnelHDR10
              ? "HDR10 through the tunnel (Vulkan engine, DVBRIDGE_TUNNEL_FORMAT hdr10)"
              : "Dolby Vision");
  if (tunnelHDR10Plus && plusChanged)
    CLog::Log(LOGINFO, "DVBridge HDR10+: the TV's HDR10+ application version {}",
              DisplayHDR10PlusVersion());
  m_compositeShader.reset();
  return SetGuiCompositing(AVCOL_TRC_SMPTE2084);
}

bool CWinSystemGbmGLESContext::SetVideoOutput(const VideoPicture* picture)
{
  HoldPresenter("the video output changes");
  m_dvVideo = picture != nullptr;
  m_dvPlainVideo = picture ? picture->doviPlain : DVBRIDGE::PLAIN_NONE;
  if (picture)
  {
    CDVPrivateVulkan::VideoConfigured();
    DVBRIDGE::TitleOutputConfigured();
  }
  else
    ++playbacksEnded;
  // A video that does not use the bridge after all (a software-decoded picture of a Dolby
  // Vision stream): its mode goes with the next ordinary page, not with a native frame that
  // never comes.
  if (picture && !DVBridgeRequested(picture))
    m_dvModesetDeferred = false;
  // A stop held for the refresh restore (EndDVBridgeAtStop) keeps the signal through renderer
  // teardown while the surface keeps its depth; it is restored in the refresh change.
  const bool sameDepth = VideoOutputBitDepth(picture) == GetOutputBitDepth();
  const bool keepHeldStop = m_dvExitPending && !picture && sameDepth;
  // The menu output continues into native DV video, and through the teardown that handed it back.
  const bool keepMenu = (m_dvMenu || m_dvStartup) && sameDepth &&
                        (!picture || (DVBridgeRequested(picture) && !m_dvPlainVideo &&
                                      DVOutput() == DVBRIDGE::OutputMode::Standard));
  if (keepMenu && picture)
  {
    m_dvMenu = false;
    m_dvStartup = false;
    m_dvMenuModeset = false;
    m_dvBridge->Reset();
    CLog::Log(LOGINFO, "DVBridge: menu output handed to the video");
  }
  else if (!keepHeldStop && !keepMenu)
  {
    // Restore with the current surface before EGL replaces its buffers.
    if (m_dvState.Captured() && !EndDVBridge())
      return false;
    m_dvBridge.reset();
  }
  return CWinSystemGbmEGLContext::SetVideoOutput(picture);
}

DVPrivateOverlay CWinSystemGbmGLESContext::GuiOverlay(unsigned slot, bool empty,
                                                      uint64_t writes) const
{
  DVPrivateOverlay gui;
  if (!empty)
  {
    const GuiBuffer& buffer = m_guiBuffers[slot];
    gui.texture = slot == 0 ? m_guiFbo.Texture() : buffer.texture;
    if (buffer.bo)
    {
      gui.dmabufFd = buffer.fd;
      gui.dmabufFormat = DRM_FORMAT_ABGR8888;
      gui.dmabufPlanes = buffer.planes;
      std::copy(std::begin(buffer.strides), std::end(buffer.strides), gui.dmabufStrides);
      std::copy(std::begin(buffer.offsets), std::end(buffer.offsets), gui.dmabufOffsets);
      gui.dmabufModifier = buffer.modifier;
    }
  }
  gui.flipY = 1;
  gui.writes = writes;
  // GUI709 -> BT2020 -> common LMS; the engine inverts the current movie matrices.
  const double rgb[9]{.6274,.3293,.0433,.0691,.9195,.0114,.0164,.0880,.8956};
  const double lms[9]{7222,8771,390,2654,12430,1300,0,422,15962};
  for (unsigned i = 0; i < 3; ++i)
    for (unsigned j = 0; j < 3; ++j)
      for (unsigned k = 0; k < 3; ++k)
        gui.rgbToLms[3*i+j] += lms[3*i+k] * rgb[3*k+j] / 16384.0;
  return gui;
}

DVPrivateOverlay CWinSystemGbmGLESContext::PageOverlay(const IGuiPageSink::Page& page,
                                                       uint64_t writes) const
{
  // The GUI's colour; an empty page is no overlay.
  DVPrivateOverlay gui = GuiOverlay(0, true, writes);
  gui.flipY = 0;
  if (!page.empty)
  {
    gui.dmabufFd = page.planes[0].fd;
    gui.dmabufFormat = DRM_FORMAT_ABGR8888;
    gui.dmabufPlanes = std::min(page.planeCount, DVPrivateOverlay::kMaxPlanes);
    for (unsigned plane = 0; plane < gui.dmabufPlanes; ++plane)
    {
      gui.dmabufOffsets[plane] = page.planes[plane].offset;
      gui.dmabufStrides[plane] = page.planes[plane].stride;
    }
    gui.dmabufModifier = page.modifier;
  }
  return gui;
}

bool CWinSystemGbmGLESContext::RenderDVBridge(const CDVBridgeGLES::Layer& layer,
                                            const AVFrame* enhancement,
                                            const CDVMetadataBuffer& metadata,
                                            dvbridge_geometry geometry,
                                            const DVPictureView& view)
{
  CFrameStats::CScope stats(CFrameStats::Phase::RENDER_ENGINE);
  if (m_dvStartup)
  {
    m_dvStartup = false;
    m_dvBridge->Reset();
    CLog::Log(LOGINFO, "DVBridge: startup output handed to the video");
  }
  m_dvFrame = false;
  if (auto drm = std::dynamic_pointer_cast<CDRMAtomic>(m_DRM); drm && !drm->DVRetryReady())
    return false;
  if (!BeginDVBridge())
    return false;
  {
    std::unique_lock lock(m_presenterPlacement);
    m_presenterGeometry = geometry;
    m_presenterView = view;
    m_presenterPlaced = true;
  }
  // PGS (PQ bitmap) subtitles are drawn into the GUI layer with native coverage
  // (palette converted to sRGB), so the engine composites them like other GUI.
  const bool overlayFree = !m_dvOverlays &&
      (m_guiWillRender ? GetGUIElementCount() == 0 : CanReuseGuiComposite() && m_guiFboClean);
  DVPrivateOverlay gui;
  if (m_nativeGuiCoverage)
  {
    if (!m_guiRasterReady || !m_guiFbo.IsValid() ||
        m_guiFboWidth != m_nWidth || m_guiFboHeight != m_nHeight)
      return false;
    gui = GuiOverlay(m_guiSlot, overlayFree, m_guiWrites);
    const char* revisionCache = std::getenv("DV_PRIVATE_GUI_REVISION");
    if (revisionCache && std::strcmp(revisionCache, "1") == 0)
      gui.revision = m_guiRevision;
  }
  // The pages' overlay until the main loop draws a GUI after them.
  const bool pages = m_overlayPage && m_guiWrites == m_overlayGuiWrites;
  if (m_nativeGuiCoverage && pages)
    gui = PageOverlay(*m_overlayPage, m_overlayWrites);
  if (!m_nativeGuiCoverage && !overlayFree)
    return false;
  // The picture on screen may stay there for this refresh unless a mode or signal change
  // waits for the next commit.
  const auto atomic = std::dynamic_pointer_cast<CDRMAtomic>(m_DRM);
  const bool mayHold = atomic && atomic->DVScanoutStable() && !m_dvModesetDeferred;
  m_dvFrame = m_dvBridge->PrepareHardware(layer, enhancement, metadata, geometry, view,
                                         m_nativeGuiCoverage ? &gui : nullptr, mayHold);
  if (!m_dvFrame && m_dvBridge->TakeOverlayRefused() && (pages || m_guiBufferCount))
  {
    if (pages)
    {
      m_overlayPagesRefused = true;
      m_overlayPage.reset();
    }
    else
      RefuseGuiLayout();
    return false;
  }
  if (m_dvFrame && !pages)
    m_overlayPage.reset();
  if (m_dvFrame)
    m_dvExitPending = false;
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  return m_dvFrame;
}

bool CWinSystemGbmGLESContext::EndDVBridge()
{
  HoldPresenter("the native output ends");
  m_overlayPage.reset();
  DVBRIDGE::playbackSDR.store(false);
  DVBRIDGE::playbackSDRBT2020.store(false);
  DVBRIDGE::playbackTunnelHDR10.store(false);
  DVBRIDGE::playbackHDR10Source.store(false);
  DVBRIDGE::PublishTunnelHDR10(nullptr);
  // HDR10+ ends with the output (the restore commit clears HDR10PLUS_METADATA).
  DVBRIDGE::playbackTunnelHDR10Plus.store(false);
  DVBRIDGE::playbackHDR10PlusFallback.store(false);
  DVBRIDGE::PublishTunnelHDR10Plus({});
  m_dvTunnelHDR10PlusFailures = 0;
  m_dvTunnelHDR10Warned = false;
  m_dvTunnelHDR10Failures = 0;
  DVBRIDGE::playbackTunnelLLDV.store(false);
  DVBRIDGE::pictureLLDV.store(false);
  m_dvTunnelLLDVFailures = 0;
  m_dvTunnelLLDVWarned = false;
  m_dvStartup = false;
  m_dvExitPending = false;
  m_dvMenu = false;
  m_dvMenuModeset = false;
  m_dvFrame = false;
  // Never reset Kodi's ordinary HDR GUI compositor unless we owned DV output.
  if (!m_dvState.Captured())
  {
    m_dvRestorePending = false;
    return true;
  }
  {
    // Restore signaling with a clean ordinary framebuffer, never tunnel pixels.
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glFinish();
    // The swap leaves another buffer of the chain as the back buffer.
    m_nativeBackBufferCleared = false;
    if (!m_eglContext.TrySwapBuffers() || !FlipDVBridgePage(m_dvState, true))
    {
      // The state flags above are cleared: without this nothing would come back here, and
      // the GUI would stay unseen under the tunnel's signal.
      m_dvRestorePending = true;
      if (DVBRIDGE::DiagnosticsEnabled() &&
          m_dvSetupFailures.Record(DVBRIDGE::DiagnosticNowMs(), "restore"))
        CLog::Log(LOGERROR, "DVBridge: output restoration failed; retaining scanout state; failures={}",
            m_dvSetupFailures.Count());
      return false;
    }
  }
  m_dvRestorePending = false;
  if (DVBRIDGE::DiagnosticsEnabled() &&
      m_dvSetupFailures.Recovered(DVBRIDGE::DiagnosticNowMs()))
    CLog::Log(LOGINFO, "DVBridge: normal display restored after failures={}", m_dvSetupFailures.Count());
  // The ordinary signal is on the display: the GUI is composed for it from here on, whatever
  // the bridge's own retirement says.
  SetGuiCompositing(0);
  if (m_dvBridge)
  {
    if (!m_dvBridge->DisplayReplaced()) return false;
    m_dvBridge->Reset();
  }
  return true;
}

bool CWinSystemGbmGLESContext::EndDVBridgeAtStop()
{
  HoldPresenter("the video stops");
  m_dvState.RestoreSDR();
  // The menu output continues; a refresh restore is carried by its next frame. (Only the
  // tunnel has a menu output: SDR output's signal is the desktop's own.)
  if (m_dvState.Captured() && m_dvState.Tunnel() && m_dvBridge && !m_dvMenuFailed &&
      DVBRIDGE::MenuModeEnabled())
  {
    m_dvMenu = true;
    m_dvFrame = false;
    m_dvBridge->Reset();
    // The menu must not reuse the GUI target shared with native movie composition.
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    CleanupGuiFbo();
    m_guiFboWidth = m_guiFboHeight = 0;
    m_guiFboClean = false;
    m_guiRasterReady = false;
    CLog::Log(LOGINFO, "DVBridge: output handed back to the menu");
    return true;
  }
  // Kodi restores the desktop refresh rate right after a stop when it switched for the video.
  // Keep the DV signal (and the last frame) until then, so the restore is one HDMI change.
  // SDR output has no signal of its own to keep.
  if (m_dvState.Captured() && m_dvState.Tunnel())
  {
    auto& gfx = GetGfxContext();
    const RESOLUTION desktop = CDisplaySettings::GetInstance().GetCurrentResolution();
    const auto& desktopInfo = CDisplaySettings::GetInstance().GetResolutionInfo(desktop);
    const bool restoreExpected =
        CServiceBroker::GetSettingsComponent()->GetSettings()->GetInt(
            CSettings::SETTING_VIDEOPLAYER_ADJUSTREFRESHRATE) != ADJUST_REFRESHRATE_OFF &&
        gfx.GetVideoResolution() != desktop && desktopInfo.iWidth == m_nWidth &&
        desktopInfo.iHeight == m_nHeight;
    if (restoreExpected)
    {
      m_dvExitPending = true;
      m_dvExitDeadline.Set(2500ms);
      m_dvFrame = false;
      CLog::Log(LOGINFO, "DVBridge: keeping the signal for the refresh restore");
      return true;
    }
  }
  return EndDVBridge();
}

bool CWinSystemGbmGLESContext::CompleteModeset()
{
  if (m_dvRestoreWithModeset)
  {
    m_dvRestoreWithModeset = false;
    // The restore commit carries the mode SetFullScreen() selected.
    if (!EndDVBridge())
      return false;
    m_dvBridge.reset();
    CLog::Log(LOGINFO, "DVBridge: signal restored in the refresh change");
    return true;
  }
  if (m_dvMenuModeset)
  {
    CLog::Log(LOGINFO, "DVBridge: refresh change left to the next menu frame");
    return true;
  }
  if (m_dvModesetDeferred)
  {
    const char* startup = std::getenv("DV_PRIVATE_STARTUP_SIGNAL");
    if ((!startup || std::strcmp(startup, "0") != 0) &&
        DVOutput() == DVBRIDGE::OutputMode::Standard && BeginDVStartup())
    {
      m_dvModesetDeferred = false;
      m_dvModesetDeadline.Set(10000ms);
      return true;
    }
    // The bridge's first commit carries the mode (see PresentRender).
    m_dvModesetDeadline.Set(3000ms);
    CLog::Log(LOGINFO, "DVBridge: refresh change left to the first native frame");
    return true;
  }
  return CWinSystemGbm::CompleteModeset();
}

bool CWinSystemGbmGLESContext::BeginDVStartup()
{
  // Establish the final HDMI signal while clients are still display-lost, before
  // decoding releases the playback clocks. The black frame carries valid metadata.
  if (!BeginDVBridge())
    return false;
  CFrameBufferObject black;
  bool presented = false;
  if (black.Initialize() &&
      black.CreateAndBindToTexture(GL_TEXTURE_2D, m_nWidth, m_nHeight, GL_RGBA) &&
      black.BeginRender())
  {
    const GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
    GLboolean mask[4];
    GLfloat colour[4];
    glGetBooleanv(GL_COLOR_WRITEMASK, mask);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, colour);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glClearColor(colour[0], colour[1], colour[2], colour[3]);
    glColorMask(mask[0], mask[1], mask[2], mask[3]);
    if (scissor)
      glEnable(GL_SCISSOR_TEST);
    black.EndRender();
    if (m_dvBridge->PrepareGraphics(400.0f, 0.0) &&
        m_dvBridge->PackGraphics(black.Texture(), 0, m_nWidth, m_nHeight, true, 1.0f, 0, false))
    {
      glFinish();
      m_nativeBackBufferCleared = false;
      if (m_eglContext.TrySwapBuffers())
        presented = FlipDVBridgePage(m_dvState, false);
    }
  }
  black.Cleanup();
  m_dvBridge->Presented(presented);
  if (!presented)
  {
    EndDVBridge();
    CLog::Log(LOGWARNING, "DVBridge: startup signal unavailable, using first-frame handoff");
    return false;
  }
  m_dvStartup = true;
  CLog::Log(LOGINFO, "DVBridge: startup signal established before display reset");
  return true;
}

void CWinSystemGbmGLESContext::UpdateDVMenu()
{
  // A title that had to play without the engine has ended: the next one tries it again.
  if (const auto player = CServiceBroker::GetAppComponents().GetComponent<CApplicationPlayer>();
      player && !player->IsPlaying())
  {
    CDVPrivateVulkan::PlaybackIdle();
    DVBRIDGE::TitleOutputIdle();
  }
  if (m_dvStartup)
  {
    const auto player = CServiceBroker::GetAppComponents().GetComponent<CApplicationPlayer>();
    if (((player && !player->IsPlaying()) || m_dvModesetDeadline.IsTimePast()) && EndDVBridge())
      m_dvBridge.reset();
    return;
  }
  const bool enabled = DVBRIDGE::MenuModeEnabled();
  if (m_dvMenu)
  {
    if (!enabled && EndDVBridge())
      m_dvBridge.reset();
    return;
  }
  if (!enabled)
  {
    m_dvMenuFailed = false;
    return;
  }
  if (m_dvMenuFailed || m_dvVideo || m_dvState.Captured() ||
      m_dvModesetDeferred || m_dvRestoreWithModeset || !SupportsNativeDVOutput())
    return;
  const auto& components = CServiceBroker::GetAppComponents();
  const auto player = components.GetComponent<CApplicationPlayer>();
  if (player && player->IsPlaying())
    return;
  if (!BeginDVMenu())
  {
    m_dvMenuFailed = true;
    CLog::Log(LOGWARNING, "DVBridge: menu output unavailable");
  }
}

bool CWinSystemGbmGLESContext::BeginDVMenu()
{
  auto drm = std::dynamic_pointer_cast<CDRMAtomic>(m_DRM);
  if (!drm || m_nWidth != 3840 || m_nHeight != 2160 || GetOutputBitDepth() != 8 ||
      m_renderableType != EGL_OPENGL_ES3_BIT)
    return false;
  m_dvBridge = std::make_unique<CDVBridgeGLES>();
  if (!m_dvBridge->Initialize() || !m_dvState.Capture(*drm))
  {
    m_dvBridge.reset();
    return false;
  }
  m_compositeShader.reset();
  if (!SetGuiCompositing(AVCOL_TRC_SMPTE2084))
  {
    // Nothing was committed yet.
    m_dvState.Restored();
    m_dvBridge.reset();
    return false;
  }
  m_dvMenu = true;
  m_dvMenuModeset = false;
  CLog::Log(LOGINFO, "DVBridge: menu output started (graphics white {} cd/m2)",
            DVBRIDGE::MenuWhiteNits());
  return true;
}

void CWinSystemGbmGLESContext::PresentDVMenu(bool rendered)
{
  // Without a new GUI frame the scanout keeps the last one, metadata included.
  if (!rendered && !m_dvMenuModeset)
  {
    CFrameStats::Enter(CFrameStats::Phase::PRESENT_SLEEP);
    KODI::TIME::Sleep(10ms);
    return;
  }
  const double pts = std::chrono::duration<double>(
                         std::chrono::steady_clock::now().time_since_epoch())
                         .count();
  bool presented = false;
  if (m_guiFbo.IsValid() && m_dvBridge->PrepareGraphics(DVBRIDGE::MenuWhiteNits(), pts) &&
      m_dvBridge->PackGraphics(m_guiFbo.Texture(), 0, m_nWidth, m_nHeight, true,
                                DVBRIDGE::MenuSaturation(), DVBRIDGE::MenuGamma(),
                                DVBRIDGE::MenuWideColour()))
  {
    glFinish();
    if (m_eglContext.TrySwapBuffers())
      presented = FlipDVBridgePage(m_dvState, false);
  }
  m_dvBridge->Presented(presented);
  if (presented)
  {
    m_dvMenuModeset = false;
    return;
  }
  CLog::Log(LOGWARNING, "DVBridge: menu output failed, restoring the normal display");
  m_dvMenuFailed = true;
  if (EndDVBridge())
    m_dvBridge.reset();
}

bool CWinSystemGbmGLESContext::DestroyWindowSystem()
{
  if (!EndDVBridge())
    return false;
  m_dvBridge.reset();
  HoldPresenter("the window system ends");
  m_guiPageShown.reset();
  m_guiPageFramebuffers.reset();
  return CWinSystemGbmEGLContext::DestroyWindowSystem();
}
#endif

bool CWinSystemGbmGLESContext::CreateContext()
{
  const EGLint version = (m_renderableType == EGL_OPENGL_ES3_BIT) ? 3 : 2;

  CEGLAttributesVec contextAttribs;
  contextAttribs.Add({{EGL_CONTEXT_CLIENT_VERSION, version}});

  if (!m_eglContext.CreateContext(contextAttribs))
  {
    CLog::Log(LOGERROR, "EGL context creation failed");
    return false;
  }
  return true;
}

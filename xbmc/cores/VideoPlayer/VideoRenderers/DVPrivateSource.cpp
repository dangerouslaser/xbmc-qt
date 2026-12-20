/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "DVPrivateSource.h"
#include "DVPrivateOverlay.h"
#include "DVPrivateDrain.h"
#include "DVPrivateScanout.h"
#include "DVPrivateVulkan.h"
#include "DVPrivateLayerGeometry.h"
#include "ServiceBroker.h"
#include "windowing/gbm/WinSystemGbm.h"
#include "windowing/gbm/drm/DRMAtomic.h"
#include "windowing/gbm/drm/DRMPlane.h"
#include "cores/VideoPlayer/DVDCodecs/Video/DVPlaybackPolicy.h"
#include "cores/VideoPlayer/Buffers/VideoBuffer.h"
#include "cores/VideoPlayer/DVDCodecs/Video/VAAPI.h"
#include "utils/log.h"
#include <EGL/egl.h>
#include <drm_fourcc.h>
#include <GLES3/gl3.h>
#include <chrono>
#include <cstdlib>
#include <cstring>
extern "C"
{
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
#include <libavutil/hwcontext_vaapi.h>
}

namespace
{
bool EnvIs(const char* name, const char* value)
{
  const char* current = std::getenv(name);
  return current && std::strcmp(current, value) == 0;
}

// CVideoBuffer has no accessor for its pool; a derived class may name the
// protected member, and the pointer to it applies to any video buffer.
struct BufferPool : CVideoBuffer
{
  static const void* Of(const CVideoBuffer& buffer) { return (buffer.*&BufferPool::m_pool).get(); }
};
} // namespace

bool CDVPrivateSource::PoolChanged(const CVideoBuffer* owner, const AVFrame* enhancement) const
{
  const auto* picture = dynamic_cast<const VAAPI::CVaapiRenderPicture*>(owner);
  if (!picture || BufferPool::Of(*picture) != m_poolBuffers ||
      picture->procPic.source != m_poolPostproc)
    return true;
  // A picture without an enhancement layer leaves that layer's pool as it is (held).
  return enhancement && (!m_poolFrames || enhancement->hw_frames_ctx->data != m_poolFrames->data);
}

bool CDVPrivateSource::HoldPool(CVideoBuffer* owner, const AVFrame* enhancement)
{
  const auto* picture = dynamic_cast<const VAAPI::CVaapiRenderPicture*>(owner);
  if (!picture)
    return false;
  if (enhancement && (!m_poolFrames || enhancement->hw_frames_ctx->data != m_poolFrames->data))
  {
    AVBufferRef* frames = av_buffer_ref(enhancement->hw_frames_ctx);
    if (!frames)
      return false;
    av_buffer_unref(&m_poolFrames);
    m_poolFrames = frames;
  }
  // The newest picture stands for its pool: holding the first one instead
  // would keep a decoder surface from the decoder for the whole title.
  owner->Acquire();
  if (m_poolPicture)
    m_poolPicture->Release();
  m_poolPicture = owner;
  m_poolBuffers = BufferPool::Of(*picture);
  m_poolPostproc = picture->procPic.source;
  return true;
}

void CDVPrivateSource::ReleasePool()
{
  if (m_poolPicture)
    m_poolPicture->Release();
  m_poolPicture = nullptr;
  m_poolBuffers = m_poolPostproc = nullptr;
  av_buffer_unref(&m_poolFrames);
}

bool CDVPrivateSource::MasterReference()
{
  if (m_masterReference < 0)
    m_masterReference = CDVPrivateVulkan::MasterReference();
  return m_masterReference != 0;
}

bool CDVPrivateSource::Initialize(void* display, unsigned width, unsigned height)
{
  if (eglGetCurrentContext() == EGL_NO_CONTEXT)
    return false;
  auto* window = dynamic_cast<KODI::WINDOWING::GBM::CWinSystemGbm*>(CServiceBroker::GetWinSystem());
  auto drm = window ? window->GetDrm() : nullptr;
  // The scanout buffers have the size of the canvas the pictures are placed in, the display
  // mode's. The window ends the bridge, and with it this source, before another mode, so
  // buffers of another size mean a start that cannot work.
  if (m_scanout && (m_scanout->Width() != width || m_scanout->Height() != height))
  {
    CLog::Log(LOGERROR, "Private source: the canvas is {}x{} now, the scanout buffers are {}x{}",
              width, height, m_scanout->Width(), m_scanout->Height());
    drm = nullptr;
  }
  if (drm)
  {
    const int fd = drm->GetRenderNodeFileDescriptor() >= 0 ? drm->GetRenderNodeFileDescriptor()
                                                            : drm->GetFileDescriptor();
    // The engine writes the private scanout buffers itself; their slot
    // bookkeeping is Kodi's (dv_scanout_slots.cpp). An engine started again
    // after a failure takes the buffers there are: one may be on screen. A
    // third one where flips are queued (DV_PRIVATE_NONBLOCK=1).
    if (!m_scanout)
    {
      m_scanout = new CDVPrivateScanout;
      if (!m_scanout->Initialize(window->GetGBMDevice().Get(), width, height,
                                 KODI::WINDOWING::GBM::CDRMAtomic::DVNonblock() ? 3 : 2))
      {
        m_scanout->Close();
        delete m_scanout;
        m_scanout = nullptr;
      }
    }
    if (m_scanout)
    {
      m_vulkan = new CDVPrivateVulkan;
      gbm_bo* outputs[CDVPrivateScanout::kMaxBuffers]{};
      for (unsigned slot = 0; slot < m_scanout->Buffers(); ++slot)
        outputs[slot] = m_scanout->Buffer(slot);
      if (m_vulkan->Initialize(display, fd, window->GetGBMDevice().Get(), outputs,
                               m_scanout->Buffers(), MasterReference()))
      {
        m_display = display;
        CLog::Log(LOGINFO, "Private source direct scanout initialized: {} cached {}x{} buffers, Vulkan engine",
                  m_scanout->Buffers(), width, height);
        // Only SDR and HDR10 videos shown as they are can be drawn by the lean pass. The
        // engine's pictures go on this plane as an opaque view (DrmOpaqueFbGetFromBo).
        if (DVBRIDGE::EngineVideo() && m_vulkan->HasOutputImages())
        {
          auto* plane = drm->GetGuiPlane() ? drm->GetGuiPlane() : drm->GetVideoPlane();
          SetOutputImages(window->GetGBMDevice().Get(),
                          plane ? plane->GetModifiersForFormat(DRM_FORMAT_XRGB8888)
                                : std::vector<uint64_t>{});
        }
        return true;
      }
    }
  }
  // No second renderer: the window gives this title back to plain playback.
  m_startFailed = true;
  if (!CloseVulkan())
    m_unsafe = true;
  CDVPrivateVulkan::StartFailed();
  return false;
}

void CDVPrivateSource::SetOutputImages(gbm_device* device, const std::vector<uint64_t>& modifiers)
{
  gbm_bo* images[CDVPrivateScanout::kMaxBuffers]{};
  const unsigned count = m_scanout->Buffers();
  const auto setImages = [&]
  {
    for (unsigned slot = 0; slot < count; ++slot)
      images[slot] = m_scanout->Image(slot);
    return m_vulkan->SetOutputImages(images, count, CDVPrivateScanout::kMaxBuffers);
  };
  // An engine started again after a failure takes the images there are: one may be on screen.
  if (m_scanout->Image(0))
  {
    if (setImages() != 0)
      CLog::Log(LOGWARNING, "Lean pass: the engine did not take the output images again");
    return;
  }
  // GBM's pick first; if the engine does not draw into it, a layout without a compression plane.
  std::vector<uint64_t> uncompressed;
  for (const uint64_t modifier : modifiers)
    if (modifier != DRM_FORMAT_MOD_INVALID &&
        gbm_device_get_format_modifier_plane_count(device, GBM_FORMAT_ARGB8888, modifier) == 1)
      uncompressed.push_back(modifier);
  uint64_t refused = DRM_FORMAT_MOD_INVALID;
  int result = -1;
  const std::vector<uint64_t>* lists[] = {&modifiers, &uncompressed};
  for (const auto* list : lists)
  {
    if (list->empty() || (list == &uncompressed && uncompressed.size() == modifiers.size()) ||
        !m_scanout->InitializeImages(device, *list))
      continue;
    result = setImages();
    const uint64_t modifier = gbm_bo_get_modifier(images[0]);
    if (result == 0)
    {
      CLog::Log(LOGINFO, "Lean pass: {} output images, modifier {:#x}, {} planes", count, modifier,
                gbm_bo_get_plane_count(images[0]));
      return;
    }
    refused = modifier;
    m_scanout->CloseImages();
    if (result != -2)
      break;
  }
  CLog::Log(LOGWARNING, "Lean pass: no output images (modifier {:#x}: {}); every picture takes "
            "the full pass", refused, refused == DRM_FORMAT_MOD_INVALID ? "none allocated"
                                      : result == -2 ? "refused by the engine" : "failed");
}

bool CDVPrivateSource::TakeOverlayRefused()
{
  return m_vulkan && m_vulkan->TakeOverlayRefused();
}

bool CDVPrivateSource::CloseVulkan()
{
  // The engine's imports go before their GBM storage.
  glFinish();
  if (m_vulkan)
  {
    if (!m_vulkan->Close()) return false;
    delete m_vulkan;
    m_vulkan = nullptr;
  }
  m_masterReference = -1;
  // A buffer on screen stays until the display has been handed back (Close()).
  if (m_scanout && m_scanout->CanClose())
  {
    if (!m_scanout->Close()) return false;
    delete m_scanout;
    m_scanout = nullptr;
  }
  return true;
}

bool CDVPrivateSource::DestroyEngine()
{
  // The engine's contract after a failure, and the order at any end: every
  // input stays until all submitted work has drained and the engine is
  // destroyed. False: it did not drain, and nothing is released.
  if (m_vulkan)
  {
    if (!m_vulkan->Close()) return false;
    delete m_vulkan;
    m_vulkan = nullptr;
  }
  m_masterReference = -1;
  for (InFlight& frame : m_inFlight)
  {
    frame.enhancement.reset();
    if (frame.owner) frame.owner->Release();
  }
  m_inFlight.clear();
  ReleaseInputs();
  ReleasePool();
  if (m_scanout) m_scanout->Drained();
  m_shown.valid = m_preparing.valid = false;
  m_ready = false;
  return true;
}

bool CDVPrivateSource::Recover(const char* stage)
{
  if (!DestroyEngine())
  {
    // Fail-stop: its work may still read the decoded surfaces.
    m_unsafe = true;
    CLog::Log(LOGFATAL, "Private source: the Vulkan engine failed ({}) and did not drain; retaining "
              "frame leases, no Dolby Vision picture until it does", stage);
    return false;
  }
  // A failure now and then over a long title is recovered every time; one
  // that comes straight back is not retried for ever.
  if (m_processed - m_recoveryMark > 1000)
    m_recoveries = 0;
  m_recoveryMark = m_processed;
  if (++m_recoveries > 2)
  {
    CLog::Log(LOGERROR, "Private source: the Vulkan engine failed again ({}); drained and destroyed, "
              "not started again for this video", stage);
    m_startFailed = true;
    CDVPrivateVulkan::StartFailed();
  }
  else
    CLog::Log(LOGWARNING, "Private source: the Vulkan engine failed ({}); drained and destroyed, "
              "starting again with the next picture (recovery {})", stage, m_recoveries);
  return true;
}

void CDVPrivateSource::ReleaseInputs()
{
  m_enhancement.reset();
  if (m_owner)
    m_owner->Release();
  m_owner = nullptr;
}

void CDVPrivateSource::SettleFlip()
{
  // A queued flip the display has completed: its buffer is the one on screen.
  if (!m_scanout || !m_scanout->FlipQueued())
    return;
  auto* window = dynamic_cast<KODI::WINDOWING::GBM::CWinSystemGbm*>(CServiceBroker::GetWinSystem());
  const auto drm = window ? std::dynamic_pointer_cast<KODI::WINDOWING::GBM::CDRMAtomic>(window->GetDrm())
                          : nullptr;
  if (!drm || drm->DVFlipDone() >= m_flip)
    m_scanout->Flipped();
}

bool CDVPrivateSource::RetireVulkan(bool wait, size_t keep)
{
  // In submission order; with wait, all of them but the newest `keep`.
  while (m_inFlight.size() > (wait ? keep : 0))
  {
    InFlight& frame = m_inFlight.front();
    const int done = m_vulkan ? m_vulkan->Done(frame.ticket, frame.pts, wait) : CDVPrivateVulkan::DV_VULKAN_FAILED;
    if (done == 0) return true;
    if (done != 1)
    {
      // The surfaces may still be read: their leases stay until the engine
      // has drained (the caller's Recover()).
      CLog::Log(LOGERROR, "Private source Vulkan frame pts={} did not complete", frame.pts);
      return false;
    }
    frame.enhancement.reset();
    if (frame.owner) frame.owner->Release();
    m_inFlight.pop_front();
  }
  return true;
}

int CDVPrivateSource::AcquireFrame(void* display, CVideoBuffer* owner,
                                  const AVFrame* enhancement, int64_t pts,
                                  const dv_source_geometry& geometry,
                                  const void* metadata, size_t size)
{
  if (m_unsafe)
    return -1;
  if (!display || !owner)
    return 0;
  if (enhancement)
  {
    if (enhancement->format != AV_PIX_FMT_VAAPI ||
        !DVPrivateLayerGeometryMatches(metadata, size, geometry.width, geometry.height,
                                       enhancement->width, enhancement->height) ||
        !enhancement->hw_frames_ctx || enhancement->pts != pts)
      return 0;
    auto* frames = reinterpret_cast<AVHWFramesContext*>(enhancement->hw_frames_ctx->data);
    auto* va = reinterpret_cast<AVVAAPIDeviceContext*>(frames->device_ctx->hwctx);
    if (frames->sw_format != AV_PIX_FMT_P010 || va->display != display)
      return 0;
  }
  if (!m_vulkan)
  {
    // A title whose engine did not start, or kept failing, plays without it
    // (CDVPrivateVulkan::StartFailed); a later title starts it again.
    if (m_startFailed && !CDVPrivateVulkan::Usable())
      return -1;
    m_startFailed = false;
    if (!Initialize(display, geometry.canvas_width, geometry.canvas_height))
      return -1;
  }
  if (m_display != display || !m_scanout || m_scanout->Width() != geometry.canvas_width ||
      m_scanout->Height() != geometry.canvas_height)
    return -1;
  // Surfaces from another allocation may have the ids of the ones the engine
  // imported: the frames reading the old ones finish, and the engine forgets
  // its imports, before it sees a new one. With nothing held it has none.
  if (m_poolPicture && PoolChanged(owner, enhancement))
  {
    CLog::Log(LOGINFO, "Private source: decoded surfaces come from a new pool; engine reset (pts={})", pts);
    Reset();
    // A reset that failed left no engine (destroyed to start again) or no way on.
    if (m_unsafe || !m_vulkan)
      return -1;
  }
  if (!HoldPool(owner, enhancement))
    return -1;
  if (enhancement)
  {
    auto* copy = av_frame_clone(enhancement);
    if (!copy)
      return -1;
    m_enhancement = {copy, [](AVFrame* frame) { av_frame_free(&frame); }};
  }
  owner->Acquire();
  m_owner = owner;
  return 1;
}

int CDVPrivateSource::Prepare(void* display, unsigned surface, CVideoBuffer* owner,
                              const AVFrame* enhancement, const void* metadata,
                              size_t size, int64_t pts, const dv_source_geometry& geometry, const dv_source_input& input,
                              const DVPrivateOverlay* overlay, uint64_t sequence, bool mayHold)
{
  // A picture prepared and never presented gives its slot back, as a refused commit does:
  // left ready, it would keep every later picture from a slot.
  if (m_ready)
  {
    if (++m_unpresented <= 3 || m_unpresented % 600 == 0)
      CLog::Log(LOGWARNING, "Private source: pts={} was prepared and not presented ({} so far)",
                m_preparedPts, m_unpresented);
    Presented(false, false);
  }
  if (m_unsafe) return -1;
  SettleFlip();
  // Done Vulkan frames give their surfaces back; at most two stay in flight.
  // With queued flips the newest one is the picture on its way to the screen,
  // still being rendered while this one is prepared: only the one before it is
  // waited for.
  const size_t keep = m_scanout && m_scanout->Buffers() > 2 ? 1 : 0;
  if (m_vulkan && (!RetireVulkan(false) || (m_inFlight.size() >= 2 && !RetireVulkan(true, keep))))
  {
    Recover("frame completion");
    return -1;
  }
  // The same queued picture again, with nothing changed that it is made of:
  // the buffer on screen is that picture already. Nothing is rendered and
  // nothing committed (a pause, or a 24p film on a 60 Hz mode, would otherwise
  // run the whole pipeline every refresh).
  static const bool skipRepeats = !EnvIs("DV_PRIVATE_SKIP_REPEATS", "0");
  if (m_vulkan)
    m_vulkan->SetView(m_view);
  if (skipRepeats && mayHold && sequence && m_vulkan && m_scanout && m_shown.valid &&
      m_shown.sequence == sequence && m_shown.owner == owner && display == m_display &&
      m_shown.slot == m_scanout->Front() && !m_scanout->NextRefresh() &&
      m_vulkan->Repeats(surface,
                        enhancement ? static_cast<unsigned>(reinterpret_cast<uintptr_t>(enhancement->data[3]))
                                    : UINT32_MAX,
                        metadata, size, pts, geometry, input, false, overlay))
  {
    // Shown is committed: a wait for this picture's commit (the first one of
    // a start, the last one at the end) is over.
    if (CDVPrivateDrain::Enabled())
      CDVPrivateDrain::Get().Commit(CDVPrivateDrain::Get().Ticket(owner, pts));
    if (++m_held <= 3 || m_held % 600 == 0)
      CLog::Log(LOGINFO, "Private source frame held: pts={} held={} (already on screen)", pts, m_held);
    return 2;
  }
  const bool trace = (m_transitionFrames && EnvIs("DV_PRIVATE_TRANSITION_TIMING", "1")) ||
                     (m_processed < 480 && EnvIs("DV_PRIVATE_FRAME_TIMING", "1"));
  const auto entered = std::chrono::steady_clock::now();
  const int acquired = AcquireFrame(display, owner, enhancement, pts, geometry, metadata, size);
  if (acquired != 1) return acquired;
  if (overlay && !overlay->texture && overlay->dmabufFd < 0)
  {
    ReleaseInputs();
    return -1;
  }
  const auto started = std::chrono::steady_clock::now();
  if (!m_scanout->Begin(m_serial + 1, pts))
  {
    const dv_scanout_slots& slots = m_scanout->Slots();
    if (++m_noSlot <= 3 || m_noSlot % 600 == 0)
      CLog::Log(LOGERROR, "Private source: no scanout slot for pts={} ({} so far): writing={} "
                "ready={} queued={} current={} quarantined={}",
                pts, m_noSlot, slots.writing, slots.ready, slots.queued, slots.current,
                slots.quarantined);
    ReleaseInputs();
    return -1;
  }
  ++m_serial;
  const unsigned packet = m_scanout->Packet();
  const bool refresh = m_scanout->Refresh();
  const unsigned elSurface = enhancement ? static_cast<unsigned>(reinterpret_cast<uintptr_t>(enhancement->data[3])) : UINT32_MAX;
  // Whatever comes of it, the engine's last frame is no longer the one on screen.
  m_shown.valid = m_preparing.valid = false;
  // The engine waits for the decoder's and the GUI's implicit fences on the GPU.
  m_vulkan->SetView(m_view);
  const int result = m_vulkan->Render(m_scanout->Slot(), surface, elSurface, metadata, size, pts,
                                      geometry, input, packet, refresh, overlay);
  const auto renderDone = trace ? std::chrono::steady_clock::now() : started;
  if (m_serial <= 12)
    CLog::Log(LOGINFO, "Private source consume: pts={} status={}", pts, result);
  if (result == CDVPrivateVulkan::DV_VULKAN_FAILED)
  {
    // Drained, the write into the slot is over (Recover() tells the slots);
    // not drained, nobody knows what is in it.
    if (!Recover("submission"))
      m_scanout->Written(DV_SCANOUT_UNCERTAIN);
    return -1;
  }
  if (result == 0 && m_vulkan->Async())
  {
    // Written means submitted: the commit waits for the buffer's fence.
    m_inFlight.push_back({m_vulkan->Ticket(), pts, m_owner, std::move(m_enhancement)});
    m_enhancement.reset();
    m_owner = nullptr;
  }
  else
    ReleaseInputs();
  if (!m_scanout->Written(result == 0 ? DV_SCANOUT_ACCEPTED : DV_SCANOUT_REJECTED,
                          result == 0 && m_vulkan->DrewImage()))
  {
    m_unsafe = true;
    return -1;
  }
  // A picture the engine does not take is not shown (the last one stays). Now and then that
  // passes unseen, and so does a FEL picture shown without its enhancement layer until the
  // next key frame (a pairing resync); a run over 3 s of the video would leave a still
  // picture for the rest of the title, which then plays as the base layer.
  static constexpr unsigned kRefusedLimit = 24;
  static constexpr int64_t kRefusedSpan = 3000000;
  if (result == 0)
    m_refused = 0;
  else if (result == -2)
  {
    if (!m_refused++)
      m_refusedFrom = pts;
    if (m_refused >= kRefusedLimit && std::llabs(pts - m_refusedFrom) >= kRefusedSpan)
    {
      CDVPrivateVulkan::TitleRefused(m_refused);
      m_refused = 0;
    }
  }
  if (result == -2 && !overlay)
    return 0;
  if (result != 0)
  {
    CLog::Log(LOGERROR, "Private source renderer rejected frame pts={} status={}", pts, result);
    return -1;
  }
  const double elapsed = std::chrono::duration<double, std::milli>(
      std::chrono::steady_clock::now() - started).count();
  const double processing = elapsed +
      std::chrono::duration<double, std::milli>(started - entered).count();
  m_processingMs += processing;
  ++m_processed;
  m_preparedPts = pts;
  m_drainTicket = CDVPrivateDrain::Enabled() ? CDVPrivateDrain::Get().Ticket(owner, pts) : 0;
  m_ready = true;
  m_preparing = {true, sequence, owner, static_cast<int>(m_scanout->Slot())};
  if (trace)
  {
    const auto ms = [](auto end, auto begin) { return std::chrono::duration<double, std::milli>(end - begin).count(); };
    CLog::Log(LOGINFO, "Private source transition: pts={} overlay={} setup_ms={} render_call_ms={} processing_ms={} remaining={} entered_ns={}",
        pts, overlay != nullptr, ms(started, entered), ms(renderDone, started), processing,
        m_transitionFrames,
        std::chrono::duration_cast<std::chrono::nanoseconds>(entered.time_since_epoch()).count());
  }
  if (m_transitionFrames) --m_transitionFrames;
  if (m_processed == 1 || m_processed % 120 == 0)
    CLog::Log(LOGINFO, "Private source frame: serial={} pts={} prepared=true processing_ms={} mean_ms={} submit_ms={}",
              m_serial, pts, processing, m_processingMs / m_processed, elapsed);
  return 1;
}

void CDVPrivateSource::Presented(bool success, bool queued)
{
  if (m_ready && EnvIs("DV_PRIVATE_ENDPOINT_TRACE", "1"))
    CLog::Log(LOGINFO, "Private endpoint display commit: pts={} success={} queued={} direct=true",
              m_preparedPts, success, queued);
  // The window waited for a queued flip before this commit.
  SettleFlip();
  if (m_scanout && m_ready &&
      !(success && queued ? m_scanout->Queued() : m_scanout->Presented(success)))
    m_unsafe = true;
  if (m_ready && success && queued)
  {
    auto* window = dynamic_cast<KODI::WINDOWING::GBM::CWinSystemGbm*>(CServiceBroker::GetWinSystem());
    const auto drm = window ? std::dynamic_pointer_cast<KODI::WINDOWING::GBM::CDRMAtomic>(window->GetDrm())
                            : nullptr;
    m_flip = drm ? drm->DVFlipQueued() : 0;
  }
  if (m_ready && success)
  {
    if (!m_unsafe)
      CDVPrivateDrain::Get().Commit(m_drainTicket);
    ++m_presented;
    m_shown = m_preparing;
  }
  m_preparing.valid = false;
  m_ready = false;
}

void CDVPrivateSource::Reset()
{
  if (m_unsafe) return;
  SettleFlip();
  ReleaseInputs();
  if (m_scanout && !m_scanout->ResetStream()) m_unsafe = true;
  if (m_vulkan)
  {
    // A reset is not a recovery: an engine that cannot complete its frames
    // or its reset is drained and destroyed.
    const bool retired = RetireVulkan(true);
    if (retired) m_vulkan->Reset();
    if (!retired || m_vulkan->Failed()) Recover("reset");
  }
  // The pools stay until no frame can read their surfaces any more.
  if (!m_unsafe) ReleasePool();
  m_shown.valid = m_preparing.valid = false;
  m_ready = false;
  m_transitionFrames = 3;
}

bool CDVPrivateSource::Close()
{
  glFinish();
  // Frames in flight are waited for (their error flags logged); whether or
  // not that worked, the drain decides if anything may still be read.
  if (m_vulkan) RetireVulkan(true);
  if (!DestroyEngine()) return false;
  m_unsafe = false;
  if (m_scanout && !m_scanout->CanClose()) return false;
  if (m_scanout)
  {
    if (!m_scanout->Close()) return false;
    delete m_scanout;
    m_scanout = nullptr;
  }
  CLog::Log(LOGINFO, "Private source renderer closed: processed={} submissions={} presented={} held={}",
            m_processed, m_serial, m_presented, m_held);
  return true;
}

gbm_bo* CDVPrivateSource::ScanoutBuffer() const
{ return m_ready && m_scanout ? m_scanout->ReadyBuffer() : nullptr; }

bool CDVPrivateSource::DisplayReplaced()
{
  if (!m_scanout) return true;
  SettleFlip();
  // After a failure that did not drain: by now it may have. Not on every
  // page of a menu: a drain that still fails takes its whole timeout.
  const auto now = std::chrono::steady_clock::now();
  if (m_unsafe && now - m_unsafeChecked >= std::chrono::seconds(10))
  {
    m_unsafeChecked = now;
    if (DestroyEngine()) m_unsafe = false;
  }
  if (!m_scanout->Replaced()) return false;
  m_shown.valid = m_preparing.valid = false;
  m_ready = false;
  return true;
}

/*
 *  Copyright (C) 2005-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "DRMAtomic.h"

#include "ServiceBroker.h"
#include "application/ApplicationComponents.h"
#include "application/ApplicationPlayer.h"
#include "guilib/GUIComponent.h"
#include "guilib/GUIWindowManager.h"
#include "settings/Settings.h"
#include "utils/FrameStats.h"
#include "utils/log.h"
#include "DVBridgeKernelLogReader.h"
#include "jobs/JobManager.h"
#include "utils/DVBridgeEdid.h"

#include <chrono>
#include <atomic>
#include <algorithm>
#include <errno.h>
#include <string.h>
#include <thread>
#include <tuple>
#include <time.h>

#include <drm_fourcc.h>
#include <drm_mode.h>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <fcntl.h>
#include <linux/sync_file.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

using namespace KODI::WINDOWING::GBM;

namespace
{
uint64_t DVNowMs()
{
  return std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now().time_since_epoch()).count();
}

void CollectDVKernelLog()
{
  // Never perform kernel IO on Kodi's render thread, nor queue unbounded jobs.
  static std::atomic<bool> pending{false};
  auto jobs = CServiceBroker::GetJobManager();
  if (!jobs || pending.exchange(true))
    return;
  jobs->Submit([] {
    static DVBRIDGE::KernelLogReader reader;
    // Up to three 50-ms batches, one pending job, one shared output budget.
    // Preserve an explicit incomplete marker if even this bounded scan truncates.
    for (unsigned pass = 0; pass < 3 && reader.Collect(); ++pass)
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    pending.store(false);
  });
}

//! The time of the vertical blank an out-fence's flip was shown at; 0: not signalled.
uint64_t FlipTimestamp(int fence)
{
  sync_fence_info flip{};
  sync_file_info info{};
  info.num_fences = 1;
  info.sync_fence_info = reinterpret_cast<uint64_t>(&flip);
  return ioctl(fence, SYNC_IOC_FILE_INFO, &info) == 0 && info.num_fences == 1 ? flip.timestamp_ns
                                                                                : 0;
}
}

void CDRMAtomic::ReportDVFailure(const char* stage, int error)
{
  if (!DVBRIDGE::DiagnosticsEnabled() || !m_dvFailures.Record(DVNowMs(), stage, error))
    return;
  CLog::Log(LOGERROR,
      "DVBridge output: stage={} errno={} failures={} retry_ms={} connector={} crtc={} mode={}x{} clock_khz={}",
      stage, error, m_dvFailures.Count(), m_dvRetry.Delay(),
      m_connector ? m_connector->GetId() : 0, m_crtc ? m_crtc->GetId() : 0,
      m_mode ? m_mode->hdisplay : 0, m_mode ? m_mode->vdisplay : 0,
      m_mode ? m_mode->clock : 0);
  // One bounded snapshot per connection identity. Never dump each frame's
  // framebuffer or synchronization objects; they obscure the actual rejection.
  const auto blobId = m_dvLinkKnown ? m_dvLinkBlob :
      (m_connector ? m_connector->GetPropertyValue("EDID").value_or(0) : 0);
  const auto connectorId = m_connector ? m_connector->GetId() : 0;
  if (!m_dvSnapshot || m_dvSnapshotBlob != blobId || m_dvSnapshotConnector != connectorId)
  {
    m_dvSnapshot = true;
    m_dvSnapshotBlob = blobId;
    m_dvSnapshotConnector = connectorId;
    std::vector<uint8_t> edid;
    if (auto* blob = drmModeGetPropertyBlob(m_fd, blobId))
    {
      if (blob->length <= 32768 && blob->data)
        edid.assign(static_cast<uint8_t*>(blob->data),
                    static_cast<uint8_t*>(blob->data) + blob->length);
      drmModeFreePropertyBlob(blob);
    }
    const auto caps = dvbridge_parse_edid(edid.data(), edid.size());
    CLog::Log(LOGINFO, "DVBridge sink: edid_bytes={} status={} version={} legacy_vsif={} 2160p60={}",
        edid.size(), dvbridge_edid_reason(caps.status), caps.version,
        caps.legacy_vsif, caps.supports_2160p60);
    constexpr char digits[] = "0123456789abcdef";
    std::string hex;
    for (size_t i = 0; i < std::min<size_t>(edid.size(), 1024); ++i)
    {
      hex += digits[edid[i] >> 4];
      hex += digits[edid[i] & 15];
    }
    CLog::Log(LOGINFO, "DVBridge sink EDID (first 1024 bytes max): {}", hex);
    if (m_req)
      m_req->LogDVProperties();
  }
  CollectDVKernelLog();
}

void CDRMAtomic::RefreshDVLink()
{
  if (!m_connector)
    return;
  // Current is a cached DRM query, not a blocking forced EDID probe. It is
  // used only during failed output, at most once per second.
  auto* current = drmModeGetConnectorCurrent(m_fd, m_connector->GetId());
  if (!current)
    return;
  const auto property = m_connector->GetPropertyId("EDID");
  uint32_t blob = 0;
  for (int i = 0; i < current->count_props; ++i)
    if (current->props[i] == property)
      blob = current->prop_values[i];
  if (m_dvLinkKnown && (m_dvLinkConnector != current->connector_id ||
      m_dvLinkBlob != blob || m_dvLinkStatus != current->connection))
    m_dvRetry.Reset();
  m_dvLinkKnown = true;
  m_dvLinkConnector = current->connector_id;
  m_dvLinkBlob = blob;
  m_dvLinkStatus = current->connection;
  drmModeFreeConnector(current);
}

bool CDRMAtomic::DVRetryReady()
{
  if (!m_dvRetry.Count())
    return true;
  const auto now = DVNowMs();
  if (m_dvRetry.PollDue(now))
    RefreshDVLink();
  return m_dvRetry.Ready(now);
}

bool CDRMAtomic::DrmAtomicCommit(int fb_id, int flags, bool rendered, bool videoLayer, bool strict)
{
  CFrameStats::CScope stats(CFrameStats::Phase::PRESENT_COMMIT);
  CDRMCrtc* oldCrtc = m_old_crtc;
  const auto reject = [&](const char* stage, int error) {
    if (strict)
    {
      m_dvRetry.Failed(DVNowMs(), error);
      ReportDVFailure(stage, error);
    }
    m_old_crtc = oldCrtc;
    FinishRequest(false);
    return false;
  };
  // Declared at function scope so the blob outlives drmModeAtomicCommit.
  // DRM requires the blob to remain alive for the duration of the commit;
  // destroying it before the commit returns leaves the atomic request
  // referencing an invalid id and the kernel rejects with EINVAL.
  CDRMPropertyBlob modeBlob;

  if (m_old_crtc != nullptr)
  {
    if (m_old_crtc->GetId() != m_crtc->GetId())
    {
      AddProperty(m_old_crtc, "ACTIVE", 0);
      AddProperty(m_old_crtc, "MODE_ID", 0);
      flags |= DRM_MODE_ATOMIC_ALLOW_MODESET;
    }

    for (const auto& plane : m_planes)
    {
      if (m_gui_plane != nullptr && m_gui_plane->GetId() == plane->GetId())
        continue;
      if (m_video_plane != nullptr && m_video_plane->GetId() == plane->GetId())
        continue;

      uint64_t planeid = plane->GetPropertyValue("CRTC_ID").value_or(0);
      if (planeid == m_crtc->GetId() || planeid == m_old_crtc->GetId())
      {
        AddProperty(plane.get(), "CRTC_ID", 0);
        AddProperty(plane.get(), "FB_ID", 0);
      }

      // below disables the planes which are not in our crtcs, in other words
      // crts attached to other connectors (ie: 2nd monitor), amdgpu requires at least
      // one primary plane to enable crtcs, if we disable rest of the planes in amdgpu
      // atomic commit will fail
      if (!(HasQuirk(QUIRK_NEEDSPRIMARY)))
      {
        AddProperty(plane.get(), "CRTC_ID", 0);
        AddProperty(plane.get(), "FB_ID", 0);
      }
    }
    m_old_crtc = nullptr;
  }

  if (flags & DRM_MODE_ATOMIC_ALLOW_MODESET)
  {
    if (!AddProperty(m_connector, "CRTC_ID", m_crtc->GetCrtcId()))
      return reject("connector-crtc", EINVAL);

    modeBlob = CDRMPropertyBlob(m_fd, m_mode, sizeof(*m_mode));
    if (!modeBlob.IsValid())
      return reject("mode-blob", 0);

    if (!AddProperty(m_crtc, "MODE_ID", modeBlob.Get()))
      return reject("mode-property", EINVAL);
    if (DVBRIDGE::DiagnosticsEnabled())
      m_req->signalMode = *m_mode;

    if (!AddProperty(m_crtc, "ACTIVE", m_active ? 1 : 0))
      return reject("active-property", EINVAL);

    // yblod-36: FreeSync (the driver switches the VRR modes without a modeset)
    if (m_vrrCapable)
      AddProperty(m_crtc, "VRR_ENABLED", UseVrr() ? 1 : 0);
  }

  // In Direct-To-Plane (dual plane) mode m_gui_plane is the output
  // (gui overlay on top of m_video_plane). In single-plane flip-flop mode
  // FindVideoPlane has made m_video_plane the output and nulled m_gui_plane.
  // Pick whichever is live.
  CDRMPlane* outputPlane = m_gui_plane ? m_gui_plane : m_video_plane;

  if (rendered)
  {
    AddProperty(outputPlane, "FB_ID", fb_id);
    AddProperty(outputPlane, "CRTC_ID", m_crtc->GetCrtcId());
    AddProperty(outputPlane, "SRC_X", 0);
    AddProperty(outputPlane, "SRC_Y", 0);
    AddProperty(outputPlane, "SRC_W", m_width << 16);
    AddProperty(outputPlane, "SRC_H", m_height << 16);
    AddProperty(outputPlane, "CRTC_X", 0);
    AddProperty(outputPlane, "CRTC_Y", 0);
    AddProperty(outputPlane, "CRTC_W", m_mode->hdisplay);
    AddProperty(outputPlane, "CRTC_H", m_mode->vdisplay);

    if (m_inFenceFd != -1)
    {
      AddProperty(m_crtc, "OUT_FENCE_PTR", reinterpret_cast<uint64_t>(&m_outFenceFd));
      AddProperty(outputPlane, "IN_FENCE_FD", m_inFenceFd);
    }
    else
    {
      if (m_pageInFenceFd != -1)
        AddProperty(outputPlane, "IN_FENCE_FD", m_pageInFenceFd);
      if (m_pageCommit)
        AddProperty(m_crtc, "OUT_FENCE_PTR", reinterpret_cast<uint64_t>(&m_pageOutFenceFd));
    }
    // A queued flip is known to have completed by its out-fence. The buffer's own fence is
    // the engine's implicit one, which the kernel waits for as in a blocking commit.
    if (m_dvQueue)
    {
      m_dvOutFence = -1;
      AddProperty(m_crtc, "OUT_FENCE_PTR", reinterpret_cast<uint64_t>(&m_dvOutFence));
    }
  }
  //! @todo Reaching out to the window manager and application player
  //! singletons from inside the DRM layer is a layering violation. The
  //! "should the GUI plane be attached this frame" decision is GUI/player
  //! policy and should be computed at the WinSystem caller and passed in
  //! as a parameter on FlipPage. Until that refactor lands, do the lookups
  //! in place to match the surrounding master code pattern.
  else if (m_gui_plane && m_video_plane &&
           !CServiceBroker::GetGUI()->GetWindowManager().HasVisibleControls() &&
           !CServiceBroker::GetAppComponents()
                .GetComponent<CApplicationPlayer>()
                ->HasVisibleOverlay() &&
           !HasQuirk(QUIRK_NEEDSPRIMARY))
  {
    AddProperty(m_gui_plane, "FB_ID", 0);
    AddProperty(m_gui_plane, "CRTC_ID", 0);
  }

  if (CServiceBroker::GetLogging().CanLogComponent(LOGWINDOWING))
    m_req->LogAtomicRequest();

  if (strict && m_propertyFailure)
  {
    return reject("properties", EINVAL);
  }

  // A strict commit treats a refused test and a refused commit alike (the request is
  // dropped, the retry delay starts), and a refused commit changes nothing on the display
  // either: with DVNonblock() the test, a second validation of every picture, is left out.
  auto ret = strict && DVNonblock()
                 ? 0
                 : drmModeAtomicCommit(m_fd, m_req->Get(), flags | DRM_MODE_ATOMIC_TEST_ONLY, nullptr);
  if (ret < 0)
  {
    const int testError = errno;
    if (strict)
    {
      return reject("atomic-test", testError);
    }
    CLog::LogF(LOGERROR,
               "test commit failed: ({}) - falling back to last successful atomic "
               "request",
               strerror(testError));
    if (DVBRIDGE::DiagnosticsEnabled() && m_dvFailures.Record(DVNowMs(), "native-atomic-test", testError))
      CollectDVKernelLog();

    auto oldRequest = m_atomicRequestQueue.front().get();
    CDRMAtomicRequest::LogAtomicDiff(m_req, oldRequest);
    m_req = oldRequest;

    // update the old atomic request with the new fb id to avoid tearing
    if (rendered)
      AddProperty(outputPlane, "FB_ID", fb_id);
  }

  ret = drmModeAtomicCommit(m_fd, m_req->Get(), flags, nullptr);
  if (ret < 0 && m_dvQueue && errno == EBUSY)
  {
    // The flip before this one has not completed after all. The same request without
    // NONBLOCK waits for it in the kernel: this picture is shown on return, not queued.
    ++m_dvFlips.busy;
    m_dvQueue = false;
    flags &= ~DRM_MODE_ATOMIC_NONBLOCK;
    ret = drmModeAtomicCommit(m_fd, m_req->Get(), flags, nullptr);
    if (m_dvOutFence >= 0)
      close(m_dvOutFence);
    m_dvOutFence = -1;
  }
  if (ret < 0)
  {
    const int error = errno;
    if (!strict)
      CLog::LogF(LOGERROR, "atomic commit failed: {}", strerror(errno));
    if (!strict && DVBRIDGE::DiagnosticsEnabled() &&
        m_dvFailures.Record(DVNowMs(), "native-atomic-commit", error))
      CollectDVKernelLog();
    return reject("atomic-commit", error);
  }
  // Only a commit that changes the mode or turns the output on or off moves the mark, not every
  // one allowed to (a Dolby Vision picture after a regular page is).
  const drmModeModeInfo mode = m_mode ? *m_mode : drmModeModeInfo{};
  const auto timing = [](const drmModeModeInfo& m)
  {
    return std::tie(m.clock, m.hdisplay, m.hsync_start, m.hsync_end, m.htotal, m.vdisplay,
                    m.vsync_start, m.vsync_end, m.vtotal, m.flags);
  };
  if ((flags & DRM_MODE_ATOMIC_ALLOW_MODESET) &&
      (m_crtc->GetCrtcId() != m_markCrtc || m_active != m_markActive ||
       timing(mode) != timing(m_markMode)))
  {
    m_markCrtc = m_crtc->GetCrtcId();
    m_markActive = m_active;
    m_markMode = mode;
    m_modesetNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
                      std::chrono::steady_clock::now().time_since_epoch())
                      .count();
  }
  ReportCommit(!(flags & DRM_MODE_ATOMIC_NONBLOCK),
               m_dvQueue ? m_dvOutFence : (m_inFenceFd != -1 ? m_outFenceFd : -1));
  if (strict)
  {
    if (DVBRIDGE::DiagnosticsEnabled() && m_dvFailures.Recovered(DVNowMs()))
      CLog::Log(LOGINFO, "DVBridge output recovered: failures={} recoveries={}",
          m_dvFailures.Count(), m_dvFailures.Recoveries());
    m_dvRetry.Reset();
  }
  FinishRequest(true);
  return true;
}

void CDRMAtomic::FinishRequest(bool accepted)
{
  if (accepted)
  {
    // Sync the property cache with values the kernel accepted.
    // This must happen after a successful commit so that
    // GetPropertyValue() returns current state (e.g. CRTC_ID=0
    // after Disable()). Without this, stale cached values cause
    // incorrect plane cleanup on subsequent video playback.
    m_req->CacheProperties();
    if (m_req->signalMode)
      m_committedMode = *m_req->signalMode;
    if (m_signalDirty && DVBRIDGE::DiagnosticsEnabled())
      ReportSignalState();

    if (m_atomicRequestQueue.size() > 1)
      m_atomicRequestQueue.pop_front();
  }
  else if (!m_atomicRequestQueue.empty())
    m_atomicRequestQueue.pop_back();

  if (m_inFenceFd != -1)
  {
    close(m_inFenceFd);
    m_inFenceFd = -1;
  }
  if (m_pageInFenceFd != -1)
  {
    close(m_pageInFenceFd);
    m_pageInFenceFd = -1;
  }

  m_atomicRequestQueue.emplace_back(std::make_unique<CDRMAtomicRequest>());
  m_req = m_atomicRequestQueue.back().get();
  m_propertyFailure = false;
  m_signalDirty = false;
}

void CDRMAtomic::WaitVBlank()
{
  CFrameStats::CScope stats(CFrameStats::Phase::PRESENT_WAIT);
  // The time of the last vertical blank plus one refresh period, then the count as the
  // check: the timer and the display do not run from the same clock.
  uint64_t sequence = 0, ns = 0;
  const double refresh = m_mode && m_mode->htotal && m_mode->vtotal
                             ? m_mode->clock * 1000.0 / m_mode->htotal / m_mode->vtotal : 0.0;
  if (!m_crtc || refresh < 1.0 ||
      drmCrtcGetSequence(m_fd, m_crtc->GetCrtcId(), &sequence, &ns) != 0 || !ns)
  {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    return;
  }
  const uint64_t due = ns + static_cast<uint64_t>(1e9 / refresh) + 200000;
  const timespec target{static_cast<time_t>(due / 1000000000), static_cast<long>(due % 1000000000)};
  while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &target, nullptr) == EINTR)
    ;
  for (int attempt = 0; attempt < 8; ++attempt)
  {
    uint64_t now = 0;
    if (drmCrtcGetSequence(m_fd, m_crtc->GetCrtcId(), &now, &ns) != 0 || now != sequence)
      break;
    std::this_thread::sleep_for(std::chrono::microseconds(250));
  }
}

bool CDRMAtomic::DVNonblock()
{
  static const bool enabled = [] {
    const char* value = std::getenv("DV_PRIVATE_NONBLOCK");
    return value && strcmp(value, "1") == 0;
  }();
  return enabled;
}

void CDRMAtomic::DVFlipCompleted()
{
  // The out-fence carries the time of the vertical blank the flip completed at: the number
  // of refreshes since the flip before it says whether every refresh got its new picture.
  const uint64_t flipNs = FlipTimestamp(m_dvFlipFence);
  const bool timed = flipNs != 0;
  close(m_dvFlipFence);
  m_dvFlipFence = -1;
  m_dvFlipDone = m_dvFlips.queued;
  const double refresh = m_mode && m_mode->htotal && m_mode->vtotal
                             ? m_mode->clock * 1000.0 / m_mode->htotal / m_mode->vtotal : 0.0;
  if (timed && refresh >= 1.0)
  {
    const double waited = (static_cast<double>(flipNs) - static_cast<double>(m_dvFlipQueued)) / 1e6;
    const long gap = m_dvFlipTime
                         ? std::lround(static_cast<double>(flipNs - m_dvFlipTime) * refresh / 1e9)
                         : 1;
    m_dvFlips.waitMs += waited;
    m_dvFlips.waitMaxMs = std::max(m_dvFlips.waitMaxMs, waited);
    ++(gap <= 1 ? m_dvFlips.onTime : m_dvFlips.late);
    static const bool trace = [] {
      const char* value = std::getenv("DV_PRIVATE_FLIP_TRACE");
      return value && strcmp(value, "1") == 0;
    }();
    if (trace)
      CLog::Log(LOGINFO, "DV flip: fb={} vblank_ns={} refreshes_since_last={} queued_to_vblank_ms={:.2f}",
                m_dvFlipFb, flipNs, gap, waited);
    m_dvFlipTime = flipNs;
  }
  if (m_dvFlips.queued % 600 == 0)
  {
    CLog::Log(LOGINFO, "DV flips queued={}: on_time={} late={} blocking={} busy={} timeouts={} "
              "queued_to_vblank_ms mean={:.2f} max={:.2f}", m_dvFlips.queued, m_dvFlips.onTime,
              m_dvFlips.late, m_dvFlips.blocking, m_dvFlips.busy, m_dvFlips.timeouts,
              m_dvFlips.waitMs / 600.0, m_dvFlips.waitMaxMs);
    m_dvFlips.waitMs = m_dvFlips.waitMaxMs = 0.0;
  }
}

bool CDRMAtomic::WaitDVFlip(int timeoutMs)
{
  if (m_dvFlipFence < 0)
    return true;
  std::optional<CFrameStats::CScope> stats;
  if (timeoutMs > 0)
    stats.emplace(CFrameStats::Phase::PRESENT_WAIT);
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
  for (;;)
  {
    pollfd fence{m_dvFlipFence, POLLIN, 0};
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
        deadline - std::chrono::steady_clock::now()).count();
    const int result = poll(&fence, 1, static_cast<int>(std::max<long long>(left, 0)));
    if (result == 0)
    {
      if (timeoutMs > 0)
        ++m_dvFlips.timeouts;
      return false;
    }
    if (result > 0 || errno != EINTR)
    {
      // Signalled; a fence that cannot be waited for is not waited for again.
      if (result < 0)
        CLog::Log(LOGERROR, "DV flip: cannot wait for the out-fence: {}", strerror(errno));
      DVFlipCompleted();
      return true;
    }
  }
}

bool CDRMAtomic::DVFlipPending()
{
  return !WaitDVFlip(0);
}

void CDRMAtomic::WaitDVRefresh()
{
  if (m_dvFlipFence >= 0)
    WaitDVFlip();
  else
    WaitVBlank();
}

bool CDRMAtomic::FlipPageTransactional(struct gbm_bo* bo, bool restore, bool* queued)
{
  Claim();
  if (queued)
    *queued = false;
  // Restoration must always be attempted, including after rejected DV output.
  if (!restore && !DVRetryReady())
  {
    FinishRequest(false);
    return false;
  }
  if (!bo)
  {
    m_dvRetry.Failed(DVNowMs(), EINVAL);
    ReportDVFailure("missing-buffer", EINVAL);
    FinishRequest(false);
    return false;
  }
  const uint32_t fb = DrmOpaqueFbGetFromBo(bo);
  if (!fb)
  {
    m_dvRetry.Failed(DVNowMs(), 0);
    ReportDVFailure("framebuffer-import", 0);
    FinishRequest(false);
    return false;
  }
  // A stable DV scanout keeps the mode it was accepted with: commit only the
  // new framebuffer and the unchanged transport properties. Entering DV, a
  // pending modeset, a restore and the frame after a rejected commit still
  // validate the full state. (Allowing a modeset on every frame made amdgpu
  // DCN 1.0 latch each flip a refresh late: half the frame rate on screen.)
  const bool stable = m_dvScanoutStable && !restore && !m_need_modeset;
  int flags = stable ? 0 : DRM_MODE_ATOMIC_ALLOW_MODESET;
  if (m_dvFlipFence >= 0)
  {
    // One flip at a time. The caller has waited for the queued one where a picture follows
    // it; anything else (a mode or signal change, a restore, the menu) waits here and then
    // commits as it always did. Still queued after that: this commit is not attempted.
    // A restore is attempted in any case: its blocking commit waits in the kernel.
    if (!WaitDVFlip(stable && queued ? 0 : 1000) && !restore)
    {
      m_dvRetry.Failed(DVNowMs(), EBUSY);
      ReportDVFailure("flip-pending", EBUSY);
      FinishRequest(false);
      return false;
    }
  }
  m_dvQueue = stable && queued && DVNonblock() && !m_dvNoFence && m_dvFlipFence < 0;
  if (m_dvQueue)
    flags |= DRM_MODE_ATOMIC_NONBLOCK;
  const bool accepted = DrmAtomicCommit(fb, flags, true, false, true);
  if (accepted && m_dvQueue && m_dvOutFence >= 0)
  {
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    m_dvFlipFence = m_dvOutFence;
    m_dvFlipQueued = static_cast<uint64_t>(now.tv_sec) * 1000000000ull + static_cast<uint64_t>(now.tv_nsec);
    m_dvFlipFb = fb;
    ++m_dvFlips.queued;
    *queued = true;
  }
  else if (accepted)
  {
    if (m_dvQueue)
    {
      // Taken without blocking, but with no fence to know its completion by: two refreshes
      // are more than it needs once its buffer is finished, and no flip is queued again.
      m_dvNoFence = true;
      CLog::Log(LOGERROR, "DV flip: the kernel gave no out-fence; presenting with blocking commits");
      WaitVBlank();
      WaitVBlank();
    }
    // Shown on return (also a flip the kernel made wait for the one before it): a flip
    // queued before it has completed.
    if (DVNonblock())
    {
      ++m_dvFlips.blocking;
      m_dvFlipTime = 0;
    }
    if (m_dvOutFence >= 0)
      close(m_dvOutFence);
    WaitDVFlip(0);
  }
  m_dvOutFence = -1;
  m_dvQueue = false;
  if (accepted)
    m_need_modeset = false;
  m_dvScanoutStable = accepted && !restore;
  return accepted;
}

void CDRMAtomic::FlipPage(struct gbm_bo* bo, bool rendered, bool videoLayer, bool async)
{
  CommitPage(bo, rendered, videoLayer, async);
}

bool CDRMAtomic::CommitPage(struct gbm_bo* bo, bool rendered, bool videoLayer, bool async)
{
  Claim();
  struct drm_fb* drm_fb = nullptr;
  uint32_t flags = 0;

  if (rendered)
  {
    drm_fb = CDRMUtils::DrmFbGetFromBo(bo);
    if (!drm_fb)
    {
      CLog::LogF(LOGERROR, "Failed to get a new FBO");
      return false;
    }

    if (async && !m_need_modeset)
      flags |= DRM_MODE_ATOMIC_NONBLOCK;
  }

  if (m_need_modeset)
  {
    flags |= DRM_MODE_ATOMIC_ALLOW_MODESET;
    m_need_modeset = false;
    CLog::LogF(LOGDEBUG, "Execute modeset at next commit");
  }

  // A regular page between DV pages: the next DV page validates the full state.
  m_dvScanoutStable = false;
  // ... and comes after a Dolby Vision flip that is still queued.
  if (m_dvFlipFence >= 0)
    WaitDVFlip(1000);
  return DrmAtomicCommit(!drm_fb ? 0 : drm_fb->fb_id, flags, rendered, videoLayer);
}

bool CDRMAtomic::CommitFramebuffer(uint32_t fbId, int inFenceFd, uint64_t& flipNs)
{
  Claim();
  uint32_t flags = 0;
  if (m_need_modeset)
  {
    flags |= DRM_MODE_ATOMIC_ALLOW_MODESET;
    m_need_modeset = false;
  }
  m_dvScanoutStable = false;
  if (m_dvFlipFence >= 0)
    WaitDVFlip(1000);
  m_pageInFenceFd = inFenceFd;
  // A request taken again after a refused test may have written one since.
  if (m_pageOutFenceFd != -1)
    close(std::exchange(m_pageOutFenceFd, -1));
  m_pageCommit = true;
  const bool committed = DrmAtomicCommit(static_cast<int>(fbId), flags, true, false);
  m_pageCommit = false;
  flipNs = 0;
  if (m_pageOutFenceFd != -1)
  {
    // The kernel completes a blocking commit just before it signals the out-fence.
    pollfd fence{m_pageOutFenceFd, POLLIN, 0};
    if (poll(&fence, 1, 2) == 1)
      flipNs = FlipTimestamp(m_pageOutFenceFd);
    close(m_pageOutFenceFd);
    m_pageOutFenceFd = -1;
  }
  return committed;
}

bool CDRMAtomic::InitDrm()
{
  bool opened = CDRMUtils::OpenDrm(true);

  // At cold boot a connector's EDID/HPD probe may not have completed, so
  // OpenDrm(true) transiently fails with no connector even though an
  // atomic-capable display is attached. Retry a few times with a short delay,
  // but only when the hardware is atomic capable so a not-yet-ready display is
  // given time to appear. Genuinely non-atomic hardware skips the retry and
  // returns immediately, so a legacy fall-through is never delayed.
  if (!opened && SupportsAtomicModesetting())
  {
    constexpr int maxPasses = 3;
    constexpr auto retryDelay = std::chrono::milliseconds(500);

    for (int pass = 1; !opened && pass < maxPasses; ++pass)
    {
      CLog::LogF(LOGWARNING,
                 "atomic-capable device present but no connector ready, re-scanning ({}/{})", pass,
                 maxPasses);
      std::this_thread::sleep_for(retryDelay);
      opened = CDRMUtils::OpenDrm(true);
    }
  }

  if (!opened)
    return false;

  auto ret = drmSetClientCap(m_fd, DRM_CLIENT_CAP_ATOMIC, 1);
  if (ret)
  {
    CLog::LogF(LOGERROR, "no atomic modesetting support: {}", strerror(errno));
    return false;
  }

  m_atomicRequestQueue.emplace_back(std::make_unique<CDRMAtomicRequest>());
  m_req = m_atomicRequestQueue.back().get();

  if (!CDRMUtils::InitDrm())
    return false;

  CLog::LogF(LOGDEBUG, "initialized atomic DRM");

  return true;
}

void CDRMAtomic::DestroyDrm()
{
  Claim();
  if (m_dvFlipFence >= 0)
    close(m_dvFlipFence);
  m_dvFlipFence = -1;
  CDRMUtils::DestroyDrm();
}

bool CDRMAtomic::SupportsAtomicModesetting()
{
  int numDevices = drmGetDevices2(0, nullptr, 0);
  if (numDevices <= 0)
    return false;

  std::vector<drmDevicePtr> devices(numDevices);
  if (drmGetDevices2(0, devices.data(), devices.size()) < 0)
    return false;

  bool atomic = false;
  for (const auto device : devices)
  {
    if (!(device->available_nodes & 1 << DRM_NODE_PRIMARY))
      continue;

    int fd = open(device->nodes[DRM_NODE_PRIMARY], O_RDWR | O_CLOEXEC);
    if (fd < 0)
      continue;

    // The atomic client cap is a device property gated on the driver's atomic
    // support, not on any connector, so testing it needs only the fd.
    if (drmSetClientCap(fd, DRM_CLIENT_CAP_ATOMIC, 1) == 0)
      atomic = true;

    close(fd);

    if (atomic)
      break;
  }

  drmFreeDevices(devices.data(), devices.size());
  return atomic;
}

bool CDRMAtomic::SetVideoMode(const RESOLUTION_INFO& res, struct gbm_bo* bo)
{
  Claim();
  m_dvRetry.Reset();
  m_need_modeset = true;

  return true;
}

bool CDRMAtomic::SetActive(bool active)
{
  Claim();
  m_dvRetry.Reset();
  m_need_modeset = true;
  m_active = active;

  return true;
}

bool CDRMAtomic::AddProperty(CDRMObject* object, const char* name, uint64_t value)
{
  Claim();
  const bool added = object && m_req && m_req->AddProperty(object, name, value);
  if (added && DVBRIDGE::DiagnosticsEnabled() &&
      (strcmp(name, "MODE_ID") == 0 || strcmp(name, "ACTIVE") == 0 ||
       strcmp(name, "DVBRIDGE_DV_STANDARD_LAB") == 0 || strcmp(name, "HDR_OUTPUT_METADATA") == 0 ||
       strcmp(name, "Colorspace") == 0 || strcmp(name, "max bpc") == 0 ||
       strcmp(name, "Broadcast RGB") == 0))
    m_signalDirty = true;
  m_propertyFailure |= !added;
  return added;
}

void CDRMAtomic::ReportSignalState()
{
  if (!m_connector || !m_crtc || !m_mode)
    return;
  // Cached values are updated only after an accepted real commit. No DRM query
  // or per-frame log. max_bpc is a requested ceiling, not measured wire depth.
  const auto get = [&](const char* name) { return m_connector->GetPropertyValue(name).value_or(0); };
  const auto& mode = m_committedMode;
  const std::array<uint64_t, 15> state{m_connector->GetId(), m_crtc->GetId(),
      get("DVBRIDGE_DV_STANDARD_LAB"), get("HDR_OUTPUT_METADATA"), get("Colorspace"),
      get("max bpc"), get("Broadcast RGB"), mode.hdisplay, mode.vdisplay, mode.clock,
      mode.htotal, mode.vtotal, mode.flags, mode.vscan, m_crtc->GetPropertyValue("ACTIVE").value_or(0)};
  if (m_signalKnown && state == m_signalState)
    return;
  m_signalKnown = true;
  m_signalState = state;
  const auto now = DVNowMs();
  if (now - m_signalWindow >= 30000) { m_signalWindow = now; m_signalReports = 0; }
  if (m_signalReports >= 8)
  {
    if (m_signalReports == 8)
    {
      ++m_signalReports;
      CLog::Log(LOGWARNING, "DVBridge signal: further state changes suppressed for this 30-second window");
    }
    return;
  }
  ++m_signalReports;
  CLog::Log(LOGINFO,
      "DVBridge signal committed: connector={} crtc={} dv={} hdr_blob={} colorspace={} max_bpc={} rgb={} mode={}x{} clock_khz={} totals={}x{} flags={} vscan={} active={}",
      state[0], state[1], state[2], state[3], state[4], state[5], state[6], state[7], state[8], state[9],
      state[10], state[11], state[12], state[13], state[14]);
}

CDRMAtomic::CDRMAtomicRequest::CDRMAtomicRequest() : m_atomicRequest(drmModeAtomicAlloc())
{
}

bool CDRMAtomic::CDRMAtomicRequest::AddProperty(CDRMObject* object,
                                                const char* name,
                                                uint64_t value)
{
  uint32_t propertyId = object->GetPropertyId(name);
  if (propertyId == 0)
    return false;

  int ret = drmModeAtomicAddProperty(m_atomicRequest.get(), object->GetId(), propertyId, value);
  if (ret < 0)
    return false;

  m_atomicRequestItems[object][propertyId] = value;
  return true;
}

void CDRMAtomic::CDRMAtomicRequest::CacheProperties()
{
  for (const auto& [object, properties] : m_atomicRequestItems)
  {
    for (const auto& [propertyId, value] : properties)
    {
      object->CachePropertyValue(propertyId, value);
    }
  }
}

void CDRMAtomic::CDRMAtomicRequest::LogAtomicDiff(CDRMAtomicRequest* current,
                                                  CDRMAtomicRequest* old)
{
  std::map<CDRMObject*, std::map<uint32_t, uint64_t>> atomicDiff;

  for (const auto& object : current->m_atomicRequestItems)
  {
    auto sameObject = old->m_atomicRequestItems.find(object.first);
    if (sameObject != old->m_atomicRequestItems.end())
    {
      std::map<uint32_t, uint64_t> propertyDiff;

      std::ranges::set_difference(current->m_atomicRequestItems[object.first],
                                  old->m_atomicRequestItems[object.first],
                                  std::inserter(propertyDiff, propertyDiff.begin()));

      atomicDiff[object.first] = propertyDiff;
    }
    else
    {
      atomicDiff[object.first] = current->m_atomicRequestItems[object.first];
    }
  }

  CLog::LogF(LOGDEBUG, "DRM Atomic Request Diff:");

  LogAtomicRequest(LOGERROR, atomicDiff);
}

void CDRMAtomic::CDRMAtomicRequest::LogAtomicRequest()
{
  CLog::LogF(LOGDEBUG, "DRM Atomic Request:");
  LogAtomicRequest(LOGDEBUG, m_atomicRequestItems);
}

void CDRMAtomic::CDRMAtomicRequest::LogDVProperties()
{
  std::string message;
  unsigned count = 0;
  for (const auto& object : m_atomicRequestItems)
    for (const auto& property : object.second)
    {
      const auto name = object.first->GetPropertyName(property.first);
      if (name != "DVBRIDGE_DV_STANDARD_LAB" && name != "HDR_OUTPUT_METADATA" &&
          name != "max bpc" && name != "Broadcast RGB" && name != "Colorspace" &&
          name != "CRTC_ID" && name != "ACTIVE" && name != "VRR_ENABLED" &&
          name != "CTM" && name != "GAMMA_LUT" && name != "DEGAMMA_LUT" &&
          name != "rotation" && name != "alpha" && name != "COLOR_PIPELINE")
        continue;
      if (count++ < 48)
        message += " " + std::to_string(object.first->GetId()) + ":" + name + "=" +
                   std::to_string(property.second);
    }
  CLog::Log(LOGINFO, "DVBridge requested properties (48 max):{}", message);
}

void CDRMAtomic::CDRMAtomicRequest::LogAtomicRequest(
    uint8_t logLevel, std::map<CDRMObject*, std::map<uint32_t, uint64_t>>& atomicRequestItems)
{
  std::string message;
  for (const auto& object : atomicRequestItems)
  {
    message.append("\nObject: " + object.first->GetTypeName() +
                   "\tID: " + std::to_string(object.first->GetId()));
    for (const auto& property : object.second)
      message.append("\n  Property: " + object.first->GetPropertyName(property.first) +
                     "\tID: " + std::to_string(property.first) +
                     "\tValue: " + std::to_string(property.second));
  }

  CLog::LogF(logLevel, "{}", message);
}

void CDRMAtomic::CDRMAtomicRequest::DrmModeAtomicReqDeleter::operator()(drmModeAtomicReqPtr p) const
{
  drmModeAtomicFree(p);
};

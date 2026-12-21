/*
 *  Copyright (C) 2005-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "DRMUtils.h"
#include "utils/log.h"
#include "utils/DVBridgeOutputRetry.h"
#include "utils/DVBridgeDiagnosticState.h"

#include <cstdint>
#include <array>
#include <deque>
#include <map>
#include <memory>

namespace KODI
{
namespace WINDOWING
{
namespace GBM
{

class CDRMAtomic : public CDRMUtils
{
public:
  CDRMAtomic() = default;
  ~CDRMAtomic() override = default;
  void FlipPage(struct gbm_bo* bo, bool rendered, bool videoLayer, bool async) override;
  //! FlipPage(); false: the kernel did not take the page
  bool CommitPage(struct gbm_bo* bo, bool rendered, bool videoLayer, bool async);
  //! A blocking commit of a framebuffer of the output's size, shown once \p inFenceFd (-1: none)
  //! has signalled; the fence is closed. \p flipNs: the CLOCK_MONOTONIC time of the vertical
  //! blank it was shown at (0: unknown).
  bool CommitFramebuffer(uint32_t fbId, int inFenceFd, uint64_t& flipNs);
  bool SetVideoMode(const RESOLUTION_INFO& res, struct gbm_bo* bo) override;
  bool SetActive(bool active) override;
  void RequestModeset() override
  {
    Claim();
    m_need_modeset = true;
  }
  bool InitDrm() override;
  void DestroyDrm() override;
  bool SupportsFencing() override { return true; }
  bool AddProperty(CDRMObject* object, const char* name, uint64_t value);
  // Blocking commit: rejected properties must not be paired with a new framebuffer.
  // queued (DVNonblock() only): the caller can do without the flip's completion. A stable
  // scanout is then committed without blocking and *queued set: the picture is shown from
  // the next vertical blank its buffer is finished for, and DVFlipPending() until then. In
  // every other case the commit blocks as before, after a queued flip has completed.
  bool FlipPageTransactional(struct gbm_bo* bo, bool restore = false, bool* queued = nullptr);
  // DV_PRIVATE_NONBLOCK=1: stable Dolby Vision pictures are queued, not waited for.
  static bool DVNonblock();
  // A queued flip the display has not completed. Its completion is one vertical blank.
  bool DVFlipPending();
  // True once no flip is queued any more; false after the timeout (it stays queued).
  bool WaitDVFlip(int timeoutMs = 250);
  // One refresh passes: the queued flip completes, or without one the next vertical blank.
  void WaitDVRefresh();
  // Queued flips are numbered from 1: the last one queued, and the last one completed.
  uint64_t DVFlipQueued() const { return m_dvFlips.queued; }
  uint64_t DVFlipDone()
  {
    WaitDVFlip(0);
    return m_dvFlipDone;
  }
  // The next DV tunnel commit validates the full state (ALLOW_MODESET): HDR10+ turns on or off
  // with it (linux-9932).
  void RequireDVModeset() { m_dvScanoutStable = false; }
  // The DV scanout on screen needs nothing but new pictures: no mode or signal change is
  // waiting for the next commit.
  bool DVScanoutStable() const { return m_dvScanoutStable && !m_need_modeset; }
  // Returns after the CRTC's next vertical blank, as a blocking page flip does, for a refresh
  // that presents nothing new.
  void WaitVBlank();
  bool DVRetryReady();

  // Probe whether any DRM device supports atomic modesetting, with no
  // connector required. Used to decide atomic-vs-legacy before falling back.
  static bool SupportsAtomicModesetting();

protected:
  bool FlipQueued() override { return CDRMUtils::FlipQueued() || DVFlipPending(); }

private:
  bool DrmAtomicCommit(int fb_id, int flags, bool rendered, bool videoLayer,
                       bool strict = false);
  // The queued Dolby Vision flip: its out-fence (-1: none), and what the flips did.
  int m_dvFlipFence{-1};
  int m_dvOutFence{-1};
  bool m_dvQueue{false}, m_dvNoFence{false};
  uint32_t m_dvFlipFb{0};
  // CLOCK_MONOTONIC ns: when the flip was queued, and the vertical blank of the one before.
  uint64_t m_dvFlipQueued{0}, m_dvFlipTime{0};
  uint64_t m_dvFlipDone{0};
  struct DVFlipStats
  {
    uint64_t queued{0}, onTime{0}, late{0}, blocking{0}, busy{0}, timeouts{0};
    double waitMs{0.0}, waitMaxMs{0.0};
  } m_dvFlips;
  void DVFlipCompleted();
  void FinishRequest(bool accepted);
  DVBRIDGE::OutputRetry m_dvRetry;
  bool m_dvLinkKnown{false};
  uint32_t m_dvLinkConnector{0}, m_dvLinkBlob{0}, m_dvLinkStatus{0};
  void RefreshDVLink();
  void ReportDVFailure(const char* stage, int error);
  void ReportSignalState();
  bool m_signalDirty{false}, m_signalKnown{false};
  std::array<uint64_t, 15> m_signalState{};
  drmModeModeInfo m_committedMode{};
  uint64_t m_signalWindow{0};
  unsigned m_signalReports{0};
  DVBRIDGE::DiagnosticFailures m_dvFailures;
  bool m_dvSnapshot{false};
  uint64_t m_dvSnapshotBlob{0};
  uint32_t m_dvSnapshotConnector{0};

  // CommitFramebuffer()'s fences.
  int m_pageInFenceFd{-1};
  int m_pageOutFenceFd{-1};
  bool m_pageCommit{false};

  bool m_need_modeset{true};
  bool m_dvScanoutStable{false};
  bool m_active = true;
  //! The output as the modeset mark last saw it committed
  uint32_t m_markCrtc{0};
  bool m_markActive{false};
  drmModeModeInfo m_markMode{};
  bool m_propertyFailure = false;

  class CDRMAtomicRequest
  {
  public:
    CDRMAtomicRequest();
    ~CDRMAtomicRequest() = default;
    CDRMAtomicRequest(const CDRMAtomicRequest& right) = delete;

    drmModeAtomicReqPtr Get() const { return m_atomicRequest.get(); }

    bool AddProperty(CDRMObject* object, const char* name, uint64_t value);
    void CacheProperties();
    std::optional<drmModeModeInfo> signalMode;
    void LogAtomicRequest();
    void LogDVProperties();

    static void LogAtomicDiff(CDRMAtomicRequest* current, CDRMAtomicRequest* old);

  private:
    static void LogAtomicRequest(
        uint8_t logLevel, std::map<CDRMObject*, std::map<uint32_t, uint64_t>>& atomicRequestItems);

    std::map<CDRMObject*, std::map<uint32_t, uint64_t>> m_atomicRequestItems;

    struct DrmModeAtomicReqDeleter
    {
      void operator()(drmModeAtomicReqPtr p) const;
    };

    std::unique_ptr<drmModeAtomicReq, DrmModeAtomicReqDeleter> m_atomicRequest;
  };

  CDRMAtomicRequest* m_req = nullptr;
  std::deque<std::unique_ptr<CDRMAtomicRequest>> m_atomicRequestQueue;
};

} // namespace GBM
} // namespace WINDOWING
} // namespace KODI

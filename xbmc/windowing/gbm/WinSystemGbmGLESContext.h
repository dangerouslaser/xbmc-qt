/*
 *  Copyright (C) 2005-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "DVPresenter.h"
#include "GuiPageFramebuffers.h"
#include "WinSystemGbmEGLContext.h"
#include "cores/VideoPlayer/VideoRenderers/FrameBufferObject.h"
#include "rendering/gles/RenderSystemGLES.h"
#include "utils/EGLImage.h"
#include "utils/EGLUtils.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>
#ifdef HAVE_DVBRIDGE
#include "cores/VideoPlayer/VideoRenderers/DVBridgeGLES.h"
#include "cores/VideoPlayer/VideoRenderers/DVPresenterSource.h"
#include "cores/VideoPlayer/VideoRenderers/DVPrivateOverlay.h"
#include "drm/DVBridgeState.h"

namespace DVBRIDGE
{
enum class OutputMode : int;
struct LLDVTarget;
}
#endif

class CGuiCompositeShaderGLES;

class CVaapiProxy;

namespace KODI
{
namespace WINDOWING
{
namespace GBM
{

class CWinSystemGbmGLESContext : public CWinSystemGbmEGLContext,
                                 public CRenderSystemGLES
#ifdef HAVE_DVBRIDGE
                                 , public IGuiPageSink
#endif
{
public:
  CWinSystemGbmGLESContext();
  ~CWinSystemGbmGLESContext() override;

  static void Register();
  using CWinSystemGbm::Register;
  static std::unique_ptr<CWinSystemBase> CreateWinSystem();

  // Implementation of CWinSystemBase via CWinSystemGbm
  CRenderSystemBase* GetRenderSystem() override { return this; }
  bool InitWindowSystem() override;
  bool DestroyRenderSystem() override;
  bool SetFullScreen(bool fullScreen, RESOLUTION_INFO& res, bool blankOtherDisplays) override;
  void PresentRender(bool rendered, bool videoLayer) override;

  // GUI compositing for HDR
  bool SetGuiCompositing(int colorTransfer) override;
  bool BeginGuiComposite(bool guiWillRender) override;
  void EndGuiComposite() override;
  void CompositeGui() override;
  bool IsHdrComposite() const override { return m_guiCompositing; }
  bool UsesNativeGuiCoverage() const override { return m_nativeGuiCoverage; }
  bool CanReuseGuiComposite() const override;
  float GetFrameLatencyAdjustment() override;
  void SetViewPort(const CRect& viewPort) override;
  void SetScissors(const CRect& rect) override;
  bool GetNextPresentation(int64_t& timeNs, int64_t& periodNs) override;
#ifdef HAVE_DVBRIDGE
  // KODI_PRESENT_THREAD: with no video, the presenter shows pages drawn outside the main loop.
  IGuiPageSink* GetGuiPageSink() override { return m_presenter ? this : nullptr; }
  bool PresenterGaveBack() const override { return m_presenterGaveBack; }
  bool PresenterEngaged() const override { return m_presenter && m_presenter->Engaged(); }
  std::vector<uint64_t> ScanoutModifiers(uint32_t format) override;
  bool NextPageTime(int64_t& timeNs, int64_t& periodNs) override;
  int64_t ModeCommittedNs() override { return m_DRM ? m_DRM->ModesetNs() : 0; }
  bool OpenPages(uint32_t width, uint32_t height) override;
  bool PagesOpen() override;
  bool PublishPage(Page page) override;
  void ClosePages() override;

  static bool DVBridgeRequested(const VideoPicture* picture);
  bool BeginDVBridge();
  /* HDR10 through the tunnel (OutputMode HDR10): the Vulkan engine's HDR10
   * output and DVBRIDGE_TUNNEL_FORMAT hdr10 (linux-9928), on an HDR10 display.
   * Not on the converter routes (no such property there). */
  bool SupportsTunnelHDR10();
  /* Dolby Vision -> HDR10+ (OutputMode HDR10Plus): the HDR10 tunnel output
   * plus linux-9932's HDR10PLUS_METADATA on this connector, an HDR10+ VSVDB in
   * the TV's EDID and the engine's HDR10+ output. */
  bool SupportsTunnelHDR10Plus();
  /* Player-led Dolby Vision (OutputMode PlayerLed): the engine's DVVK_OUTPUT_LLDV, the
   * connector's DVBRIDGE_TUNNEL_FORMAT lldv, progressive 3840x2160, and a Dolby Vision VSVDB
   * with the low-latency interface from which the engine takes the TV's target (target: it,
   * where wanted). Not after the kernel or the engine refused it (until Kodi restarts), nor
   * with DV_LLDV_OUTPUT=0. The reason it is not offered is logged when it changes. */
  bool SupportsTunnelLLDV(DVBRIDGE::LLDVTarget* target = nullptr);
  /* SDR output (OutputMode SDR, or the fallback to it): the Vulkan engine's SDR
   * output on the bridge's scanout as an ordinary RGB picture. Any connector,
   * any progressive mode of a size the engine takes; no kernel support needed.
   * Also the SDR display the settings ask for must be one the engine takes,
   * unless anyDisplay (the settings themselves are shown either way). */
  bool SupportsSDROutput(bool anyDisplay = false);
  /* Kodi sends a PQ (or HLG) video to this display as HDR instead of tone
   * mapping it: CWinSystemGbm::SetHDR's conditions (the display's HDR setting,
   * the connector's HDR metadata, the EDID's static metadata and that EOTF). */
  bool ShowsHDR(bool hlg);
  /* HDR10, HDR10+ and HLG videos (hlg: an HLG one) are shown by the SDR output:
   * Kodi would tone-map this video for this display (it does not show it as
   * HDR), the SDR output is here and the setting asks for it. */
  bool PlainSourceSDR(bool hlg);
  /* The output a Dolby Vision video gets (DVBRIDGE::playbackMode is what was
   * selected): the selected one where this connection has it; else, with
   * Automatic fallback, the next one it has: Dolby Vision, the HDR10
   * conversion, then nothing (Disabled: Kodi plays the base layer) on a
   * display that shows HDR when the base layer is HDR, else the SDR
   * conversion. */
  DVBRIDGE::OutputMode DVOutput();
  bool TunnelHDR10Selected();
  //! \p inPages: the GUI's pages draw every one that is \p visible.
  void SetDVBridgeOverlays(bool visible, bool hdr, bool debug, bool inPages)
  {
    m_dvOverlays = visible;
    m_dvHDROverlays = hdr;
    m_dvDebugOverlay = debug;
    m_dvOverlaysInPages = inPages;
  }
  bool RenderDVBridge(const CDVBridgeGLES::Layer& layer, const AVFrame* enhancement,
                       const CDVMetadataBuffer& metadata,
                       dvbridge_geometry geometry, const DVPictureView& view);
  bool EndDVBridge();
  // Renderer teardown: when a refresh-rate restore is about to follow, the DV signal is
  // restored in that mode change instead of in a separate one.
  bool EndDVBridgeAtStop();
  bool SetVideoOutput(const VideoPicture* picture) override;
  bool DestroyWindowSystem() override;
#ifdef HAVE_DEBUG_TOOLS
  // Debugging: the next picture of the engine committed is written to this file (raw rows).
  void RequestScanoutDump(const std::string& path)
  {
    std::unique_lock lock(m_scanoutDumpLock);
    m_scanoutDump = path;
  }
#endif
  // KODI_PRESENT_THREAD (DVPresenter.h): the render manager whose frames went to the engine;
  // the presenter shows them once the output is steady.
  void OfferDVPresenterSource(IDVPresenterSource* source) { m_presenterSource = source; }
  // The presenter stops showing this source's frames, and forgets it.
  void ReleaseDVPresenterSource(IDVPresenterSource* source);
  // Main thread, the presenter engaged: where the pictures go (null: the engine cannot place
  // them), and what of them is shown.
  void PlaceDVPicture(const dvbridge_geometry* geometry, const DVPictureView& view);
#endif

protected:
  void SetVSyncImpl(bool enable) override {}
  void PresentRenderImpl(bool rendered) override {};
  bool CreateContext() override;
#ifdef HAVE_DVBRIDGE
  int VideoOutputBitDepth(const VideoPicture* picture) const override;
  bool CompleteModeset() override;
#endif

private:
  void ScaleGuiRaster(bool viewport);
  // The GUI framebuffer's texture on a GBM buffer, for the Vulkan engine to
  // read in place: no per-frame copy.
  // failure: the step that failed and its value, for the log (empty on success)
  bool ShareGuiFbo(int width, int height, std::string& failure);
  // The layouts of the shared GUI buffer, best first (ShareGuiFbo).
  enum GuiLayout : unsigned
  {
    GUI_COMPRESSED,
    GUI_TILED,
    GUI_LINEAR,
    GUI_DRIVER,
    GUI_LAYOUT_COUNT
  };
  // The GUI framebuffer's storage: one buffer, or with the presenter three (CDVGuiMailbox) of
  // the same layout. The first is the framebuffer's own texture's.
  struct GuiBuffer
  {
    struct gbm_bo* bo{nullptr};
    EGLImageKHR image{EGL_NO_IMAGE_KHR};
    int fd{-1};
    uint32_t planes{0};
    uint32_t strides[4]{};
    uint32_t offsets[4]{};
    uint64_t modifier{0};
    GLuint texture{0};
    // Nothing is drawn in it (m_guiFboClean of the frame last drawn into it).
    bool clean{false};
  };
  bool ShareGuiBuffer(gbm_device* device,
                      int width,
                      int height,
                      GuiLayout layout,
                      const std::vector<uint64_t>& modifiers,
                      GuiBuffer& buffer,
                      std::string& failure);
  void ReleaseGuiBuffer();
  void CleanupGuiFbo();
  // The engine could not import the GUI buffer's layout.
  void RefuseGuiLayout();
  GuiBuffer m_guiBuffers[CDVGuiMailbox::kSlots];
  unsigned m_guiBufferCount{0};
  // The buffer the main thread presents itself, and the one attached to the framebuffer.
  unsigned m_guiSlot{0};
  unsigned m_guiAttached{0};
  // This frame's GUI was drawn into m_guiDrawSlot.
  bool m_guiSlotDrawn{false};
  unsigned m_guiDrawSlot{0};
  GuiLayout m_guiLayout{GUI_LINEAR};
  // Layouts the engine could not import (bits by GuiLayout): not allocated again.
  unsigned m_guiLayoutsRefused{0};
  bool m_guiShareFailed{false}; // not again: the engine copies the texture
  bool m_guiCompositing{false};
  CFrameBufferObject m_guiFbo;
  CFrameBufferObject m_guiHalfFbo;
  bool m_guiHalf{false};
  bool m_guiHalfBound{false};
  bool m_guiRasterReady{true};
  uint64_t m_guiRevision{0};
  // Counts every binding of the GUI framebuffer for drawing and every replacement of its
  // storage (DVPrivateOverlay::writes).
  uint64_t m_guiWrites{0};
  unsigned m_guiReusedFrames{0};
  GLint m_guiSavedViewport[4]{};
  GLint m_guiSavedScissor[4]{};
  int m_guiFboWidth{0};
  int m_guiFboHeight{0};
  bool m_guiFboAttachDepth{false};
  // The transfer the compositing was last set for, and the range its shader was built for.
  int m_guiColorTransfer{0};
  bool m_compositeShaderLimited{false};
  // True when the GUI FBO is empty (no draws this frame); CompositeGui skips composite when true.
  bool m_guiFboClean{false};
  // Whether the GUI render pass will run this frame; set by BeginGuiComposite.
  bool m_guiWillRender{true};
  bool m_nativeGuiCoverage{false};
  // The EGL back buffer was cleared since native Dolby Vision output began (EndGuiComposite).
  bool m_nativeBackBufferCleared{false};

  std::unique_ptr<CGuiCompositeShaderGLES> m_compositeShader;
#ifdef HAVE_DVBRIDGE
  std::unique_ptr<CDVBridgeGLES> m_dvBridge;
  CDVBridgeState m_dvState;
  // Pictures of this video are queued, not waited for (DV_PRIVATE_NONBLOCK=1): native video
  // output that is not HDR10+ (a picture's HDR10+ packet takes its statistics from the
  // picture before it, which a blocking commit keeps one picture apart).
  bool DVQueueing() const;
  void TunnelHDR10Presented(bool presented);
  void TunnelHDR10PlusPresented(bool presented);
  // A player-led picture committed (or refused): ten refused in a row withdraw it.
  void TunnelLLDVPresented(bool presented);
  unsigned m_dvTunnelLLDVFailures{0};
  bool m_dvTunnelLLDVWarned{false};
  // The SDR output in BT.2020 (BT.2020 colours): asked for, and the engine, the driver and the
  // display have it; else BT.709. A link that refuses it falls back to BT.709 (Presented).
  bool SDRBT2020();
  void SDRBT2020Presented(bool presented);
  unsigned m_dvSDRBT2020Failures{0};
  // The output in use differs from the selected one (DVOutput): said once per kind.
  void ReportFallback(DVBRIDGE::OutputMode selected, DVBRIDGE::OutputMode output);
  unsigned m_dvTunnelHDR10PlusFailures{0};
  bool m_dvTunnelHDR10Warned{false};
  unsigned m_dvTunnelHDR10Failures{0};
  DVBRIDGE::DiagnosticFailures m_dvSetupFailures;
  bool m_dvFrame = false;
  bool m_dvOverlays = true;
  bool m_dvHDROverlays = false;
  bool m_dvDebugOverlay = false;
  bool m_dvOverlaysInPages = false;
  // One HDMI change per transition: a refresh switch for native output leaves its mode set
  // pending for the bridge's first commit (m_dvModesetDeferred), and a DV stop that a refresh
  // restore will follow keeps the signal until that mode change (m_dvExitPending). Both give
  // up at their deadline and fall back to separate commits.
  bool m_dvModesetDeferred = false;
  bool BeginDVStartup();
  bool m_dvStartup = false;
  XbmcThreads::EndTime<> m_dvModesetDeadline;
  bool m_dvExitPending = false;
  bool m_dvRestoreWithModeset = false;
  // EndDVBridge() could not commit the ordinary display back: nothing owns the tunnel's
  // output any more, and PresentRender() tries the restore again until it is taken.
  bool m_dvRestorePending = false;
  XbmcThreads::EndTime<> m_dvExitDeadline;
  // Menu output (dvbridge.menumode): while no video is shown, the GUI is packed into the DV
  // transport with static graphics metadata. Native DV video takes this output over and hands it
  // back at its end; mode changes are carried by the next menu frame (m_dvMenuModeset).
  void UpdateDVMenu();
  bool BeginDVMenu();
  void PresentDVMenu(bool rendered);
  bool m_dvMenu = false;
  bool m_dvMenuModeset = false;
  bool m_dvMenuFailed = false;
  bool m_dvVideo = false;
  // The video configured has no Dolby Vision (VideoPicture::doviPlain): the SDR output's, or
  // the engine's HDR10 for PLAIN_HDR10.
  unsigned char m_dvPlainVideo = 0;
#ifdef HAVE_DEBUG_TOOLS
  std::mutex m_scanoutDumpLock;
  std::string m_scanoutDump;
  // A tiled picture the presenter thread committed, for the main thread to read
  std::optional<CEGLImage::EglAttrs> m_scanoutDumpPlanes;
  int64_t m_scanoutDumpPts = 0;
#endif

  // The GUI as the engine is given it (its buffer, or none when empty).
  DVPrivateOverlay GuiOverlay(unsigned slot, bool empty, uint64_t writes) const;
  // A page drawn outside the main loop as the engine's GUI overlay.
  DVPrivateOverlay PageOverlay(const IGuiPageSink::Page& page, uint64_t writes) const;
  // PresentRender()'s commit of the engine's picture (or of the held one), on either thread.
  bool PresentDVFrame();
  // KODI_PRESENT_THREAD: the presenter runs while native video output is steady.
  bool PresenterSteady(bool engaging) const;
  void EngagePresenter();
  // Any thread: the presenter stops; the main thread presents again.
  void HoldPresenter(const char* reason);
  // Main thread: the GUI buffer the presenter was given last is the main thread's again.
  void ResumeFromPresenter();
  // Main thread, the presenter engaged: the GUI drawn is published and the next refresh awaited.
  void PresentWithPresenter();
  // Presenter thread: one refresh.
  bool PresenterRefresh();
  // With no video the presenter commits the GUI pages the main loop draws.
  bool PresenterGuiSteady(bool videoLayer) const;
  void EngageGuiPresenter();
  // Main thread, the presenter engaged with no video: the page drawn is published.
  void PresentGuiWithPresenter(bool rendered);
  // Main thread: the fates of the pages published, for the frame statistics.
  void SettleGuiPages();
  void GuiPageNotShown();
  // Presenter thread: one GUI page.
  bool PresenterGuiRefresh();
  std::unique_ptr<CDVPresenter> m_presenter;
  std::atomic<bool> m_presenterGui{false};
  CGuiPageMailbox m_guiPages;
  // IGuiPageSink: the presenter's while it is engaged, the main thread's otherwise.
  std::unique_ptr<CGuiPageFramebuffers> m_guiPageFramebuffers;
  CGuiPageMailbox::External m_guiPageShown;
  unsigned m_guiPageShownFlips{0};
  std::atomic<bool> m_guiPagesFailed{false};
  // With video, the page the engine was given last, held while it may read it; kept until the
  // engine is given a GUI the main loop drew after the pages opened (m_guiWrites then).
  CGuiPageMailbox::External m_overlayPage;
  uint64_t m_overlayWrites{0};
  std::atomic<uint64_t> m_overlayGuiWrites{0};
  std::atomic<bool> m_overlayPagesRefused{false};
  std::atomic<bool> m_presenterRefusedPage{false};
  void DropGuiPage(CGuiPageMailbox::External page);
  void DropGuiPages(std::vector<CGuiPageMailbox::External> pages);
  void ReleaseShownGuiPage();
  uint64_t m_guiPageSerial{0};
  CDVGuiMailbox m_guiMailbox;
  std::atomic<IDVPresenterSource*> m_presenterSource{nullptr};
  std::mutex m_presenterPlacement;
  dvbridge_geometry m_presenterGeometry{};
  DVPictureView m_presenterView;
  bool m_presenterPlaced{false};
  std::atomic<int64_t> m_presenterPeriodNs{0};
  //! The last vertical blank the GUI presenter read (CLOCK_MONOTONIC).
  std::atomic<int64_t> m_guiVBlankNs{0};
  bool m_guiRefreshIdle{false}; // presenter: a refresh since the last page committed had none
  bool m_presenterWasEngaged{false};
  bool m_presenterGaveBack{false};
  std::atomic<bool> m_presenterRefused{false};
  unsigned m_presenterUnprepared{0};
  XbmcThreads::EndTime<> m_presenterRetry;
#endif
};

} // namespace GBM
} // namespace WINDOWING
} // namespace KODI

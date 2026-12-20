/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "source_geometry.h"
#include "source_input.h"
#include "DVPictureView.h"
#include "DVPrivateOverlay.h"
#include "cores/VideoPlayer/DVDCodecs/Video/DVOutputSettings.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <gbm.h>
#include <dv-engine-vk/dv_engine_vk.h>
#ifndef DVVK_FRAME_NO_PICTURE
#define DVVK_FRAME_NO_PICTURE 8u // an engine header from before it: FrameFlags() asks the library
#endif
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

/* yblod's engine on Vulkan compute (DVVK_LIBRARY, yblod-engine/vk), YBLOD's
 * only Dolby Vision renderer. It writes the private scanout buffers itself
 * and reads the GUI in place (or from a GBM copy of Kodi's GUI texture). Its
 * canvas is the scanout buffers' size (3840x2160 for the tunnel; another
 * needs an engine with dvvk_create_canvas).
 * Frames are submitted without waiting (DV_VULKAN_ASYNC=0 waits for each):
 * the engine puts the frame's fence on the scanout buffer as an implicit
 * write fence, which the atomic commit waits for, and the caller keeps the
 * decoded surfaces until Done() reports the ticket complete. */
class CDVPrivateVulkan
{
public:
  static constexpr int DV_VULKAN_FAILED = -8; // dv_status DV_BACKEND
  /* dvvk_plan_in.el_scaler (ABI 3): the enhancement layer upscale. Annex B
   * (the Master Reference filters; forced by cb1_contract) or bilinear. */
  static_assert(DVVK_ABI_VERSION == 3, "Kodi's el_scaler values are those of engine ABI 3");
  static constexpr uint32_t kElScalerAnnexB = DVVK_EL_ANNEXB;
  static constexpr uint32_t kElScalerBilinear = DVVK_EL_BILINEAR;
  /* The engine library loads with Kodi's ABI and has not failed to start. */
  static bool Usable();
  /* The engine library has HDR10 output (dvvk_set_output_mode and
   * dvvk_output_signal, optional symbols): checked once, by loading it. */
  static bool HasHDR10();
  /* ... and HDR10+ output (dvvk_hdr10plus_packet, optional symbol). */
  static bool HasHDR10Plus();
  /* ... and SDR output (DVVK_OUTPUT_SDR among dvvk_output_modes(), an optional
   * symbol, and dvvk_create_canvas for displays that are not 3840x2160). */
  static bool HasSDR();
  /* The DVVK_SDR_* flags the library's SDR output takes (dvvk_sdr_flags, an
   * optional symbol; without it GAMMA22, LIMITED, NO_DITHER and HLG). */
  static uint32_t SDRFlags();
  /* The DVVK_FRAME_* flags the library takes (dvvk_frame_flags, an optional
   * symbol; without it AUTO_OVERLAY, DESKTOP and LEAN). */
  static uint32_t FrameFlags();
  /* The SDR display the settings ask for (DV_SDR_TARGET) is one the library
   * takes: without that there is no SDR output, rather than another display's. */
  static bool SDRDisplayUsable();
  /* The library has the upscaler (dvvk_set_scaler, an optional symbol). */
  static bool HasScaler();
  /* ... and the view: crop, brightness and contrast (dvvk_set_view, an optional symbol). */
  static bool HasView();
  /* The display-target flags the library takes (dvvk_target_flags, an optional
   * symbol; 0 without it): DVVK_HDR10_TARGET, DVVK_LLDV_10BIT. */
  static uint32_t TargetFlags();
  /* ... and player-led Dolby Vision (DVVK_OUTPUT_LLDV among dvvk_output_modes(),
   * dvvk_set_display_primaries and dvvk_lldv_display_from_vsvdb), with 10
   * useful bits where tenBits. */
  static bool HasLLDV(bool tenBits);
  /* The TV's player-led target from its Dolby Vision VSVDB (from the header
   * byte): dvvk_lldv_display_from_vsvdb's result (0: out is the target, -2:
   * out->status says why there is none), -3 without the function. */
  static int LLDVDisplay(const uint8_t* block, size_t size, dvvk_lldv_display& out);
  /* Enhancement layer upscaling Annex B (Master Reference), not Bilinear:
   * the setting as it is now. An engine keeps the value it started with
   * (CDVPrivateSource::MasterReference). */
  static bool MasterReference();
  /* The engine did not start, or failed more often than it may be started
   * again: the current title restarts as plain base-layer playback, and the
   * next title tries the engine again. After three such titles in a Kodi run
   * the engine stays off until Kodi restarts, with one notification. */
  static void StartFailed();
  /* The engine does not take this title's pictures (Render's -2, a run of
   * them over 3 s of the video): the current title restarts as plain
   * base-layer playback, as for StartFailed(), but nothing counts against
   * the engine. Logged once. */
  static void TitleRefused(unsigned pictures);
  /* An SDR or HDR10 video the engine shows as it is (DVBRIDGE::EngineVideo)
   * meets what it does not take (reason): the title restarts through Kodi's
   * renderer, as for TitleRefused(). Logged once. */
  static void TitleDeclined(const char* reason);
  /* The window's view of playback, for StartFailed(): a video configured its
   * output, and no video is playing any more. */
  static void VideoConfigured();
  static void PlaybackIdle();
  bool Initialize(void* vaDisplay, int drmFd, gbm_device* device, gbm_bo* const* outputs,
                  unsigned count, bool masterReference);
  /* 0 the picture is in the slot (submitted; Ticket() names it); -2 not this
   * engine's frame (ordinary picture); -8 the engine or a wait failed
   * (outputs uncertain); other negative: rejected, nothing written.
   * An SDR or HDR10 video shown as it is goes to the slot's output image
   * through the lean pass (DVVK_FRAME_LEAN) where the engine takes it
   * (DrewImage()), else to the slot's buffer. */
  int Render(unsigned slot, unsigned blSurface, unsigned elSurface, const void* metadata,
             size_t size, int64_t pts, const dv_source_geometry& geometry,
             const dv_source_input& input, unsigned packet, bool refresh,
             const DVPrivateOverlay* overlay);
  /* The library takes output images (dvvk_set_output_image, an optional symbol). */
  bool HasOutputImages() const { return m_setOutputImage != nullptr; }
  /* images[k] as engine output slot first + k, for lean frames: 0 all taken, -2 the engine
   * does not draw into their layout, another negative: failed. */
  int SetOutputImages(gbm_bo* const* images, unsigned count, unsigned first);
  /* A frame from these inputs would be the frame last submitted over again:
   * the same surfaces, plan, metadata bytes and output mode, without an
   * overlay in it or in the frame before it (the engine marks overlay edges
   * in the metadata). refresh is the flag the next slot would carry. The
   * packet id is left out: CB1's processing advances it only when the
   * payload changes, and yblod's own would send the next id with the same
   * payload, where holding the picture sends the same id again, as CB1 does.
   * Never in HDR10+: a picture's packet carries the statistics of the
   * picture before it until its own are measured. */
  bool Repeats(unsigned blSurface, unsigned elSurface, const void* metadata, size_t size,
               int64_t pts, const dv_source_geometry& geometry, const dv_source_input& input,
               bool refresh, const DVPrivateOverlay* overlay) const;
  /* The view of the next pictures Render() and Repeats() see. */
  void SetView(const DVPictureView& view) { m_view = view; }
  bool DrewImage() const { return m_drewImage; }
  bool Async() const { return m_async; }
  uint64_t Ticket() const { return m_ticket; }
  /* 1 frame `ticket` is complete (its error flags logged), 0 still running
   * (with wait, after the timeout), -8 failure. */
  int Done(uint64_t ticket, int64_t pts, bool wait);
  void Reset();
  /* A reset did not complete: the engine takes no more frames until Close(). */
  bool Failed() const { return m_failed; }
  /* Render() failed because the engine could not import the GUI buffer's layout (once). */
  bool TakeOverlayRefused() { return std::exchange(m_overlayRefused, false); }
  bool Close();
private:
  bool InitializeGui(unsigned index);
  bool CopyGui(const DVPrivateOverlay& overlay, unsigned index);
  int Complete(uint64_t ticket, int64_t pts, bool wait, bool& range);
  // The frame these inputs make (the output slot and packet id are the
  // caller's); changes nothing.
  dvvk_frame Frame(unsigned blSurface, unsigned elSurface, const void* metadata, size_t size,
                   int64_t pts, const dv_source_geometry& geometry, const dv_source_input& input,
                   bool refresh, const DVPrivateOverlay* overlay) const;
  // The frame last submitted, for Repeats().
  struct Submitted
  {
    bool valid{false};
    dvvk_frame frame{};
    std::vector<unsigned char> metadata;
    uint32_t outputMode{DVVK_OUTPUT_DV};
    bool overlay{false}, overlayBefore{false};
    DVPictureView view;
  } m_last;
  void* m_library{nullptr};
  dvvk_engine* m_engine{nullptr};
  decltype(&dvvk_create) m_create{nullptr};
  decltype(&dvvk_create_canvas) m_createCanvas{nullptr};       // optional (another canvas)
  // The canvas: the scanout buffers' size, the GUI's and the engine's.
  unsigned m_width{3840}, m_height{2160};
  decltype(&dvvk_set_output) m_setOutput{nullptr};
  decltype(&dvvk_set_overlay) m_setOverlay{nullptr};
  decltype(&dvvk_submit) m_submit{nullptr};
  decltype(&dvvk_poll) m_poll{nullptr};
  decltype(&dvvk_wait) m_wait{nullptr};
  decltype(&dvvk_reset) m_reset{nullptr};
  decltype(&dvvk_destroy) m_destroy{nullptr};
  decltype(&dvvk_set_overlay_ex) m_setOverlayEx{nullptr};     // optional
  decltype(&dvvk_implicit_failed) m_implicitFailed{nullptr};  // optional
  decltype(&dvvk_drain) m_drain{nullptr};                     // optional
  decltype(&dvvk_reset_checked) m_resetChecked{nullptr};      // optional
  decltype(&dvvk_dm_status) m_dmStatus{nullptr};              // optional
  decltype(&dvvk_set_output_mode) m_setOutputMode{nullptr};    // optional (HDR10 output)
  decltype(&dvvk_output_signal) m_outputSignal{nullptr};       // optional (HDR10 output)
  decltype(&dvvk_hdr10plus_packet) m_hdr10PlusPacket{nullptr}; // optional (HDR10+ output)
  decltype(&dvvk_set_scaler) m_setScaler{nullptr};             // optional (the upscaler)
  decltype(&dvvk_set_view) m_setView{nullptr};                 // optional (crop, brightness)
  decltype(&dvvk_set_output_image) m_setOutputImage{nullptr};  // optional (the lean pass)
  // Output images (SetOutputImages) at engine slots m_imagesFirst + slot, and KODI_ENGINE_FULL=1:
  // no lean frame for an A/B. m_pass: the pass last logged.
  bool m_images{false}, m_leanOff{false}, m_drewImage{false};
  unsigned m_imagesFirst{0};
  std::string m_pass;
  // What a lean frame depends on that the engine's refusal (-2) may come from: while it is
  // the same, the lean pass is not asked again.
  struct LeanState
  {
    DVPictureView view;
    uint32_t scaler, outputMode;
    bool overlay, overlayDirect;
    uint64_t overlayModifier;
    unsigned width, height;
    uint32_t format, transfer;
    bool operator==(const LeanState&) const = default;
  };
  std::optional<LeanState> m_leanRefused;
  // The view asked for, and the one the engine has.
  DVPictureView m_view, m_viewSet;
  decltype(&dvvk_set_display_primaries) m_setDisplayPrimaries{nullptr}; // optional (LLDV)
  // Picture upscaling (DV_UPSCALER, DV_UPSCALER_SD): the method asked for sources of 1080p and
  // above and for smaller ones (DVVK_SCALER_*), and the one the engine has.
  uint32_t m_scalerLarge{DVVK_SCALER_BILINEAR}, m_scalerSmall{DVVK_SCALER_BILINEAR};
  uint32_t m_scaler{DVVK_SCALER_BILINEAR};
  void SelectScaler(const dv_source_geometry& geometry);
  // m_view to the engine (dvvk_set_view): false when it does not take it.
  bool SelectView();
  // The output mode the engine has (DVVK_OUTPUT_*): DVBRIDGE::playbackSDR and
  // playbackTunnelHDR10 for each frame, and the last HDR10 signal logged.
  uint32_t m_outputMode{DVVK_OUTPUT_DV};
  // SDR output of a plain HLG video (dv_source_input.transfer): the frame's, and what the
  // engine's mode was set for (DVVK_SDR_HLG).
  bool m_sourceHLG{false};
  bool m_outputHLG{false};
  // ... of an SDR video as it is (DV_SOURCE_TRANSFER_SDR, DVVK_SDR_VIDEO), with its samples'
  // bits (8: rounded, as the engine needs no dither for them).
  bool m_sourceSDR{false};
  bool m_outputSDR{false};
  unsigned m_sourceBits{10};
  // HDR10 of an HDR10 video as it is (DVBRIDGE::playbackHDR10Source, DVVK_HDR10_SOURCE).
  bool m_outputHDR10Source{false};
  // ... and in BT.2020 (DVBRIDGE::playbackSDRBT2020, DVVK_SDR_BT2020).
  bool m_outputBT2020{false};
  // HDR10 Rendering Reference (DV_HDR10_TARGET=1, read when the engine starts): the HDR10
  // output's mode with DVVK_HDR10_TARGET and the display, while the library takes it.
  bool m_hdr10Target{false};
  dvvk_output_mode m_hdr10TargetMode{};
  std::string m_hdr10TargetName;
  // Player-led Dolby Vision: the TV's target the mode was set for (DVBRIDGE::playbackTunnelLLDV).
  DVBRIDGE::LLDVTarget m_outputLLDV{};
  dvvk_hdr_signal m_loggedLLDVSignal{};
  uint32_t WantedOutputMode() const;
  void SelectOutputMode();
  void PublishSignal(int64_t pts);
  // HDR10+ output: the frame's packet for the window (DVBRIDGE::PublishTunnelHDR10Plus).
  void PublishHDR10Plus(uint64_t ticket, int64_t pts);
  uint32_t m_hdr10PlusCoverage{UINT32_MAX}, m_hdr10PlusReason{UINT32_MAX};
  unsigned m_hdr10PlusReports{0};
  dvvk_hdr_signal m_loggedSignal{};
  // Two GUI copies, made when the GUI framebuffer cannot be read in place:
  // a new GUI goes into the one no frame in flight reads.
  struct Gui
  {
    gbm_bo* bo{nullptr};
    EGLImageKHR image{EGL_NO_IMAGE_KHR};
    unsigned texture{0}, framebuffer{0};
    int fd{-1};
    dvvk_dmabuf dmabuf{};
    uint64_t ticket{0}; // the last frame submitted reading it
    bool ready{false};
  } m_guis[2];
  void ReleaseGui(Gui& gui);
  gbm_device* m_device{nullptr};
  EGLDisplay m_display{EGL_NO_DISPLAY};
  PFNEGLDESTROYIMAGEKHRPROC m_destroyImage{nullptr};
  unsigned m_readFramebuffer{0}, m_guiIndex{0};
  DVPrivateOverlay m_gui{};
  bool m_guiShown{false}, m_async{true};
  bool m_guiDirect{false}; // the engine reads Kodi's GUI framebuffer in place
  bool m_guiDirectSet{false}; // ... and m_gui is the buffer it was last given
  uint64_t m_guiId{0}, m_ticket{0};
  unsigned m_elScaler{kElScalerAnnexB}, m_reports{0}, m_colourReports{0}, m_rangeReports{0};
  bool m_fel{true};
  bool m_failed{false}; // a checked reset failed: no more frames until Close
  bool m_overlayRefused{false};
  // CM4 / L2 options for every frame (DV_VULKAN_CM4, DV_VULKAN_NO_L2), and
  // the last result reported.
  uint32_t m_dmOptions{0}, m_lastDmStatus{UINT32_MAX};
  unsigned m_dmReports{0};
  // CB1 Master Reference's processing for unscaled pictures (enhancement
  // layer upscaling Annex B) and its metadata refresh rule over the pictures
  // handed to the engine.
  bool m_cb1{false}, m_cb1Refresh{true};
  int64_t m_cb1LastPts{0};
  uint64_t m_cb1Frames{0};
};

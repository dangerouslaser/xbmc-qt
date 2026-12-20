/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <vector>
#include "source_geometry.h"
#include "source_input.h"
#include "DVPictureView.h"
#include "DVPrivateOverlay.h"

class CVideoBuffer;
class CDVPrivateScanout;
class CDVPrivateVulkan;
struct gbm_bo;
struct gbm_device;
struct AVFrame;
struct AVBufferRef;

/* The native Dolby Vision route: decoded VAAPI surfaces to the Vulkan engine
 * (CDVPrivateVulkan, yblod-engine/vk), which writes one of two private
 * scanout buffers (CDVPrivateScanout) that the window commits with the
 * tunnel's signal. The Vulkan engine is YBLOD's only Dolby Vision renderer. */
class CDVPrivateSource
{
public:
  /* 1 the picture is in a scanout buffer; 2 it is the picture on screen
   * already, which stays (nothing written, nothing to present); 0 not a
   * picture the engine takes (nothing written); -1 failed (the engine did not
   * start, or rejected it). sequence names one queued picture (0: unknown);
   * mayHold: the caller can do without a new buffer for this refresh. */
  int Prepare(void* display, unsigned surface, CVideoBuffer* owner,
              const AVFrame* enhancement, const void* metadata, size_t size, int64_t pts,
              const dv_source_geometry& geometry, const dv_source_input& input,
              const DVPrivateOverlay* overlay = nullptr, uint64_t sequence = 0,
              bool mayHold = false);
  /* The view of the pictures prepared from here (the engine's dvvk_set_view). */
  void SetView(const DVPictureView& view) { m_view = view; }
  bool Close();
  void Reset();
  /* The window's commit of the prepared picture. queued: the display took it
   * without waiting for its flip (CDRMAtomic::FlipPageTransactional). */
  void Presented(bool success, bool queued = false);
  gbm_bo* ScanoutBuffer() const;
  int64_t ScanoutPts() const { return m_preparedPts; }
  /* The enhancement layer upscaling of this adapter's engine: read from the
   * setting once, before the engine starts, and kept while that engine lives.
   * The chroma siting chosen for each picture and the engine's contract must
   * come from the same value, also when the setting changes during a title. */
  bool MasterReference();
  bool DisplayReplaced();
  /* The last Prepare() failed because the engine could not import the GUI buffer's layout. */
  bool TakeOverlayRefused();
private:
  bool Initialize(void* display, unsigned width, unsigned height);
  bool CloseVulkan();
  // The scanout's images for the engine's lean pass, from the display plane's modifiers.
  void SetOutputImages(gbm_device* device, const std::vector<uint64_t>& modifiers);
  void ReleaseInputs();
  bool RetireVulkan(bool wait, size_t keep = 0);
  void SettleFlip();
  bool DestroyEngine();
  bool Recover(const char* stage);
  int AcquireFrame(void* display, CVideoBuffer* owner, const AVFrame* enhancement,
                   int64_t pts, const dv_source_geometry& geometry,
                   const void* metadata, size_t size);
  bool PoolChanged(const CVideoBuffer* owner, const AVFrame* enhancement) const;
  bool HoldPool(CVideoBuffer* owner, const AVFrame* enhancement);
  void ReleasePool();
  void* m_display{nullptr};
  DVPictureView m_view;
  CDVPrivateScanout* m_scanout{nullptr};
  CDVPrivateVulkan* m_vulkan{nullptr};
  CVideoBuffer* m_owner{nullptr};
  std::shared_ptr<AVFrame> m_enhancement;
  // Vulkan frames submitted without waiting: their decoded surfaces stay
  // leased until the engine is done with them.
  struct InFlight
  {
    uint64_t ticket;
    int64_t pts;
    CVideoBuffer* owner;
    std::shared_ptr<AVFrame> enhancement;
  };
  std::deque<InFlight> m_inFlight;
  // The engine knows a decoded surface by its VASurfaceID until it is reset,
  // so its imports stand for one allocation of surfaces per layer. The base
  // layer's is named by the buffer pool (one per decoder, which creates its
  // surfaces once) and the postprocessor (which may own the surfaces instead)
  // of the last picture submitted; the enhancement layer's by its frame pool.
  // The picture and the frame pool are held: what is held cannot be freed, so
  // nothing allocated later can have the same address and compare equal.
  CVideoBuffer* m_poolPicture{nullptr};
  const void* m_poolBuffers{nullptr};
  const void* m_poolPostproc{nullptr};
  AVBufferRef* m_poolFrames{nullptr};
  uint64_t m_serial{0}, m_presented{0};
  // The picture on screen, while it is the last one given to the engine: asked
  // for again unchanged, it is not rendered again (DV_PRIVATE_SKIP_REPEATS=0:
  // always rendered).
  struct Shown
  {
    bool valid{false};
    uint64_t sequence{0};
    const CVideoBuffer* owner{nullptr};
    int slot{-1};
  } m_shown, m_preparing;
  uint64_t m_held{0};
  uint64_t m_unpresented{0};
  uint64_t m_noSlot{0};
  // Pictures the engine did not take since it last took one, from the first one's pts
  // (CDVPrivateVulkan::TitleRefused).
  unsigned m_refused{0};
  int64_t m_refusedFrom{0};
  // The number the DRM layer gave the flip the scanout slots hold as queued.
  uint64_t m_flip{0};
  uint64_t m_processed{0};
  double m_processingMs{0};
  int64_t m_preparedPts{0};
  uint64_t m_drainTicket{0};
  unsigned m_transitionFrames{3};
  // m_unsafe: the engine failed and could not be drained, so work of its may
  // still read the leased surfaces: nothing is released and no frame is taken
  // until a later drain succeeds (DisplayReplaced(), Close()).
  bool m_ready{false}, m_unsafe{false}, m_startFailed{false};
  // Engine failures answered by draining, destroying and starting it again.
  int m_masterReference{-1};
  unsigned m_recoveries{0};
  uint64_t m_recoveryMark{0};
  std::chrono::steady_clock::time_point m_unsafeChecked{};
};

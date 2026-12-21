/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "QtUiBuffer.h"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace KODI::QTUI
{

class IBackend;
class CQtUiThread;

//! Actions a native window receives as Qt key events (Qt.Key_Left, ..., see README.md).
enum class NavKey
{
  None,
  Left,
  Right,
  Up,
  Down,
  Select,
  Back,
  ContextMenu,
  Info,
  PageUp,
  PageDown,
  Home,
  End,
  Play,
  Pause,
  PlayPause,
  Stop,
  Next,
  Previous,
  FastForward,
  Rewind,
};

//! What InitializeVulkan() needs to know about the application's GPU and consumers.
struct VulkanOptions
{
  //! An open primary or render node of the GPU the application renders and presents with; the
  //! host renders on the same GPU and allocates through its render node. Not kept.
  int drmFd{-1};
  //! Mixed frames import buffers into GL on this display: only layouts it imports as
  //! GL_TEXTURE_2D are used. Null: no such restriction.
  void* eglDisplay{nullptr};
  //! DRM_FORMAT_ABGR8888 modifiers every consumer takes (the engine, a KMS plane's
  //! IN_FORMATS); empty: any.
  std::vector<uint64_t> modifiers;
  //! At most this many planes; 1 restricts to layouts without compression metadata.
  int maxPlanes{4};
  //! 2 to 8: 3 for a mailbox a presentation thread takes from while the host draws, 4 for
  //! a presenter that queues a page (CQtUiHost::StartPresenting()).
  int bufferCount{2};
  //! Buffers must be allocated for scanout; otherwise scanout is asked for where it costs
  //! nothing (VulkanInfo::scanout says whether it was granted).
  bool requireScanout{false};
  //! \p modifiers and \p requireScanout are wishes: if no buffer meets them, buffers meet the
  //! rest (VulkanInfo::consumersMissed says why).
  bool consumersOptional{false};
  //! The Khronos validation layer, its messages to stderr.
  bool validation{false};
};

struct VulkanInfo
{
  std::string device; //!< the GPU and driver
  uint64_t modifier{0};
  std::string modifierName;
  uint32_t planeCount{0};
  int bufferCount{0};
  bool scanout{false}; //!< allocated with GBM_BO_USE_SCANOUT
  std::string consumersMissed; //!< why VulkanOptions::consumersOptional's wishes were not met
  std::string layoutWhy; //!< why the buffers have their layout, when a device rule chose it
  // Counters since initialisation.
  uint64_t drawn{0}; //!< frames drawn
  uint64_t readerWaits{0}; //!< drawn into a buffer readers had not finished with (GPU wait)
  uint64_t starved{0}; //!< not drawn because every buffer was held
  uint64_t deviceLosses{0};
};

/*!
 * \brief Takes the pages a threaded host draws on its own (CQtUiHost::StartPresenting()).
 * Called on the host's Qt thread. Times are nanoseconds of std::chrono::steady_clock
 * (CLOCK_MONOTONIC).
 */
class IPagePresenter
{
public:
  virtual ~IPagePresenter() = default;

  //! When the next page would be shown, and the refresh period.
  virtual void NextPresentation(int64_t& timeNs, int64_t& periodNs) = 0;

  /*!
   * \brief A page drawn for \p timeNs from \p startNs on, held while the handle lives. The host
   * publishes up to two pages the presenter has not taken (CQtUiHost::PageTaken()), each for a
   * later presentation than the one before. An \p empty page is transparent everywhere.
   */
  virtual void Publish(CQtUiBuffer page, int64_t timeNs, int64_t startNs, bool empty) = 0;

  /*!
   * \brief When the GPU finished drawing a page begun at \p startNs and published at
   * \p publishedNs, whose render-done sync file is \p fence (-1: drawn when published); 0 while
   * it draws.
   */
  virtual int64_t DrawnAtNs(int fence, int64_t startNs, int64_t publishedNs);

#ifdef HAVE_DEBUG_TOOLS
  //! A first page after a still scene, published for \p timeNs: aimed at \p chosenNs, when the
  //! next presentation was \p nextNs, at least \p leadNs ahead.
  virtual void FirstPageAimed(int64_t timeNs, int64_t chosenNs, int64_t nextNs, int64_t leadNs) {}
  //! A page aimed at \p aimedNs, begun at \p startNs too late for its expected cost \p costNs, is
  //! published for \p timeNs.
  virtual void PageReaimed(int64_t timeNs, int64_t aimedNs, int64_t startNs, int64_t costNs) {}
#endif
};

//! Counters of a threaded host since initialisation.
struct PresentInfo
{
  uint64_t published{0}; //!< pages handed to the presenter
  uint64_t shown{0};
  uint64_t late{0}; //!< shown, after the presentation they were drawn for
  uint64_t dropped{0}; //!< not shown
  uint64_t refused{0}; //!< not taken by the presenter, as at a park
  //! late or not shown, of the first two pages decided after a mode change: not in late or
  //! dropped
  uint64_t settling{0};
  //! Frames whose changes were all to hidden items: synchronised, no page drawn.
  uint64_t syncedWithoutPage{0};
  //! The scene asked the application for something while the driver was not in a host
  //! method; each such call waited for the next one.
  uint64_t unscheduled{0};
  std::map<std::string, uint64_t> unscheduledByName; //!< by IBackend method
  //! The first pages after a still scene by how long before their presentation they were begun,
  //! split at FIRST_LEAD_EDGES_MS, then shown on time, late, dropped, and late with the page
  //! after them late too.
  static constexpr std::array<int, 5> FIRST_LEAD_EDGES_MS{3, 5, 7, 9, 12};
  std::array<std::array<uint64_t, 4>, FIRST_LEAD_EDGES_MS.size() + 1> firstAfterStill{};
  //! How long before its presentation a first page after a still scene is begun, from the GPU
  //! times of recent ones; 0 while too few are measured (then the fixed lead is used).
  int64_t firstLeadNs{0};
  int firstMeasured{0}; //!< the first pages it is from
};

//! The scene's texture cache (CTextureCache).
struct TextureInfo
{
  size_t bytes{0}; //!< of the images it holds, loaded or made into textures
  size_t entries{0};
  size_t unused{0}; //!< of the entries, kept until the cache exceeds its budget
};

/*!
 * \brief A Qt Quick scene, rendered with OpenGL ES (Initialize()) or with Vulkan
 * (InitializeVulkan()).
 *
 * OpenGL ES: rendered into a texture of the host's context (GetTexture()). Qt gets its own
 * context, sharing objects with the host's, so neither side sees the other's GL state.
 *
 * Vulkan: rendered on a device of the host's own on the application's GPU into dma-bufs
 * (AcquireBuffer()), which GL imports (CQtUiGlImport) and other APIs and processes can read.
 *
 * All methods but AcquireBuffer(), PageTaken() and PageShown() must be called on the thread
 * that initialised the host, with the application's context current if it has one; it is
 * current again when they return.
 *
 * Threaded (SetThreaded()), Qt lives on a thread of the host's own: the methods run there
 * while the caller waits, and the backend is called on the caller's thread meanwhile.
 */
class CQtUiHost
{
public:
  CQtUiHost();
  ~CQtUiHost();

  /*!
   * \brief Before initialising: run Qt on a thread of the host's own. OpenGL ES then renders
   * into buffers as Vulkan does (AcquireBuffer()), in a context that shares nothing with the
   * application's.
   */
  void SetThreaded(bool threaded);

  /*!
   * \brief Before Initialize(), threaded: the buffers' count, the layouts their consumers take
   * and whether they are scanned out, as InitializeVulkan() takes them. Three buffers, any
   * layout EGL imports, no scanout by default.
   */
  void SetBufferOptions(const VulkanOptions& options);

  /*!
   * \param backend answers the scene's questions about the application; may be
   * null for a scene that uses none of the Kodi QML types. Must outlive the host.
   */
  bool Initialize(
      void* eglDisplay, void* eglContext, int width, int height, IBackend* backend = nullptr);

  /*!
   * \brief Render with Vulkan into dma-bufs instead.
   *
   * What can fail without Qt (no Vulkan device for the node, no layout all sides take) fails
   * before Qt's application object exists. After a failure the host is as before, but for that
   * object if it was made (HasApplication()); threaded, Initialize() then renders with OpenGL
   * ES on the same thread. False without QTUI_VULKAN.
   */
  bool InitializeVulkan(const VulkanOptions& options,
                        int width,
                        int height,
                        IBackend* backend = nullptr);

  /*!
   * \brief Whether Qt's application object exists. Qt's GUI thread is the first thread that
   * used Qt, for the whole process: after a threaded host made it, no host can run unthreaded.
   */
  bool HasApplication() const;

  /*!
   * \brief Name the directory of a converted skin: one QML file per window,
   * named after the window's XML file, and the QML modules they import.
   * \param nativeDir the directory of the native windows; <dir>/native if empty
   */
  void SetSkinDir(const std::string& dir, const std::string& nativeDir = {});

  /*!
   * \brief Render at a new output size. Windows opened before keep their old placement; destroy
   * and open them again.
   * \return true if the size changed
   */
  bool Resize(int width, int height);

  //! \param name the window's XML file name without its extension, e.g. "Home"
  bool HasWindow(const std::string& name) const;

  /*!
   * \brief Create the window's scene; it starts its open animation. A native window kept alive
   * by DestroyWindow() is shown again instead.
   * \param allowNative false: the converted QML, even if there is a native one
   * \return false, with GetError(), if the QML could not be loaded
   */
  bool OpenWindow(int windowId, const std::string& name, bool allowNative = true);

  /*!
   * \brief Make a native window's root ahead of its first OpenWindow(): compiled off this
   * thread, then created a little each frame, and kept hidden until the window opens.
   * \return false if there is nothing to make: the window is open or kept already, another is
   * being made, or it has no native QML
   */
  bool PrepareWindow(int windowId, const std::string& name);
  //! Whether PrepareWindow() is making a window.
  bool IsPreparing() const;

  //! Start the window's close animation. The scene stays until DestroyWindow().
  void CloseWindow(int windowId);
  /*!
   * \brief Take the window out of the scene. A native root with the property keepAlive true is
   * kept, hidden, for the window's next OpenWindow().
   */
  void DestroyWindow(int windowId);
  //! Also the windows kept alive.
  void DestroyAllWindows();

  //! Stacking order of the open windows, bottom first.
  void SetWindowOrder(const std::vector<int>& windowIds);

  //! Load the scene's root item from QML source. \p url names it in error messages.
  bool LoadData(const std::string& qml, const std::string& url);
  bool LoadFile(const std::string& path);

  bool SetRootProperty(const std::string& name, bool value);

  /*!
   * \brief Advance the scene to \p nowMs and render it if it changed.
   *
   * Vulkan: a drawn frame goes into a buffer no CQtUiBuffer holds, preferring one whose
   * readers have finished; with every buffer held the frame is drawn by a later call. The
   * call returns once the frame is complete on the GPU, then AcquireBuffer() gives it.
   * \return true if the texture or a buffer was drawn into
   */
  bool Frame(int64_t nowMs);

  //! True while the scene has running animations, objects being created over several
  //! frames or decoded images waiting for a frame, so the next frame will draw again.
  bool IsAnimating() const;

  //! True while textures or images are being loaded; each one draws a frame when it arrives.
  bool IsLoading() const;

  //! OpenGL ES: premultiplied RGBA, rows bottom first. 0 in Vulkan mode and threaded.
  unsigned int GetTexture() const;

  /*!
   * \brief Vulkan or threaded: the frame drawn last, held until the handle goes (see
   * CQtUiBuffer); empty before the first frame and in unthreaded OpenGL ES mode. Any thread.
   */
  CQtUiBuffer AcquireBuffer() const;

  //! Vulkan or threaded: the device, the buffers' layout and the counters.
  VulkanInfo GetVulkanInfo() const;

  //! For tests, Vulkan: draw the next frame and handle it as if the device had been lost.
  void SimulateDeviceLoss();

  bool SendKey(int qtKey, const std::string& text);

  /*!
   * \brief A window drawn entirely by its QML: <native dir>/<name>.qml, which wins
   * over <skin dir>/<name>.qml. HasWindow() is true for both kinds.
   */
  bool IsNativeWindow(const std::string& name) const;

  /*!
   * \brief Whether native windows win over converted ones of the same name (the default). Takes
   * effect for windows opened afterwards; destroy the open ones first.
   */
  void SetNativeWindowsEnabled(bool enabled);

  /*!
   * \brief True while the window's root runs its own open or close transition (its property
   * busy). Threaded, as it was when the last Frame() ended.
   */
  bool IsWindowBusy(int windowId) const;
  //! Whether the native window's root answers moves itself, ahead of the main loop (its
  //! property earlyKeys).
  bool TakesEarlyKeys(int windowId) const;
  //! Whether the native window takes keys and Qt's focus (its property takesKeys, true when it
  //! has none). One that does not leaves both with the window under it; Kodi's own window
  //! handles its keys.
  bool TakesKeys(int windowId) const;

  /*!
   * \brief While presenting: \p work runs on the Qt thread whenever it looks for work,
   * between rendezvous; WakeEarly() makes it look. Empty for none.
   */
  void SetEarlyWork(std::function<void()> work);
  //! Any thread.
  void WakeEarly();
  //! Returns once the Qt thread has finished what it was doing (the early work).
  void Sync();

  /*!
   * \brief The window that gets SendAction(); its root gets active focus if it is a
   * native window. Opening a native window makes it the input window; 0 for none.
   */
  void SetInputWindow(int windowId);
  int GetInputWindow() const;

  /*!
   * \brief Hand an action to the input window.
   * \param key a navigation key, sent as a Qt key event to the focused item; NavKey::None
   * offers the action to the singleton Kodi's actionTriggered signal instead
   * \param id, name the application's action
   * \param repeat the key is held
   * \param holdTime how long it has been held, in ms; Kodi.holdTime while it is delivered
   * \param text the character typed, for an action of a typed key
   * \param early answered ahead of the application's main loop: Kodi.answeringEarly
   * \return true if the scene accepted the action; else the application handles it
   */
  bool SendAction(NavKey key,
                  int id,
                  const std::string& name,
                  bool repeat = false,
                  unsigned int holdTime = 0,
                  const std::string& text = {},
                  bool early = false);

  //! Kodi.keyArrived for a key that a window not drawn here takes; any thread.
  void KeyArrived() const;

  /*!
   * \brief Lay the scene out in units of output pixels / ratio: windows see a
   * (width / ratio) x (height / ratio) scene, rendered at the output's resolution.
   * The default is 1.
   */
  void SetDevicePixelRatio(double ratio);

  //! The last error; in Vulkan mode also a device loss, which the host recovers from itself.
  std::string GetError() const;

  /*!
   * \brief Threaded: from now on the Qt thread draws pages on its own, one per presentation
   * the presenter offers while the scene changes, its animations timed by the presentations.
   * Frame() then only brings the scene up to date with the application, and returns whether
   * pages were published since the last call. \p presenter must outlive StopPresenting().
   */
  bool StartPresenting(IPagePresenter* presenter);
  void StopPresenting();
  //! Any thread: the presenter has taken, or dropped untaken, the oldest page it holds.
  void PageTaken();
  /*!
   * \brief Any thread: whether a published page was shown, \p late or not, or dropped; pages
   * are decided in the order they were published. The page drawn for \p targetNs was shown at
   * \p shownNs; the next pages are drawn for presentations it leaves free. A page not shown
   * because the presenter \p refused it, as at a park, is not counted as dropped; one late or
   * not shown while the display is \p settling after a mode commit is counted as neither.
   */
  void PageShown(bool shown,
                 bool late = false,
                 int64_t targetNs = 0,
                 int64_t shownNs = 0,
                 bool refused = false,
                 bool settling = false);
  PresentInfo GetPresentInfo() const;
  TextureInfo GetTextureInfo();
#ifdef HAVE_DEBUG_TOOLS
  //! Debug: collections of the JS heap the host has started while still.
  int CollectionsStarted() const;
#endif

private:
  IBackend* StartThread(IBackend* backend);

  struct Impl;
  std::unique_ptr<CQtUiThread> m_thread;
  std::unique_ptr<IBackend> m_served;
  std::unique_ptr<Impl> m_impl;
};

} // namespace KODI::QTUI

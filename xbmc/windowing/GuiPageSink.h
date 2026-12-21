/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace KODI::WINDOWING
{

/*!
 * \brief Shows whole GUI pages drawn outside the main loop into dma-bufs, without the main loop
 *
 * A window system that presents the GUI from a thread of its own offers it. While it accepts
 * pages, they replace what the main loop would draw: the main loop then presents nothing.
 */
class IGuiPageSink
{
public:
  struct Plane
  {
    int fd{-1}; //!< valid while the page's hold lives
    uint32_t offset{0};
    uint32_t stride{0};
  };

  struct Page
  {
    //! The same for the same buffer and never used again for another: the sink keeps what it
    //! made of the buffer by it.
    uint64_t bufferId{0};
    uint32_t width{0};
    uint32_t height{0};
    uint32_t format{0}; //!< DRM fourcc; its alpha is not blended with anything
    uint64_t modifier{0};
    uint32_t planeCount{0};
    Plane planes[4];
    int fenceFd{-1}; //!< signals once the page is drawn, or -1; the sink closes it
    //! The vertical blank it is drawn for (CLOCK_MONOTONIC ns): it is not shown before it.
    int64_t targetNs{0};
    //! Transparent everywhere.
    bool empty{false};
    //! Released once nothing may read the page any more (the display or the video engine).
    std::shared_ptr<void> hold;
    //! The page is being shown: the next one can be published. Any thread.
    std::function<void()> taken;
    //! Whether the page was shown, at the vertical blank \p shownNs, or dropped. Any thread.
    std::function<void(bool shown, int64_t shownNs)> decided;
  };

  virtual ~IGuiPageSink() = default;

  //! The layouts the GUI plane scans \p format out in.
  virtual std::vector<uint64_t> ScanoutModifiers(uint32_t format) = 0;

  /*!
   * \brief Main thread: pages of \p width x \p height published from now on are shown, and the
   * main loop presents nothing.
   * \return false if they cannot be now
   */
  virtual bool OpenPages(uint32_t width, uint32_t height) = 0;

  //! Still open: the window system closes on its own when it needs the main loop's pages again.
  virtual bool PagesOpen() = 0;

  /*!
   * \brief Any thread: the vertical blank a page published now is shown at first
   * (CLOCK_MONOTONIC ns), and the refresh period.
   * \return false if not known
   */
  virtual bool NextPageTime(int64_t& timeNs, int64_t& periodNs) = 0;

  //! Any thread: when the last commit that changed the display's mode returned
  //! (CLOCK_MONOTONIC ns), or 0.
  virtual int64_t ModeCommittedNs() { return 0; }

  /*!
   * \brief Any thread: show \p page after the pages published before it, at its target or as
   * soon after as possible; a late page is dropped when the one after it is due and drawn.
   * \return false if it is not taken (closed): then none of its callbacks is called
   */
  virtual bool PublishPage(Page page) = 0;

  /*!
   * \brief Main thread: the main loop presents again. Pages not yet taken are dropped; once this
   * returns, no callback of a published page is called any more.
   */
  virtual void ClosePages() = 0;
};

} // namespace KODI::WINDOWING

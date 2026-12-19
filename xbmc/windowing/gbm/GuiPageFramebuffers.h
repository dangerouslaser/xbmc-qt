/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "windowing/GuiPageSink.h"

#include <cstdint>
#include <vector>

namespace KODI::WINDOWING::GBM
{

/*!
 * \brief The framebuffers of the GUI pages drawn outside the main loop, by buffer
 *
 * They are made on an open file of the card of its own: the buffers' handles there are not the
 * ones the GPU drivers of the process hold for the same buffers. Closing it removes them all.
 */
class CGuiPageFramebuffers
{
public:
  explicit CGuiPageFramebuffers(int drmFd);
  ~CGuiPageFramebuffers();
  CGuiPageFramebuffers(const CGuiPageFramebuffers&) = delete;
  CGuiPageFramebuffers& operator=(const CGuiPageFramebuffers&) = delete;

  /*!
   * \brief The framebuffer of the page's buffer, made the first time. Others not used lately
   * are removed, but never \p onScreen.
   * \return 0 if it cannot be made
   */
  uint32_t Get(const IGuiPageSink::Page& page, uint64_t onScreen);

private:
  struct Entry
  {
    uint64_t bufferId;
    uint32_t fbId;
    uint64_t used;
  };
  int m_fd{-1};
  uint64_t m_uses{0};
  std::vector<Entry> m_entries;
};

} // namespace KODI::WINDOWING::GBM

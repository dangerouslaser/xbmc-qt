/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "GuiPageFramebuffers.h"

#include "utils/log.h"

#include <algorithm>
#include <cerrno>
#include <cstring>

#include <drm_fourcc.h>
#include <fcntl.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

using namespace KODI::WINDOWING::GBM;

namespace
{
// A pool of buffers is at most 8.
constexpr size_t MAX_FRAMEBUFFERS = 12;
} // namespace

CGuiPageFramebuffers::CGuiPageFramebuffers(int drmFd)
{
  if (char* node = drmGetDeviceNameFromFd2(drmFd))
  {
    m_fd = open(node, O_RDWR | O_CLOEXEC);
    if (m_fd < 0)
      CLog::Log(LOGERROR, "GUI pages: cannot open {}: {}", node, std::strerror(errno));
    free(node);
  }
}

CGuiPageFramebuffers::~CGuiPageFramebuffers()
{
  if (m_fd >= 0)
    close(m_fd);
}

uint32_t CGuiPageFramebuffers::Get(const IGuiPageSink::Page& page, uint64_t onScreen)
{
  if (m_fd < 0)
    return 0;
  ++m_uses;
  if (const auto it = std::ranges::find(m_entries, page.bufferId, &Entry::bufferId);
      it != m_entries.end())
  {
    it->used = m_uses;
    return it->fbId;
  }

  while (m_entries.size() >= MAX_FRAMEBUFFERS)
  {
    auto oldest = m_entries.end();
    for (auto it = m_entries.begin(); it != m_entries.end(); ++it)
      if (it->bufferId != onScreen && (oldest == m_entries.end() || it->used < oldest->used))
        oldest = it;
    if (oldest == m_entries.end())
      break;
    drmModeRmFB(m_fd, oldest->fbId);
    m_entries.erase(oldest);
  }

  uint32_t handles[4]{};
  uint32_t pitches[4]{};
  uint32_t offsets[4]{};
  uint64_t modifiers[4]{};
  bool imported = page.planeCount >= 1 && page.planeCount <= 4;
  for (uint32_t i = 0; imported && i < page.planeCount; ++i)
  {
    imported = drmPrimeFDToHandle(m_fd, page.planes[i].fd, &handles[i]) == 0;
    pitches[i] = page.planes[i].stride;
    offsets[i] = page.planes[i].offset;
    modifiers[i] = page.modifier;
  }
  // The planes of a buffer share its handle.
  uint32_t fbId = 0;
  const int error =
      imported ? drmModeAddFB2WithModifiers(m_fd, page.width, page.height, page.format, handles,
                                            pitches, offsets, modifiers, &fbId,
                                            DRM_MODE_FB_MODIFIERS)
               : -1;
  const int savedErrno = errno;
  for (uint32_t i = 0; i < page.planeCount && i < 4; ++i)
  {
    if (handles[i] && std::find(handles, handles + i, handles[i]) == handles + i)
      drmCloseBufferHandle(m_fd, handles[i]);
  }
  if (error)
  {
    CLog::Log(LOGERROR, "GUI pages: no framebuffer for a {}x{} buffer, modifier {:#x}: {}",
              page.width, page.height, page.modifier,
              imported ? std::strerror(savedErrno) : "its planes cannot be imported");
    return 0;
  }
  m_entries.push_back({page.bufferId, fbId, m_uses});
  return fbId;
}

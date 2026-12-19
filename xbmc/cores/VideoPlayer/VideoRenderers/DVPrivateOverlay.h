/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <cstdint>
#include <cstring>

struct DVPrivateOverlay
{
  static constexpr unsigned kMaxPlanes = 4;
  unsigned texture{0};
  unsigned flipY{0};
  uint64_t revision{0};      // nonzero: trusted to name the contents (DV_PRIVATE_GUI_REVISION=1)
  // Counts every time GL may have drawn into the texture (its framebuffer was bound for a
  // GUI pass, cleared or not) and every replacement of its storage: an equal count is the
  // same pixels in the same buffer. Not a judgement of what the GUI drew.
  uint64_t writes{0};
  double rgbToLms[9]{};
  double whiteNits{203.0};
  // The texture's storage as a dmabuf (Kodi's GUI framebuffer shared with the Vulkan
  // engine), or -1: the engine reads it in place. All its planes are in this one buffer
  // (a compressed layout has its metadata in the planes after the first).
  int dmabufFd{-1};
  uint32_t dmabufFormat{0}, dmabufPlanes{0};
  uint32_t dmabufStrides[kMaxPlanes]{}, dmabufOffsets[kMaxPlanes]{};
  uint64_t dmabufModifier{0};
  bool SameContents(const DVPrivateOverlay& other) const
  {
    return revision && revision == other.revision && texture == other.texture &&
           flipY == other.flipY && whiteNits == other.whiteNits &&
           std::memcmp(rgbToLms, other.rgbToLms, sizeof(rgbToLms)) == 0;
  }
  bool SameBuffer(const DVPrivateOverlay& other) const
  {
    return dmabufFd == other.dmabufFd && dmabufFormat == other.dmabufFormat &&
           dmabufPlanes == other.dmabufPlanes && dmabufModifier == other.dmabufModifier &&
           std::memcmp(dmabufStrides, other.dmabufStrides, sizeof(dmabufStrides)) == 0 &&
           std::memcmp(dmabufOffsets, other.dmabufOffsets, sizeof(dmabufOffsets)) == 0;
  }
};

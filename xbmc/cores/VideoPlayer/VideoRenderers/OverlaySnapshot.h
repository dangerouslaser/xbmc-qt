/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "OverlayRendererUtil.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace OVERLAY
{

//! What a shown subtitle looks like, made once for each change, for a renderer other than
//! the overlay renderer's own.
struct SSubtitleContent
{
  //! Text: alpha atlases with coloured quads, in pixels of a frame of width x height.
  std::vector<SQuads> pages;
  //! An image: width x height premultiplied pixels, PIXEL_*SHIFT packed.
  std::vector<uint32_t> rgba;
  int width{0};
  int height{0};
};

//! A subtitle placed on the screen, in pixels of the GUI's resolution.
struct SSubtitlePlaced
{
  std::shared_ptr<const SSubtitleContent> content;
  //! An image: its rectangle. Text: where the frame's origin is and how large one of its
  //! pixels is.
  float x{0};
  float y{0};
  float width{0};
  float height{0};
};

struct SSubtitleFrame
{
  std::vector<SSubtitlePlaced> items;
};

} // namespace OVERLAY

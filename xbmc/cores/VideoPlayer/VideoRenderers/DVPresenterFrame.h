/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "DVBridgeGLES.h"
#include "cores/VideoPlayer/Buffers/VideoBuffer.h"
#include "cores/VideoPlayer/DVDCodecs/Video/DVMetadataBuffer.h"

#include <memory>

struct AVFrame;

//! A video frame for the window's presenter thread (KODI_PRESENT_THREAD), held until it is done.
struct DVPresenterFrame
{
  DVPresenterFrame() = default;
  DVPresenterFrame(const DVPresenterFrame&) = delete;
  DVPresenterFrame& operator=(const DVPresenterFrame&) = delete;
  ~DVPresenterFrame()
  {
    if (layer.vaOwner)
      layer.vaOwner->Release();
  }

  //! vaOwner is acquired for this frame
  CDVBridgeGLES::Layer layer{};
  std::shared_ptr<AVFrame> enhancement;
  CDVMetadataBuffer metadata;
};

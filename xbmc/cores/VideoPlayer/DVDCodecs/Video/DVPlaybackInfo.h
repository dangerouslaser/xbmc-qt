/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <atomic>
#include <string>

// The render thread publishes one coherent snapshot only after presentation.
// This is output telemetry, never a source-format or TV certification flag.
struct CDVPlaybackInfo
{
  enum : unsigned { HDMI = 1, FEL = 2, CM4 = 4, HDR10 = 8, SDR = 16, BT2020 = 32 };
  // The engine enlarged the picture (Picture upscaling), with FSR 1 or FSR 1 and RCAS (else
  // bilinear).
  enum : unsigned { ENLARGED = 64, FSR1 = 128, RCAS = 256 };
  inline static std::atomic<unsigned> presented{0};
  // The engine's last picture: 0, or ENLARGED and its method (DVPrivateVulkan).
  inline static std::atomic<unsigned> upscaler{0};

  static std::string Detail(std::string source, unsigned output)
  {
    if (!(output & (HDMI | HDR10 | SDR)))
      return source;
    if ((output & FEL) && source.find("FEL") == std::string::npos)
      source += " FEL";
    // (the SDR conversion reads no trims: no content mapping version to name)
    if (output & SDR)
      return source + " · SDR output";
    source += (output & CM4) ? " · CM4" : " · CM2.9";
    return source + ((output & HDR10) ? " · HDR10 output" : " · HDMI DV");
  }
};

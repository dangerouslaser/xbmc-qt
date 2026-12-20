/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

/* What of a picture the Vulkan engine shows, and how (dvvk_set_view): the
 * part of the decoded picture the destination rectangle shows (x, y, width,
 * height in its pixels; width 0: the whole picture), brightness and contrast
 * as Kodi's GLES renderer applies them (0 and 1: unchanged), and the upscaler
 * Kodi's scaling method maps to (a DVVK_SCALER_*, or -1: the YBLOD upscaler
 * settings). */
struct DVPictureView
{
  float crop[4]{};
  float brightness{0.0f};
  float contrast{1.0f};
  int scaler{-1};
  // None of the picture is shown (DVVK_FRAME_NO_PICTURE): the geometry stays its last place.
  bool noPicture{false};

  bool Cropped() const { return crop[2] > 0.0f && crop[3] > 0.0f; }
  bool operator==(const DVPictureView&) const = default;
};

/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <cstddef>
#include <cstring>
extern "C"
{
#include <libavutil/dovi_meta.h>
}

inline bool DVPrivateLayerGeometryMatches(const void* data, size_t size,
                                         unsigned width, unsigned height,
                                         int enhancementWidth, int enhancementHeight)
{
  if (!data || size < sizeof(AVDOVIMetadata) || !width || !height)
    return false;
  AVDOVIMetadata metadata;
  std::memcpy(&metadata, data, sizeof(metadata));
  if (metadata.header_offset < sizeof(metadata) || metadata.header_offset > size ||
      sizeof(AVDOVIRpuDataHeader) > size - metadata.header_offset)
    return false;
  AVDOVIRpuDataHeader header;
  std::memcpy(&header, static_cast<const unsigned char*>(data) + metadata.header_offset,
              sizeof(header));
  if (header.el_spatial_resampling_filter_flag > 1 ||
      enhancementWidth <= 0 || enhancementHeight <= 0)
    return false;
  const unsigned scale = header.el_spatial_resampling_filter_flag ? 2 : 1;
  return width % scale == 0 && height % scale == 0 &&
         static_cast<unsigned>(enhancementWidth) == width / scale &&
         static_cast<unsigned>(enhancementHeight) == height / scale;
}

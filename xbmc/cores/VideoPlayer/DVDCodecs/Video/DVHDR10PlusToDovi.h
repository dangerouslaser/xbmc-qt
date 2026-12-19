/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

#include "utils/log.h"

#include <dlfcn.h>

#include <cstdlib>
#include <mutex>

#include <dv-engine-vk/dv_engine_vk.h>

/*!
 * HDR10+ -> Dolby Vision (YBLOD 0.4.0 F): the Vulkan engine library's
 * dvvk_hdr10plus_to_dovi (optional symbol, no engine instance needed) turns a
 * picture's HDR10+ (AV_FRAME_DATA_DYNAMIC_HDR_PLUS) into the Profile 8.1
 * AVDOVIMetadata the engine takes with an HDR10 base layer. The decoder calls
 * it for each picture, so the result travels with the picture exactly as a
 * Dolby Vision picture's AVDOVIMetadata does (VideoPicture::doviMetadata).
 *
 * For the SDR output the same goes for every HDR video without Dolby Vision: an HDR10+
 * picture's metadata is this one, and a picture with static metadata only (HDR10, HLG) gets
 * dvvk_hdr10_to_dovi's (no L1).
 */
namespace DVHDR10PlusToDovi
{
using Convert = decltype(&dvvk_hdr10plus_to_dovi);
// A video with static metadata only (HDR10, HLG), for the SDR output: dvvk_hdr10_to_dovi.
using ConvertStatic = decltype(&dvvk_hdr10_to_dovi);
// An SDR video, for the engine's SDR output (DVBRIDGE::EngineSDROutput): dvvk_sdr_to_dovi.
using ConvertSDR = decltype(&dvvk_sdr_to_dovi);

struct Functions
{
  Convert convert{nullptr};
  ConvertStatic convertStatic{nullptr};
  ConvertSDR convertSDR{nullptr};
  // dvvk_hdr10_flags: DVVK_HDR10_SOURCE, an HDR10 video's own signal (EngineHDR10Output).
  uint32_t hdr10Flags{0};
};

//! The library's converters, each nullptr without it (no library, another ABI, or an engine
//! without that one).
inline const Functions& Library()
{
  static std::once_flag probed;
  static Functions functions;
  std::call_once(probed, [] {
    const char* library = std::getenv("DV_VULKAN_ENGINE_LIBRARY");
    if (!library || !library[0])
      library = DVVK_LIBRARY;
    // Kept loaded for the life of Kodi (the engine instances dlopen it again).
    void* handle = dlopen(library, RTLD_NOW | RTLD_LOCAL);
    if (!handle)
      return;
    auto abi = reinterpret_cast<uint32_t (*)()>(dlsym(handle, "dvvk_abi_version"));
    if (abi && abi() == DVVK_ABI_VERSION)
    {
      functions.convert = reinterpret_cast<Convert>(dlsym(handle, "dvvk_hdr10plus_to_dovi"));
      functions.convertStatic =
          reinterpret_cast<ConvertStatic>(dlsym(handle, "dvvk_hdr10_to_dovi"));
      functions.convertSDR = reinterpret_cast<ConvertSDR>(dlsym(handle, "dvvk_sdr_to_dovi"));
      if (auto flags = reinterpret_cast<uint32_t (*)()>(dlsym(handle, "dvvk_hdr10_flags")))
        functions.hdr10Flags = flags();
    }
    if (!functions.convert && !functions.convertStatic)
      dlclose(handle);
    CLog::Log(LOGINFO, "Vulkan engine {}: HDR10+ to Dolby Vision {}, HDR10 and HLG metadata {}, "
              "SDR video metadata {}, HDR10 flags {:#x}",
              library, functions.convert ? "available" : "not available",
              functions.convertStatic ? "available" : "not available",
              functions.convertSDR ? "available" : "not available", functions.hdr10Flags);
  });
  return functions;
}

inline Convert Function()
{
  return Library().convert;
}

inline ConvertStatic StaticFunction()
{
  return Library().convertStatic;
}

inline ConvertSDR SDRFunction()
{
  return Library().convertSDR;
}

inline bool Available()
{
  return Function() != nullptr;
}
} // namespace DVHDR10PlusToDovi

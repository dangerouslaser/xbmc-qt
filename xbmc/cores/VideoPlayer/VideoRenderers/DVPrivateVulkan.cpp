/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "DVPrivateVulkan.h"
#include "ServiceBroker.h"
#include "cores/VideoPlayer/DVDCodecs/Video/DVOutputSettings.h"
#include "cores/VideoPlayer/DVDCodecs/Video/DVPlaybackInfo.h"
#include "dialogs/GUIDialogKaiToast.h"
#include "messaging/ApplicationMessenger.h"
#include "resources/LocalizeStrings.h"
#include "resources/ResourcesComponent.h"
#include "utils/StringUtils.h"
#include "utils/log.h"
#include "windowing/gbm/WinSystemGbm.h"
#include <GLES3/gl3.h>
#include <drm_fourcc.h>
#include <dlfcn.h>
#include <unistd.h>
#include <xf86drm.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <tuple>

namespace
{
// Its library is missing or of another ABI, or it failed to start for three
// titles: Dolby Vision titles play as plain base-layer video until Kodi restarts.
std::atomic<bool> engineFailed{false};
std::atomic<bool> failureReported{false};
// A title whose engine did not start plays without it: 1 from the failure
// until that title's restart has configured its output, 2 while it plays.
std::atomic<int> titleWithout{0};
std::atomic<unsigned> startFailures{0};
constexpr unsigned kStartFailureLimit = 3;

void ReportUnavailable(const char* reason)
{
  engineFailed = true;
  if (failureReported.exchange(true))
    return;
  CLog::Log(LOGERROR, "Dolby Vision: the Vulkan engine is not available ({}); Dolby Vision titles "
            "play as plain base-layer video until Kodi restarts", reason);
  auto& strings = CServiceBroker::GetResourcesComponent().GetLocalizeStrings();
  CGUIDialogKaiToast::QueueNotification(CGUIDialogKaiToast::Error, strings.Get(45010),
                                        strings.Get(45100));
}

bool EnvIs(const char* name, const char* value)
{
  const char* current = std::getenv(name);
  return current && std::strcmp(current, value) == 0;
}

unsigned EnvNumber(const char* name, unsigned fallback, unsigned limit)
{
  const char* value = std::getenv(name);
  if (!value || !value[0]) return fallback;
  char* end = nullptr;
  const unsigned long number = std::strtoul(value, &end, 10);
  if (*end || number > limit)
  {
    CLog::Log(LOGWARNING, "Vulkan engine: {}={} is not 0-{}; using {}", name, value, limit, fallback);
    return fallback;
  }
  return static_cast<unsigned>(number);
}

// CroqueMr's optional CM2.9 -> CM4.0 metadata and L2 trim removal
// (dvvk_plan_in.dm_options): DV_VULKAN_CM4 off, no-l2, always, auto, auto2;
// DV_VULKAN_CM4_TRIGGER (auto) source, 1000, 2000, 4000, 10000;
// DV_VULKAN_CM4_HEADROOM (auto2) 0-50 %; DV_VULKAN_TV_PEAK in nits (0: the
// TV's EDID); DV_VULKAN_NO_L2=1. Metadata only: no pixel changes.
// Settings > Player > Dolby Vision > Dolby Vision metadata "CM4.0 auto" is
// auto2 (L1 max within the TV's peak plus the headroom); without a known TV
// peak it is auto with a 1000-nit trigger (mastered at up to 1000 nits).
uint32_t DmOptions()
{
  static const char* const modes[] = {"off", "no-l2", "always", "auto", "auto2"};
  static const char* const triggers[] = {"source", "1000", "2000", "4000", "10000"};
  const char* mode = std::getenv("DV_VULKAN_CM4");
  const char* trigger = std::getenv("DV_VULKAN_CM4_TRIGGER");
  unsigned m = 0, t = 0;
  if (mode && mode[0])
  {
    while (m < 5 && std::strcmp(mode, modes[m]) != 0) ++m;
    if (m == 5)
    {
      CLog::Log(LOGWARNING, "Vulkan engine: DV_VULKAN_CM4={} is not off, no-l2, always, auto or auto2; off", mode);
      m = 0;
    }
  }
  if (trigger && trigger[0])
  {
    while (t < 5 && std::strcmp(trigger, triggers[t]) != 0) ++t;
    if (t == 5)
    {
      CLog::Log(LOGWARNING, "Vulkan engine: DV_VULKAN_CM4_TRIGGER={} is not source, 1000, 2000, 4000 or 10000; source",
                trigger);
      t = 0;
    }
  }
  const unsigned headroom = EnvNumber("DV_VULKAN_CM4_HEADROOM", 20, 50);
  unsigned peak = EnvNumber("DV_VULKAN_TV_PEAK", 0, 10000);
  if (!peak && (m == DVVK_CM4_AUTO2 || (m == DVVK_CM4_AUTO && t == 0)))
  {
    const auto* window = dynamic_cast<const KODI::WINDOWING::GBM::CWinSystemGbm*>(
        CServiceBroker::GetWinSystem());
    peak = window ? window->DisplayPeakNits() : 0;
    if (peak)
      CLog::Log(LOGINFO, "Vulkan engine CM4: TV peak {} nits from the TV's EDID", peak);
    else if (m == DVVK_CM4_AUTO2)
    {
      m = DVVK_CM4_AUTO;
      t = 1; // 1000 nits
      CLog::Log(LOGINFO, "Vulkan engine CM4: no TV peak (setting or EDID); auto by the mastering peak (1000 nits)");
    }
  }
  const bool noL2 = EnvIs("DV_VULKAN_NO_L2", "1");
  if (!m && !noL2) return 0;   // the stream's metadata as is
  return DVVK_DM_OPTIONS(m, t, headroom, noL2, peak);
}
} // namespace

bool CDVPrivateVulkan::Usable()
{
  if (engineFailed || titleWithout.load() != 0)
    return false;
  // The library loads and is the ABI Kodi was built with (checked once).
  static std::once_flag probed;
  std::call_once(probed, [] {
    const char* library = std::getenv("DV_VULKAN_ENGINE_LIBRARY");
    if (!library || !library[0]) library = DVVK_LIBRARY;
    void* handle = dlopen(library, RTLD_NOW | RTLD_LOCAL);
    if (!handle)
    {
      CLog::Log(LOGERROR, "Vulkan engine load failed: {}", dlerror());
      ReportUnavailable("library not loaded");
      return;
    }
    auto abi = reinterpret_cast<uint32_t (*)()>(dlsym(handle, "dvvk_abi_version"));
    const uint32_t version = abi ? abi() : 0;
    dlclose(handle);
    if (version != DVVK_ABI_VERSION)
    {
      CLog::Log(LOGERROR, "Vulkan engine {}: ABI {}, Kodi needs {}", library, version, DVVK_ABI_VERSION);
      ReportUnavailable("library ABI mismatch");
    }
  });
  return !engineFailed;
}

void CDVPrivateVulkan::StartFailed()
{
  // A cause that passes (memory, a GPU reset) must not cost Dolby Vision for
  // the rest of the Kodi run; one that stays must not restart every title.
  const unsigned failures = ++startFailures;
  if (failures >= kStartFailureLimit)
    ReportUnavailable("the engine did not start");
  else
    CLog::Log(LOGERROR, "Dolby Vision: the Vulkan engine did not start ({} of {}); this video plays as "
              "plain base-layer video, the next one tries again", failures, kStartFailureLimit);
  titleWithout = 1;
  // The title that tried it starts again where it was, as plain playback.
  DVBRIDGE::RestartForOutput();
}

void CDVPrivateVulkan::TitleRefused(unsigned pictures)
{
  int none = 0;
  if (!titleWithout.compare_exchange_strong(none, 1))
    return;
  CLog::Log(LOGWARNING, "Dolby Vision: the Vulkan engine does not take this video's pictures ({} in a "
            "row); it plays as plain base-layer video from here, the next one tries again", pictures);
  DVBRIDGE::RestartForOutput();
}

void CDVPrivateVulkan::TitleDeclined(const char* reason)
{
  int none = 0;
  if (!titleWithout.compare_exchange_strong(none, 1))
    return;
  CLog::Log(LOGINFO, "Engine video: {}; this title plays through Kodi's renderer from here, "
            "the next one tries the engine again", reason);
  DVBRIDGE::RestartForOutput();
}

void CDVPrivateVulkan::VideoConfigured()
{
  int restarting = 1;
  titleWithout.compare_exchange_strong(restarting, 2);
}

void CDVPrivateVulkan::PlaybackIdle()
{
  int playing = 2;
  titleWithout.compare_exchange_strong(playing, 0);
}

bool CDVPrivateVulkan::HasHDR10()
{
  static std::once_flag probed;
  static bool has = false;
  if (!Usable())
    return false;
  std::call_once(probed, [] {
    const char* library = std::getenv("DV_VULKAN_ENGINE_LIBRARY");
    if (!library || !library[0]) library = DVVK_LIBRARY;
    void* handle = dlopen(library, RTLD_NOW | RTLD_LOCAL);
    if (!handle)
      return;
    has = dlsym(handle, "dvvk_set_output_mode") && dlsym(handle, "dvvk_output_signal");
    dlclose(handle);
    CLog::Log(LOGINFO, "Vulkan engine {}: HDR10 output {}", library, has ? "available" : "not available");
  });
  return has;
}

bool CDVPrivateVulkan::HasHDR10Plus()
{
  static std::once_flag probed;
  static bool has = false;
  if (!HasHDR10())
    return false;
  std::call_once(probed, [] {
    const char* library = std::getenv("DV_VULKAN_ENGINE_LIBRARY");
    if (!library || !library[0]) library = DVVK_LIBRARY;
    void* handle = dlopen(library, RTLD_NOW | RTLD_LOCAL);
    if (!handle)
      return;
    has = dlsym(handle, "dvvk_hdr10plus_packet") != nullptr;
    dlclose(handle);
    CLog::Log(LOGINFO, "Vulkan engine {}: HDR10+ output {}", library, has ? "available" : "not available");
  });
  return has;
}

bool CDVPrivateVulkan::HasSDR()
{
  static std::once_flag probed;
  static bool has = false;
  if (!HasHDR10())
    return false;
  std::call_once(probed, [] {
    const char* library = std::getenv("DV_VULKAN_ENGINE_LIBRARY");
    if (!library || !library[0]) library = DVVK_LIBRARY;
    void* handle = dlopen(library, RTLD_NOW | RTLD_LOCAL);
    if (!handle)
      return;
    auto modes = reinterpret_cast<decltype(&dvvk_output_modes)>(dlsym(handle, "dvvk_output_modes"));
    has = modes && (modes() & (1u << DVVK_OUTPUT_SDR)) && dlsym(handle, "dvvk_create_canvas");
    dlclose(handle);
    CLog::Log(LOGINFO, "Vulkan engine {}: SDR output {}", library, has ? "available" : "not available");
  });
  return has;
}

uint32_t CDVPrivateVulkan::SDRFlags()
{
  static std::once_flag probed;
  static uint32_t flags = 0;
  if (!HasSDR())
    return 0;
  std::call_once(probed, [] {
    const char* library = std::getenv("DV_VULKAN_ENGINE_LIBRARY");
    if (!library || !library[0]) library = DVVK_LIBRARY;
    void* handle = dlopen(library, RTLD_NOW | RTLD_LOCAL);
    if (!handle)
      return;
    // (a library from before CroqueMr's CB1 targets has no dvvk_sdr_flags)
    auto sdrFlags = reinterpret_cast<decltype(&dvvk_sdr_flags)>(dlsym(handle, "dvvk_sdr_flags"));
    flags = sdrFlags ? sdrFlags()
                     : DVVK_SDR_GAMMA22 | DVVK_SDR_LIMITED | DVVK_SDR_NO_DITHER | DVVK_SDR_HLG;
    dlclose(handle);
    CLog::Log(LOGINFO, "Vulkan engine {}: SDR display flags {:#x}", library, flags);
  });
  return flags;
}

uint32_t CDVPrivateVulkan::FrameFlags()
{
  static std::once_flag probed;
  static uint32_t flags = DVVK_FRAME_AUTO_OVERLAY | DVVK_FRAME_DESKTOP | DVVK_FRAME_LEAN;
  std::call_once(probed, [] {
    const char* library = std::getenv("DV_VULKAN_ENGINE_LIBRARY");
    if (!library || !library[0]) library = DVVK_LIBRARY;
    void* handle = dlopen(library, RTLD_NOW | RTLD_LOCAL);
    if (!handle)
      return;
    auto frameFlags = reinterpret_cast<uint32_t (*)()>(dlsym(handle, "dvvk_frame_flags"));
    if (frameFlags)
      flags = frameFlags();
    dlclose(handle);
    CLog::Log(LOGINFO, "Vulkan engine {}: frame flags {:#x}", library, flags);
  });
  return flags;
}

namespace
{
// SDR output's display (DVVK_OUTPUT_SDR's dvvk_output_mode), from the environment that
// Settings > Player > Dolby Vision and native-dv.env set (DVEngineSettings.h):
//   DV_SDR_TARGET  default (or unset): the display DV_SDR_WHITE, _GAMMA and _BLACK describe;
//                  reference, brightroom: CroqueMr's CB1 presets; custom: DV_SDR_CUSTOM_*
//   DV_SDR_WHITE   the display's white in cd/m2 (203; 100 for a projector)
//   DV_SDR_GAMMA   2.2 for a pure 2.2 power, anything else BT.1886 (gamma 2.4)
//   DV_SDR_RANGE   full or limited; auto (the default) follows Kodi's
//                  "Use limited colour range" (videoscreen.limitedrange)
//   DV_SDR_DITHER  0: rounded codes instead of the dither pattern
//   DV_SDR_BLACK   the display's black in cd/m2 (0: white / 1000)
//   DV_SDR_CUSTOM_WHITE, DV_SDR_CUSTOM_GAMMA, DV_SDR_CUSTOM_BLACK  the custom display's
//                  white (20-500 cd/m2), pure power (1.8-2.8) and black (0-5 cd/m2, 0 a
//                  true zero)
// RANGE and DITHER apply to every display. False: DV_SDR_TARGET names no display, or a
// custom one is out of those ranges; the SDR output is then not offered (SDRDisplayUsable)
// rather than made for another display.
bool SdrDisplay(dvvk_output_mode& mode, std::string& name)
{
  mode = {};
  mode.mode = DVVK_OUTPUT_SDR;
  const char* target = std::getenv("DV_SDR_TARGET");
  const auto power = [&mode](float white, float black, float gamma) {
    mode.flags = DVVK_SDR_POWER | DVVK_SDR_BLACK;
    mode.peak_nits = white;
    mode.min_nits = black;
    mode.reserved[DVVK_SDR_GAMMA_WORD] = static_cast<uint32_t>(std::lround(gamma * 1000.0f));
  };
  if (EnvIs("DV_SDR_TARGET", "reference"))
  {
    power(100.0f, 0.0f, 2.4f);
    name = "Reference";
    return true;
  }
  if (EnvIs("DV_SDR_TARGET", "brightroom"))
  {
    power(200.0f, 0.0f, 2.2f);
    name = "Bright room";
    return true;
  }
  if (EnvIs("DV_SDR_TARGET", "custom"))
  {
    const auto number = [](const char* variable, float fallback) {
      const char* value = std::getenv(variable);
      if (!value || !value[0])
        return fallback;
      char* end = nullptr;
      const float parsed = std::strtof(value, &end);
      return *end ? -1.0f : parsed;
    };
    const float white = number("DV_SDR_CUSTOM_WHITE", 100.0f);
    const float gamma = number("DV_SDR_CUSTOM_GAMMA", 2.4f);
    const float black = number("DV_SDR_CUSTOM_BLACK", 0.0f);
    name = StringUtils::Format("Custom (white {:g}, gamma {:g}, black {:g})", white, gamma, black);
    if (!(white >= 20.0f && white <= 500.0f && gamma >= 1.8f && gamma <= 2.8f && black >= 0.0f &&
          black <= 5.0f))
      return false;
    power(white, black, gamma);
    return true;
  }
  name = target && target[0] ? target : "default";
  if (target && target[0] && std::strcmp(target, "default") != 0)
    return false;
  const unsigned white = EnvNumber("DV_SDR_WHITE", 203, 1000);
  mode.peak_nits = white >= 40 ? static_cast<float>(white) : 203.0f;
  if (const char* black = std::getenv("DV_SDR_BLACK"); black && black[0])
  {
    const float nits = std::strtof(black, nullptr);
    if (nits > 0.0f && nits < mode.peak_nits / 20.0f)
      mode.min_nits = nits;
  }
  if (EnvIs("DV_SDR_GAMMA", "2.2"))
    mode.flags |= DVVK_SDR_GAMMA22;
  return true;
}

// hlg: the pictures are a plain HLG video's (DVVK_SDR_HLG); bt2020: the display's primaries
// are BT.2020 (DVVK_SDR_BT2020).
dvvk_output_mode SdrMode(bool hlg, bool bt2020)
{
  dvvk_output_mode mode{};
  std::string name;
  SdrDisplay(mode, name); // (SDRDisplayUsable before the output began)
  auto* window = CServiceBroker::GetWinSystem();
  if (EnvIs("DV_SDR_RANGE", "limited") ||
      (!EnvIs("DV_SDR_RANGE", "full") && window && window->UseLimitedColor()))
    mode.flags |= DVVK_SDR_LIMITED;
  if (EnvIs("DV_SDR_DITHER", "0"))
    mode.flags |= DVVK_SDR_NO_DITHER;
  if (hlg)
    mode.flags |= DVVK_SDR_HLG;
  if (bt2020)
    mode.flags |= DVVK_SDR_BT2020;
  return mode;
}

// An SDR video shown as it is (DVVK_SDR_VIDEO): its codes are the display's, so of the
// display only the range applies; 8-bit samples stay whole codes.
dvvk_output_mode SdrVideoMode(unsigned bits)
{
  dvvk_output_mode mode{};
  mode.mode = DVVK_OUTPUT_SDR;
  mode.flags = DVVK_SDR_VIDEO;
  auto* window = CServiceBroker::GetWinSystem();
  if (EnvIs("DV_SDR_RANGE", "limited") ||
      (!EnvIs("DV_SDR_RANGE", "full") && window && window->UseLimitedColor()))
    mode.flags |= DVVK_SDR_LIMITED;
  if (bits == 8 || EnvIs("DV_SDR_DITHER", "0"))
    mode.flags |= DVVK_SDR_NO_DITHER;
  return mode;
}
} // namespace

namespace
{
// HDR10 Rendering Reference (DVVK_OUTPUT_HDR10 with DVVK_HDR10_TARGET: CroqueMr's CB1 Expert
// recipe to a stated display), from the environment Settings > Player > Dolby Vision sets
// (DVEngineSettings.h):
//   DV_HDR10_TARGET        1: the HDR10 output maps to this display; else (the default) it is the
//                          Master Reference conversion, and nothing below is read
//   DV_HDR10_TARGET_PEAK   the display's peak, 50-10000 cd/m2 (1000)
//   DV_HDR10_TARGET_BLACK  its black, 0-0.5 cd/m2 below the peak (0)
//   DV_HDR10_TARGET_GAMUT  p3 (P3-D65, the default), bt2020 or bt709
// False: not asked for, or (with a log line) values out of range or a library without it; the
// HDR10 output is then the Master Reference conversion, an HDR10 picture all the same.
bool Hdr10Target(dvvk_output_mode& mode, std::string& name)
{
  mode = {};
  if (!EnvIs("DV_HDR10_TARGET", "1"))
    return false;
  const auto number = [](const char* variable, float fallback) {
    const char* value = std::getenv(variable);
    if (!value || !value[0])
      return fallback;
    char* end = nullptr;
    const float parsed = std::strtof(value, &end);
    return *end ? -1.0f : parsed;
  };
  const float peak = number("DV_HDR10_TARGET_PEAK", 1000.0f);
  const float black = number("DV_HDR10_TARGET_BLACK", 0.0f);
  const char* gamut = std::getenv("DV_HDR10_TARGET_GAMUT");
  uint32_t primaries = 0; // (not a gamut: out of range)
  if (!gamut || !gamut[0] || std::strcmp(gamut, "p3") == 0)
    primaries = DVVK_GAMUT_P3D65;
  else if (std::strcmp(gamut, "bt2020") == 0)
    primaries = DVVK_GAMUT_BT2020;
  else if (std::strcmp(gamut, "bt709") == 0)
    primaries = DVVK_GAMUT_BT709;
  static constexpr const char* gamuts[] = {"?", "BT.709", "P3-D65", "BT.2020"};
  name = StringUtils::Format("{:g} nits, black {:.4f}, {}", peak, black, gamuts[primaries]);
  const char* missing =
      !(peak >= 50.0f && peak <= 10000.0f && black >= 0.0f && black <= 0.5f && black < peak &&
        primaries)
          ? "out of range"
      : !(CDVPrivateVulkan::TargetFlags() & DVVK_HDR10_TARGET) ? "this engine library does not take it"
                                                             : nullptr;
  if (missing)
  {
    CLog::Log(LOGERROR, "Vulkan engine: no HDR10 Rendering Reference for the display {} ({}); the "
              "HDR10 output is the Master Reference conversion", name, missing);
    return false;
  }
  mode.mode = DVVK_OUTPUT_HDR10;
  mode.flags = DVVK_HDR10_TARGET;
  mode.peak_nits = peak;
  mode.min_nits = black;
  mode.reserved[DVVK_TARGET_GAMUT_WORD] = primaries;
  return true;
}
} // namespace

bool CDVPrivateVulkan::SDRDisplayUsable()
{
  dvvk_output_mode mode;
  std::string name;
  const bool valid = SdrDisplay(mode, name);
  const uint32_t missing = mode.flags & ~SDRFlags();
  if (valid && !missing)
    return true;
  // Asked often (the settings, the output's choice): said once for each display.
  static std::mutex lock;
  static std::string reported;
  std::lock_guard guard(lock);
  if (reported != name)
  {
    reported = name;
    CLog::Log(LOGERROR, "Vulkan engine: no SDR output for the SDR display {}: {}", name,
              valid ? StringUtils::Format("this engine library does not take it (flags {:#x})",
                                          missing)
                    : std::string("not a display this Kodi knows, or out of range"));
  }
  return false;
}

uint32_t CDVPrivateVulkan::WantedOutputMode() const
{
  // SDR when the window began an SDR output (an ordinary picture, no tunnel).
  if (DVBRIDGE::playbackSDR.load())
    return DVVK_OUTPUT_SDR;
  // Player-led Dolby Vision when the window began it (the tunnel's lldv format).
  if (DVBRIDGE::playbackTunnelLLDV.load())
    return DVVK_OUTPUT_LLDV;
  // HDR10 when the window asks for it (the tunnel's format follows the
  // signal this publishes), HDR10+ when it asks for that too, until a picture
  // could not be represented as HDR10+ (then HDR10 for the rest of the
  // title); otherwise Dolby Vision.
  if (!DVBRIDGE::playbackTunnelHDR10.load())
    return DVVK_OUTPUT_DV;
  return DVBRIDGE::playbackTunnelHDR10Plus.load() && !DVBRIDGE::playbackHDR10PlusFallback.load() &&
                 m_hdr10PlusPacket
             ? DVVK_OUTPUT_HDR10PLUS
             : DVVK_OUTPUT_HDR10;
}

namespace
{
// The engine does not take player-led Dolby Vision for this TV (its library, or the target from
// the TV's VSVDB): not offered again until Kodi restarts, and the title restarts with the
// output the Automatic fallback gives (WinSystemGbmGLESContext DVOutput).
void LLDVRefused(const char* what, int result)
{
  if (DVBRIDGE::lldvUnavailable.exchange(true))
    return;
  CLog::Log(LOGERROR, "Vulkan engine refused player-led Dolby Vision ({}: {}); not offered again "
            "until Kodi restarts, the title restarts with the Automatic fallback's output", what,
            result);
  auto& strings = CServiceBroker::GetResourcesComponent().GetLocalizeStrings();
  CGUIDialogKaiToast::QueueNotification(CGUIDialogKaiToast::Error, strings.Get(45010),
                                        strings.Get(45170));
  DVBRIDGE::RestartForOutput();
}

std::string LLDVTargetName(const DVBRIDGE::LLDVTarget& target)
{
  return StringUtils::Format(
      "{:.0f} nits, black {:.4f}, primaries R {:.4f},{:.4f} G {:.4f},{:.4f} B {:.4f},{:.4f}, "
      "EDID v{}, {}-bit",
      target.peakNits, target.minNits, target.primaries[0][0], target.primaries[0][1],
      target.primaries[1][0], target.primaries[1][1], target.primaries[2][0],
      target.primaries[2][1], target.edidVersion, target.bits);
}
} // namespace

void CDVPrivateVulkan::SelectOutputMode()
{
  const uint32_t want = WantedOutputMode();
  const bool bt2020 = want == DVVK_OUTPUT_SDR && DVBRIDGE::playbackSDRBT2020.load();
  const bool hdr10Source = want == DVVK_OUTPUT_HDR10 && DVBRIDGE::playbackHDR10Source.load();
  const DVBRIDGE::LLDVTarget lldv =
      want == DVVK_OUTPUT_LLDV ? DVBRIDGE::CurrentLLDVTarget() : DVBRIDGE::LLDVTarget{};
  if (want == m_outputMode &&
      (want != DVVK_OUTPUT_SDR || (m_sourceHLG == m_outputHLG && m_sourceSDR == m_outputSDR &&
                                   bt2020 == m_outputBT2020)) &&
      (want != DVVK_OUTPUT_HDR10 || hdr10Source == m_outputHDR10Source) &&
      (want != DVVK_OUTPUT_LLDV || lldv == m_outputLLDV))
    return;
  // (refused: the title is restarting with another output)
  if (want == DVVK_OUTPUT_LLDV && DVBRIDGE::lldvUnavailable.load())
    return;
  if (!m_setOutputMode)
  {
    if (want == DVVK_OUTPUT_LLDV)
      LLDVRefused("no output modes in this library", -2);
    if (want != DVVK_OUTPUT_DV && m_reports < 16)
    {
      ++m_reports;
      CLog::Log(LOGERROR, "Vulkan engine: no HDR10 output in this library; Dolby Vision pictures");
    }
    return;
  }
  dvvk_output_mode mode{};
  mode.mode = want;
  if (want == DVVK_OUTPUT_SDR)
    mode = m_sourceSDR ? SdrVideoMode(m_sourceBits) : SdrMode(m_sourceHLG, bt2020);
  if (want == DVVK_OUTPUT_LLDV)
  {
    // The TV's own primaries before the mode: its black's limit depends on the VSVDB's version.
    dvvk_display_primaries display{};
    display.edid_version = lldv.edidVersion;
    std::memcpy(display.xy, lldv.primaries, sizeof(display.xy));
    const int primaries = m_setDisplayPrimaries ? m_setDisplayPrimaries(m_engine, &display) : -2;
    mode.flags = lldv.bits == 10 ? static_cast<uint32_t>(DVVK_LLDV_10BIT) : 0u;
    mode.peak_nits = lldv.peakNits;
    mode.min_nits = lldv.minNits;
    const int result = primaries != 0 ? primaries : m_setOutputMode(m_engine, &mode);
    if (result != 0)
    {
      // (the frames fail until the title restarts: no picture of another kind is sent)
      LLDVRefused(primaries != 0 ? "the TV's primaries" : "the TV's target", result);
      return;
    }
    m_outputMode = want;
    m_outputLLDV = lldv;
    m_loggedLLDVSignal = {};
    CDVPlaybackInfo::SetTarget(StringUtils::Format(
        "{:.0f} nits, black {:.4f}, the TV's primaries (EDID v{}), {}-bit", lldv.peakNits,
        lldv.minNits, lldv.edidVersion, lldv.bits));
    CLog::Log(LOGINFO, "Vulkan engine output: player-led Dolby Vision for the TV's target ({}; "
              "BT.2020 PQ, 12-bit 4:2:2 through the tunnel){}", LLDVTargetName(lldv),
              m_dmOptions ? "; Dolby Vision metadata (CM4.0, L2) is not applied to it" : "");
    return;
  }
  // HDR10 Rendering Reference where asked for; where the engine refuses it, the Master Reference
  // conversion (still the HDR10 output) for the rest of this engine.
  if (hdr10Source)
    mode.flags = DVVK_HDR10_SOURCE;
  else if (want == DVVK_OUTPUT_HDR10 && m_hdr10Target)
    mode = m_hdr10TargetMode;
  int result = m_setOutputMode(m_engine, &mode);
  if (result != 0 && (mode.flags & DVVK_HDR10_TARGET))
  {
    CLog::Log(LOGERROR, "Vulkan engine refused HDR10 Rendering Reference for the display {} ({}); "
              "the Master Reference conversion", m_hdr10TargetName, result);
    m_hdr10Target = false;
    mode = {};
    mode.mode = want;
    result = m_setOutputMode(m_engine, &mode);
  }
  if (result != 0)
  {
    // BT.2020 only where it is taken: the window signals BT.709 for the next picture.
    if (bt2020 && DVBRIDGE::playbackSDRBT2020.exchange(false))
      CLog::Log(LOGWARNING, "Vulkan engine refused the SDR output in BT.2020 ({}); BT.709", result);
    // (an SDR picture never goes out as the tunnel's: the frames fail until the mode is taken)
    if (m_reports < 16)
    {
      ++m_reports;
      CLog::Log(LOGERROR, "Vulkan engine refused output mode {} ({})", want, result);
    }
    return;
  }
  m_outputMode = want;
  m_outputHLG = want == DVVK_OUTPUT_SDR && m_sourceHLG;
  m_outputSDR = want == DVVK_OUTPUT_SDR && m_sourceSDR;
  m_outputHDR10Source = hdr10Source;
  m_outputBT2020 = bt2020;
  m_outputLLDV = {};
  const bool target = (mode.flags & DVVK_HDR10_TARGET) != 0;
  CDVPlaybackInfo::SetTarget(target ? m_hdr10TargetName : std::string());
  CDVPlaybackInfo::outputTarget.store(target ? CDVPlaybackInfo::TARGET : 0u);
  if (m_outputSDR)
    CLog::Log(LOGINFO, "Vulkan engine output: SDR of an SDR video as it is (BT.709, {} range, {})",
              mode.flags & DVVK_SDR_LIMITED ? "limited" : "full",
              mode.flags & DVVK_SDR_NO_DITHER ? "rounded" : "dithered");
  else if (want == DVVK_OUTPUT_SDR)
    CLog::Log(LOGINFO, "Vulkan engine output: SDR{} ({}, {}, white {:.0f} cd/m2{}, {} range, {})",
              m_outputHLG ? " of an HLG video" : "", bt2020 ? "BT.2020" : "BT.709",
              mode.flags & DVVK_SDR_POWER
                  ? StringUtils::Format("gamma {:.2f}", mode.reserved[DVVK_SDR_GAMMA_WORD] / 1000.0)
                  : mode.flags & DVVK_SDR_GAMMA22 ? "gamma 2.2" : "BT.1886",
              mode.peak_nits,
              mode.min_nits > 0.0f || (mode.flags & DVVK_SDR_BLACK)
                  ? StringUtils::Format(", black {:.3f}", mode.min_nits)
                  : "",
              mode.flags & DVVK_SDR_LIMITED ? "limited" : "full",
              mode.flags & DVVK_SDR_NO_DITHER ? "rounded" : "dithered");
  else if (hdr10Source)
    CLog::Log(LOGINFO, "Vulkan engine output: HDR10 of an HDR10 video as it is, its own signal "
              "(BT.2020 PQ, 12-bit 4:2:2 through the tunnel)");
  else if (target)
    CLog::Log(LOGINFO, "Vulkan engine output: HDR10, Rendering Reference (CroqueMr's CB1 Expert) "
              "to the display {} (BT.2020 PQ, 12-bit 4:2:2 through the tunnel)", m_hdr10TargetName);
  else
  CLog::Log(LOGINFO, "Vulkan engine output: {}", want == DVVK_OUTPUT_HDR10PLUS
            ? "HDR10+, the Master Reference reconstruction with per-picture HDR10+ metadata "
              "(BT.2020 PQ, 12-bit 4:2:2 through the tunnel)"
            : want == DVVK_OUTPUT_HDR10
            ? "HDR10, the Master Reference conversion (BT.2020 PQ, 12-bit 4:2:2 through the tunnel)"
            : "Dolby Vision");
}

void CDVPrivateVulkan::PublishSignal(int64_t pts)
{
  dvvk_hdr_signal signal{};
  if (m_outputMode == DVVK_OUTPUT_LLDV)
  {
    // No HDR static metadata goes with it (the Dolby VSIF instead): logged for the record.
    DVBRIDGE::PublishTunnelHDR10(nullptr);
    if (m_outputSignal && m_outputSignal(m_engine, &signal) == 0 &&
        std::memcmp(&signal, &m_loggedLLDVSignal, sizeof(signal)) != 0)
    {
      m_loggedLLDVSignal = signal;
      CLog::Log(LOGINFO, "Vulkan engine player-led Dolby Vision pts={}: mode {} eotf {}, the TV's "
                "{} / {:.4f} cd/m2, {} useful bits", pts, signal.mode, signal.eotf,
                signal.max_luminance, signal.min_luminance / 10000.0,
                signal.reserved[DVVK_SIGNAL_BITS_WORD]);
    }
    return;
  }
  // HDR10 and HDR10+ pictures carry the same static metadata; an SDR picture has none.
  if (m_outputMode == DVVK_OUTPUT_DV || m_outputMode == DVVK_OUTPUT_SDR || !m_outputSignal ||
      m_outputSignal(m_engine, &signal) != 0 || signal.mode != m_outputMode)
  {
    DVBRIDGE::PublishTunnelHDR10(nullptr);
    return;
  }
  DVBRIDGE::TunnelHDR10Signal out;
  std::memcpy(out.primaries, signal.primaries, sizeof(out.primaries));
  out.white[0] = signal.white[0];
  out.white[1] = signal.white[1];
  out.maxLuminance = signal.max_luminance;
  out.minLuminance = signal.min_luminance;
  out.maxCll = signal.max_cll;
  out.maxFall = signal.max_fall;
  DVBRIDGE::PublishTunnelHDR10(&out);
  if (std::memcmp(&signal, &m_loggedSignal, sizeof(signal)) != 0)
  {
    m_loggedSignal = signal;
    CLog::Log(LOGINFO, "Vulkan engine HDR10 pts={}: mastering {} / {:.4f} cd/m2, MaxCLL {}, MaxFALL {}, "
              "primaries {:.4f},{:.4f} {:.4f},{:.4f} {:.4f},{:.4f} white {:.4f},{:.4f}",
              pts, signal.max_luminance, signal.min_luminance / 10000.0, signal.max_cll, signal.max_fall,
              signal.primaries[0][0] / 50000.0, signal.primaries[0][1] / 50000.0,
              signal.primaries[1][0] / 50000.0, signal.primaries[1][1] / 50000.0,
              signal.primaries[2][0] / 50000.0, signal.primaries[2][1] / 50000.0,
              signal.white[0] / 50000.0, signal.white[1] / 50000.0);
  }
}

void CDVPrivateVulkan::PublishHDR10Plus(uint64_t ticket, int64_t pts)
{
  DVBRIDGE::TunnelHDR10PlusPacket packet;
  if (m_outputMode != DVVK_OUTPUT_HDR10PLUS || !m_hdr10PlusPacket)
  {
    DVBRIDGE::PublishTunnelHDR10Plus(packet); // None
    return;
  }
  // The packet is latched with its picture (the kernel's presentation contract: no_delay).
  const uint32_t flags = DVBRIDGE::playbackHDR10PlusFlags.load() | DVVK_HDR10PLUS_NO_DELAY;
  dvvk_hdr10plus_metadata metadata{};
  const int result = m_hdr10PlusPacket(m_engine, ticket, flags, &metadata);
  switch (result)
  {
    case 0:
      packet.state = DVBRIDGE::TunnelHDR10PlusPacket::State::Send;
      std::memcpy(packet.vsif, metadata.vsif, sizeof(packet.vsif));
      if ((metadata.coverage != m_hdr10PlusCoverage || metadata.reason != m_hdr10PlusReason) &&
          m_hdr10PlusReports < 16)
      {
        ++m_hdr10PlusReports;
        CLog::Log(LOGINFO, "Vulkan engine HDR10+ pts={}: V{} coverage {} reason {} (statistics of "
                  "frame {}: average maxRGB {:.1f} cd/m2, MaxSCL {:.0f}/{:.0f}/{:.0f}; curve error "
                  "{:.4f}, colour error {:.4f})", pts, metadata.application_version,
                  metadata.coverage, metadata.reason, metadata.statistics_ticket,
                  metadata.average_maxrgb, metadata.maxscl[0], metadata.maxscl[1],
                  metadata.maxscl[2], metadata.maximum_curve_pq_error,
                  metadata.maximum_color_pq_error);
      }
      m_hdr10PlusCoverage = metadata.coverage;
      m_hdr10PlusReason = metadata.reason;
      break;
    case 1:
      // No finished picture's statistics yet: the property stays as it is.
      packet.state = DVBRIDGE::TunnelHDR10PlusPacket::State::Keep;
      break;
    case DVVK_HDR10PLUS_FALLBACK:
      // Not representable: HDR10 (the Master Reference conversion) for the rest of the title,
      // from the next picture; this one is sent without HDR10+.
      if (!DVBRIDGE::playbackHDR10PlusFallback.exchange(true))
        CLog::Log(LOGWARNING, "Vulkan engine HDR10+ pts={}: not representable (coverage {} reason "
                  "{}); HDR10 for the rest of this video", pts, metadata.coverage, metadata.reason);
      break;
    default:
      packet.state = DVBRIDGE::TunnelHDR10PlusPacket::State::Keep;
      if (m_hdr10PlusReports < 16)
      {
        ++m_hdr10PlusReports;
        CLog::Log(LOGERROR, "Vulkan engine HDR10+ pts={}: no packet for frame {} ({})", pts, ticket,
                  result);
      }
      break;
  }
  DVBRIDGE::PublishTunnelHDR10Plus(packet);
}

bool CDVPrivateVulkan::HasScaler()
{
  static std::once_flag probed;
  static bool has = false;
  if (!Usable())
    return false;
  std::call_once(probed, [] {
    const char* library = std::getenv("DV_VULKAN_ENGINE_LIBRARY");
    if (!library || !library[0]) library = DVVK_LIBRARY;
    void* handle = dlopen(library, RTLD_NOW | RTLD_LOCAL);
    if (!handle)
      return;
    has = dlsym(handle, "dvvk_set_scaler") != nullptr;
    dlclose(handle);
    CLog::Log(LOGINFO, "Vulkan engine {}: upscaler {}", library, has ? "available" : "not available");
  });
  return has;
}

bool CDVPrivateVulkan::HasView()
{
  static std::once_flag probed;
  static bool has = false;
  if (!Usable())
    return false;
  std::call_once(probed, [] {
    const char* library = std::getenv("DV_VULKAN_ENGINE_LIBRARY");
    if (!library || !library[0]) library = DVVK_LIBRARY;
    void* handle = dlopen(library, RTLD_NOW | RTLD_LOCAL);
    if (!handle)
      return;
    has = dlsym(handle, "dvvk_set_view") != nullptr;
    dlclose(handle);
    CLog::Log(LOGINFO, "Vulkan engine {}: crop, brightness and contrast {}", library,
              has ? "available" : "not available");
  });
  return has;
}

uint32_t CDVPrivateVulkan::TargetFlags()
{
  static std::once_flag probed;
  static uint32_t flags = 0;
  if (!HasHDR10())
    return 0;
  std::call_once(probed, [] {
    const char* library = std::getenv("DV_VULKAN_ENGINE_LIBRARY");
    if (!library || !library[0]) library = DVVK_LIBRARY;
    void* handle = dlopen(library, RTLD_NOW | RTLD_LOCAL);
    if (!handle)
      return;
    auto targetFlags = reinterpret_cast<decltype(&dvvk_target_flags)>(dlsym(handle, "dvvk_target_flags"));
    flags = targetFlags ? targetFlags() : 0;
    dlclose(handle);
    CLog::Log(LOGINFO, "Vulkan engine {}: display target flags {:#x}", library, flags);
  });
  return flags;
}

bool CDVPrivateVulkan::HasLLDV(bool tenBits)
{
  static std::once_flag probed;
  static bool has = false;
  if (!HasHDR10())
    return false;
  std::call_once(probed, [] {
    const char* library = std::getenv("DV_VULKAN_ENGINE_LIBRARY");
    if (!library || !library[0]) library = DVVK_LIBRARY;
    void* handle = dlopen(library, RTLD_NOW | RTLD_LOCAL);
    if (!handle)
      return;
    auto modes = reinterpret_cast<decltype(&dvvk_output_modes)>(dlsym(handle, "dvvk_output_modes"));
    auto fromVsvdb = reinterpret_cast<decltype(&dvvk_lldv_display_from_vsvdb)>(
        dlsym(handle, "dvvk_lldv_display_from_vsvdb"));
    has = modes && (modes() & (1u << DVVK_OUTPUT_LLDV)) && fromVsvdb &&
          dlsym(handle, "dvvk_set_display_primaries");
    dlclose(handle);
    CLog::Log(LOGINFO, "Vulkan engine {}: player-led Dolby Vision {}", library,
              has ? "available" : "not available");
  });
  return has && (!tenBits || (TargetFlags() & DVVK_LLDV_10BIT));
}

int CDVPrivateVulkan::LLDVDisplay(const uint8_t* block, size_t size, dvvk_lldv_display& out)
{
  out = {};
  if (!HasLLDV(false))
    return -3;
  // Asked for each picture while it plays: the library is asked again only for another block.
  static std::mutex lock;
  static std::vector<uint8_t> last;
  static int lastResult = -3;
  static dvvk_lldv_display lastDisplay{};
  std::lock_guard guard(lock);
  if (lastResult == -3 || last.size() != size || !std::equal(last.begin(), last.end(), block))
  {
    const char* library = std::getenv("DV_VULKAN_ENGINE_LIBRARY");
    if (!library || !library[0]) library = DVVK_LIBRARY;
    void* handle = dlopen(library, RTLD_NOW | RTLD_LOCAL);
    auto fromVsvdb = handle ? reinterpret_cast<decltype(&dvvk_lldv_display_from_vsvdb)>(
                                  dlsym(handle, "dvvk_lldv_display_from_vsvdb"))
                            : nullptr;
    lastDisplay = {};
    lastResult = fromVsvdb ? fromVsvdb(block, size, &lastDisplay) : -3;
    if (handle)
      dlclose(handle);
    last.assign(block, block + size);
  }
  out = lastDisplay;
  return lastResult;
}

bool DVBRIDGE::UpscalerAvailable(const std::string& /*condition*/, const std::string& /*value*/,
                                 const std::shared_ptr<const CSetting>& /*setting*/)
{
  // (also shown while one is saved without the upscaler, so it can be set back)
  const auto settings = CServiceBroker::GetSettingsComponent()->GetSettings();
  return CDVPrivateVulkan::HasScaler() || settings->GetInt("dvbridge.upscalerhd") != 0 ||
         settings->GetInt("dvbridge.upscalersd") != 0;
}

namespace
{
// DV_UPSCALER, DV_UPSCALER_SD: bilinear (the default), fsr1 (EASU) or fsr1-sharp (EASU, then
// RCAS).
uint32_t ScalerFromEnv(const char* variable)
{
  if (EnvIs(variable, "fsr1"))
    return DVVK_SCALER_FSR1_EASU;
  if (EnvIs(variable, "fsr1-sharp"))
    return DVVK_SCALER_FSR1_RCAS;
  if (const char* value = std::getenv(variable); value && value[0] && std::strcmp(value, "bilinear"))
    CLog::Log(LOGWARNING, "Vulkan engine: {}={} is not bilinear, fsr1 or fsr1-sharp; bilinear",
              variable, value);
  return DVVK_SCALER_BILINEAR;
}

const char* ScalerName(uint32_t method)
{
  return method == DVVK_SCALER_FSR1_RCAS   ? "FSR 1 + sharpening (RCAS)"
         : method == DVVK_SCALER_FSR1_EASU ? "FSR 1 (EASU)"
                                           : "bilinear";
}
} // namespace

void CDVPrivateVulkan::SelectScaler(const dv_source_geometry& geometry)
{
  // 1080p and above: 1920 wide or 1080 high (a 1920x800 film too), as CroqueMr's CB1 sorts them.
  const bool large = geometry.width >= 1920 || geometry.height >= 1080;
  // The video's own scaling method, where Kodi's maps to one; else the settings' by tier.
  const bool own = m_view.scaler >= 0 && m_setScaler;
  uint32_t chosen = own ? static_cast<uint32_t>(m_view.scaler) : 0;
  uint32_t& want = own ? chosen : large ? m_scalerLarge : m_scalerSmall;
  if (want == m_scaler)
    return;
  const int result = m_setScaler ? m_setScaler(m_engine, want) : -2;
  if (result != 0)
  {
    // Not another method in its place: the one the engine has, and not asked again.
    CLog::Log(LOGERROR, "Vulkan engine: this library has no upscaler {} ({}); {} stays",
              ScalerName(want), result, ScalerName(m_scaler));
    want = m_scaler;
    return;
  }
  m_scaler = want;
  if (own)
    CLog::Log(LOGINFO, "Vulkan engine upscaler: {} for enlarged pictures (the video's scaling method)",
              ScalerName(m_scaler));
  else
    CLog::Log(LOGINFO, "Vulkan engine upscaler: {} for enlarged pictures of {} sources",
              ScalerName(m_scaler), large ? "1080p and larger" : "smaller");
}

bool CDVPrivateVulkan::SelectView()
{
  const auto shown = [](const DVPictureView& v) {
    return std::make_tuple(v.crop[0], v.crop[1], v.crop[2], v.crop[3], v.brightness, v.contrast);
  };
  if (shown(m_view) == shown(m_viewSet))
    return true;
  const dvvk_view view{{m_view.crop[0], m_view.crop[1], m_view.crop[2], m_view.crop[3]},
                       m_view.brightness, m_view.contrast, {0, 0}};
  const int result = m_setView ? m_setView(m_engine, &view) : -2;
  if (result != 0)
  {
    if (m_reports < 16)
    {
      ++m_reports;
      CLog::Log(LOGWARNING, "Vulkan engine: this library does not show the view (crop {},{} {}x{}, "
                "brightness {}, contrast {}): {}", view.crop[0], view.crop[1], view.crop[2],
                view.crop[3], view.brightness, view.contrast, result);
    }
    return false;
  }
  m_viewSet = m_view;
  CLog::Log(LOGINFO, "Vulkan engine view: crop {},{} {}x{}, brightness {}, contrast {}",
            view.crop[0], view.crop[1], view.crop[2], view.crop[3], view.brightness,
            view.contrast);
  return true;
}

bool CDVPrivateVulkan::MasterReference()
{
  // dvbridge.elupscaler: annexb (the default) or bilinear (DVEngineSettings).
  return !EnvIs("DV_EL_SCALER", "bilinear");
}

bool CDVPrivateVulkan::Initialize(void* vaDisplay, int drmFd, gbm_device* device,
                                  gbm_bo* const* outputs, unsigned count, bool masterReference)
{
  if (m_library || !vaDisplay || drmFd < 0 || !device || !outputs || count < 2) return false;
  for (unsigned slot = 0; slot < count; ++slot)
    if (!outputs[slot]) return false;
  const char* library = std::getenv("DV_VULKAN_ENGINE_LIBRARY");
  if (!library || !library[0]) library = DVVK_LIBRARY;
  m_library = dlopen(library, RTLD_NOW | RTLD_LOCAL);
  if (!m_library)
  {
    CLog::Log(LOGERROR, "Vulkan engine load failed: {}", dlerror());
    return false;
  }
#define LOAD(member, symbol) member = reinterpret_cast<decltype(member)>(dlsym(m_library, #symbol)); if (!member) { CLog::Log(LOGERROR, "Vulkan engine: no {} in {}", #symbol, library); return false; }
  LOAD(m_create, dvvk_create);
  LOAD(m_setOutput, dvvk_set_output);
  LOAD(m_setOverlay, dvvk_set_overlay);
  LOAD(m_submit, dvvk_submit);
  LOAD(m_poll, dvvk_poll);
  LOAD(m_wait, dvvk_wait);
  LOAD(m_reset, dvvk_reset);
  LOAD(m_destroy, dvvk_destroy);
#undef LOAD
  // The structs Kodi was built with (dv_engine_vk.h) must be the library's.
  auto abi = reinterpret_cast<uint32_t (*)()>(dlsym(m_library, "dvvk_abi_version"));
  if (!abi || abi() != DVVK_ABI_VERSION)
  {
    CLog::Log(LOGERROR, "Vulkan engine {}: ABI {}, Kodi needs {}", library, abi ? abi() : 0u, DVVK_ABI_VERSION);
    return false;
  }
  // A finite drain before destruction, and a reset that reports failure.
  m_drain = reinterpret_cast<decltype(m_drain)>(dlsym(m_library, "dvvk_drain"));
  m_resetChecked = reinterpret_cast<decltype(m_resetChecked)>(dlsym(m_library, "dvvk_reset_checked"));
  m_dmStatus = reinterpret_cast<decltype(m_dmStatus)>(dlsym(m_library, "dvvk_dm_status"));
  m_setOutputMode = reinterpret_cast<decltype(m_setOutputMode)>(dlsym(m_library, "dvvk_set_output_mode"));
  m_outputSignal = reinterpret_cast<decltype(m_outputSignal)>(dlsym(m_library, "dvvk_output_signal"));
  m_hdr10PlusPacket = reinterpret_cast<decltype(m_hdr10PlusPacket)>(dlsym(m_library, "dvvk_hdr10plus_packet"));
  // A new engine enlarges with bilinear until a picture's tier asks for another method.
  m_setScaler = reinterpret_cast<decltype(m_setScaler)>(dlsym(m_library, "dvvk_set_scaler"));
  // A new engine shows the whole picture, unchanged.
  m_setView = reinterpret_cast<decltype(m_setView)>(dlsym(m_library, "dvvk_set_view"));
  m_viewSet = {};
  m_setDisplayPrimaries = reinterpret_cast<decltype(m_setDisplayPrimaries)>(
      dlsym(m_library, "dvvk_set_display_primaries"));
  m_setOutputImage = reinterpret_cast<decltype(m_setOutputImage)>(
      dlsym(m_library, "dvvk_set_output_image"));
  m_hdr10Target = Hdr10Target(m_hdr10TargetMode, m_hdr10TargetName);
  m_scaler = DVVK_SCALER_BILINEAR;
  m_scalerLarge = ScalerFromEnv("DV_UPSCALER");
  m_scalerSmall = ScalerFromEnv("DV_UPSCALER_SD");
  if (!m_setOutputMode || !m_outputSignal)
    m_setOutputMode = nullptr, m_outputSignal = nullptr, m_hdr10PlusPacket = nullptr;
  // Reading Kodi's GUI framebuffer in place needs the flag and the read fences.
  m_setOverlayEx = reinterpret_cast<decltype(m_setOverlayEx)>(dlsym(m_library, "dvvk_set_overlay_ex"));
  m_implicitFailed = reinterpret_cast<decltype(m_implicitFailed)>(dlsym(m_library, "dvvk_implicit_failed"));
  // The canvas is the scanout buffers' size; another than 3840x2160 needs dvvk_create_canvas.
  m_createCanvas = reinterpret_cast<decltype(m_createCanvas)>(dlsym(m_library, "dvvk_create_canvas"));
  m_width = gbm_bo_get_width(outputs[0]);
  m_height = gbm_bo_get_height(outputs[0]);
  const bool standard = m_width == 3840 && m_height == 2160;
  if (!standard && !m_createCanvas)
  {
    CLog::Log(LOGERROR, "Vulkan engine {}: no dvvk_create_canvas for a {}x{} output", library,
              m_width, m_height);
    return false;
  }
  // The engine logs its reasons on stderr (the journal).
  if ((standard ? m_create(drmFd, vaDisplay, &m_engine)
                : m_createCanvas(drmFd, vaDisplay, m_width, m_height, &m_engine)) != 0 ||
      !m_engine)
  {
    m_engine = nullptr;
    CLog::Log(LOGERROR, "Vulkan engine did not start (no Vulkan device for the DRM node?)");
    return false;
  }
  for (unsigned slot = 0; slot < count; ++slot)
  {
    const int fd = gbm_bo_get_fd(outputs[slot]);
    // The engine imports its own duplicate.
    const int result = fd < 0 ? -1 : m_setOutput(m_engine, slot, fd, gbm_bo_get_stride(outputs[slot]));
    if (fd >= 0) close(fd);
    if (result != 0)
    {
      CLog::Log(LOGERROR, "Vulkan engine could not import scanout buffer {}", slot);
      return false;
    }
  }
  // Enhancement layer upscaling (dvbridge.elupscaler, DV_EL_SCALER):
  //  annexb   Annex B (Master Reference): CB1 Master Reference's processing
  //           (cb1_contract) for unscaled pictures, the Annex B EL filter for all;
  //  bilinear yblod's own processing with the bilinear EL pass, for every picture.
  m_cb1 = masterReference;
  m_elScaler = m_cb1 ? kElScalerAnnexB : kElScalerBilinear;
  m_fel = !EnvIs("DV_FEL", "0");
  m_async = !EnvIs("DV_VULKAN_ASYNC", "0");
  m_leanOff = EnvIs("KODI_ENGINE_FULL", "1");
  m_dmOptions = DmOptions();
  m_device = device;
  CLog::Log(LOGINFO, "Vulkan engine started ({}): canvas={}x{} el_scaler={} fel={} async={} cb1_reference={} dm_options={:#x}",
            library, m_width, m_height, m_elScaler, m_fel, m_async, m_cb1, m_dmOptions);
  return true;
}

int CDVPrivateVulkan::SetOutputImages(gbm_bo* const* images, unsigned count, unsigned first)
{
  if (!m_engine || !m_setOutputImage)
    return -1;
  for (unsigned k = 0; k < count; ++k)
  {
    const int planes = gbm_bo_get_plane_count(images[k]);
    if (planes < 1 || planes > 4)
      return -1;
    dvvk_dmabuf image{};
    image.width = gbm_bo_get_width(images[k]);
    image.height = gbm_bo_get_height(images[k]);
    image.format = gbm_bo_get_format(images[k]);
    image.modifier = gbm_bo_get_modifier(images[k]);
    image.num_planes = static_cast<uint32_t>(planes);
    std::fill(std::begin(image.fd), std::end(image.fd), -1);
    bool exported = true;
    for (int i = 0; i < planes; ++i)
    {
      image.fd[i] = gbm_bo_get_fd_for_plane(images[k], i);
      image.offset[i] = gbm_bo_get_offset(images[k], i);
      image.stride[i] = gbm_bo_get_stride_for_plane(images[k], i);
      exported &= image.fd[i] >= 0;
    }
    // The engine imports its own duplicate.
    const int result = exported ? m_setOutputImage(m_engine, first + k, &image) : -1;
    for (int fd : image.fd)
      if (fd >= 0) close(fd);
    if (result != 0)
      return result;
  }
  m_images = true;
  m_imagesFirst = first;
  return 0;
}

void CDVPrivateVulkan::ReleaseGui(Gui& gui)
{
  if (gui.framebuffer) glDeleteFramebuffers(1, &gui.framebuffer);
  if (gui.texture) glDeleteTextures(1, &gui.texture);
  if (gui.image != EGL_NO_IMAGE_KHR) m_destroyImage(m_display, gui.image);
  if (gui.fd >= 0) close(gui.fd);
  if (gui.bo) gbm_bo_destroy(gui.bo);
  gui = Gui{};
}

bool CDVPrivateVulkan::InitializeGui(unsigned index)
{
  // The engine reads the GUI as a dmabuf, top row first: a linear RGBA8 copy
  // of Kodi's GUI texture (byte for byte, flipped by the blit when needed).
  Gui& gui = m_guis[index];
  m_display = eglGetCurrentDisplay();
  auto create = reinterpret_cast<PFNEGLCREATEIMAGEKHRPROC>(eglGetProcAddress("eglCreateImageKHR"));
  m_destroyImage = reinterpret_cast<PFNEGLDESTROYIMAGEKHRPROC>(eglGetProcAddress("eglDestroyImageKHR"));
  using Target = void (*)(GLenum, void*);
  auto target = reinterpret_cast<Target>(eglGetProcAddress("glEGLImageTargetTexture2DOES"));
  if (!create || !m_destroyImage || !target || m_display == EGL_NO_DISPLAY) return false;
  gui.bo = gbm_bo_create(m_device, m_width, m_height, GBM_FORMAT_ABGR8888,
                         GBM_BO_USE_RENDERING | GBM_BO_USE_LINEAR);
  if (!gui.bo) return false;
  gui.fd = gbm_bo_get_fd(gui.bo);
  if (gui.fd < 0) return false;
  const uint32_t stride = gbm_bo_get_stride(gui.bo);
  const EGLint attrs[] = {EGL_WIDTH, static_cast<EGLint>(m_width), EGL_HEIGHT,
      static_cast<EGLint>(m_height), EGL_LINUX_DRM_FOURCC_EXT, DRM_FORMAT_ABGR8888,
      EGL_DMA_BUF_PLANE0_FD_EXT, gui.fd, EGL_DMA_BUF_PLANE0_OFFSET_EXT, 0,
      EGL_DMA_BUF_PLANE0_PITCH_EXT, static_cast<EGLint>(stride), EGL_NONE};
  gui.image = create(m_display, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, nullptr, attrs);
  if (gui.image == EGL_NO_IMAGE_KHR) return false;
  GLint texture, draw;
  glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
  glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
  glGenTextures(1, &gui.texture);
  glBindTexture(GL_TEXTURE_2D, gui.texture);
  target(GL_TEXTURE_2D, gui.image);
  glBindTexture(GL_TEXTURE_2D, texture);
  glGenFramebuffers(1, &gui.framebuffer);
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, gui.framebuffer);
  glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gui.texture, 0);
  const bool complete = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
  if (!complete || glGetError() != GL_NO_ERROR) return false;
  gui.dmabuf.width = m_width;
  gui.dmabuf.height = m_height;
  gui.dmabuf.format = DRM_FORMAT_ABGR8888;
  gui.dmabuf.modifier = DRM_FORMAT_MOD_LINEAR;
  gui.dmabuf.num_planes = 1;
  gui.dmabuf.fd[0] = gui.fd;
  gui.dmabuf.fd[1] = gui.dmabuf.fd[2] = gui.dmabuf.fd[3] = -1;
  gui.dmabuf.stride[0] = stride;
  gui.ready = true;
  return true;
}

bool CDVPrivateVulkan::CopyGui(const DVPrivateOverlay& overlay, unsigned index)
{
  GLint read, draw;
  glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
  glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
  const bool scissor = glIsEnabled(GL_SCISSOR_TEST), dither = glIsEnabled(GL_DITHER);
  glDisable(GL_SCISSOR_TEST);
  glDisable(GL_DITHER);
  if (!m_readFramebuffer) glGenFramebuffers(1, &m_readFramebuffer);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, m_readFramebuffer);
  glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, overlay.texture, 0);
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_guis[index].framebuffer);
  const GLint width = static_cast<GLint>(m_width), height = static_cast<GLint>(m_height);
  if (overlay.flipY)
    glBlitFramebuffer(0, 0, width, height, 0, height, width, 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  else
    glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, read);
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
  if (scissor) glEnable(GL_SCISSOR_TEST);
  if (dither) glEnable(GL_DITHER);
  // Flushed, the blit's fence is on the dmabuf; the engine waits for it on the GPU.
  glFlush();
  return glGetError() == GL_NO_ERROR;
}

dvvk_frame CDVPrivateVulkan::Frame(unsigned blSurface, unsigned elSurface, const void* metadata,
                                   size_t size, int64_t pts, const dv_source_geometry& geometry,
                                   const dv_source_input& input, bool refresh,
                                   const DVPrivateOverlay* overlay) const
{
  const bool resized = m_view.Cropped() ||
      (geometry.destination_width &&
       (geometry.destination_width != geometry.width || geometry.destination_height != geometry.height));
  dvvk_frame frame{};
  frame.plan.width = geometry.width;
  frame.plan.height = geometry.height;
  frame.plan.x = geometry.x;
  frame.plan.y = geometry.y;
  // (a crop at the picture's own size: its size; no destination is no resize)
  frame.plan.dw = !resized ? 0 : geometry.destination_width ? geometry.destination_width : geometry.width;
  frame.plan.dh = !resized ? 0 : geometry.destination_height ? geometry.destination_height : geometry.height;
  frame.plan.chroma_top_left = geometry.chroma_siting == DV_SOURCE_CHROMA_TOP_LEFT;
  frame.plan.has_el = elSurface != UINT32_MAX;
  frame.plan.nv12 = input.format == DV_SOURCE_INPUT_NV12;
  frame.plan.el_scaler = m_elScaler;
  frame.plan.fel = m_fel;
  frame.plan.refresh = refresh;
  // CB1 Master Reference's processing (CroqueMr's CB1, byte for byte): its
  // siting (DVBridgeGLES chose it for this picture), 4:2:0 reshaping, no
  // chroma pre-filter, the Annex B EL and 4:2:2 filters, its metadata block
  // order, L5 and packet ids (the engine's own then). Unscaled pictures only,
  // as CB1's; scaled ones stay yblod's. Its refresh: the first picture, a
  // step back or a gap over 0.1 s; a repeated picture keeps its value.
  if (m_cb1 && !resized)
  {
    frame.plan.cb1_contract = 1;
    frame.plan.el_scaler = kElScalerAnnexB;
    frame.plan.refresh = !m_cb1Frames ? true
                         : pts != m_cb1LastPts ? pts < m_cb1LastPts || pts - m_cb1LastPts > 100000
                                               : m_cb1Refresh;
  }
  frame.plan.pts = pts;
  // The engine refuses a player-led frame that asks for CM4.0 or L2 removal (not implemented
  // there): player-led output takes the stream's metadata as it is.
  frame.plan.dm_options = WantedOutputMode() == DVVK_OUTPUT_LLDV ? 0 : m_dmOptions;
  // The GUI colour stays that of the last GUI, so hiding it changes no coefficients.
  const DVPrivateOverlay& colour = overlay ? *overlay : m_gui;
  std::memcpy(frame.plan.rgb_to_lms, colour.rgbToLms, sizeof(frame.plan.rgb_to_lms));
  frame.plan.white_nits = colour.whiteNits;
  frame.bl_surface = blSurface;
  frame.el_surface = elSurface;
  frame.metadata = metadata;
  frame.metadata_size = size;
  frame.flags = DVVK_FRAME_AUTO_OVERLAY;
  // The GUI over none of the picture: static display management, as for a desktop.
  if (m_view.noPicture)
    frame.flags |= DVVK_FRAME_DESKTOP | DVVK_FRAME_NO_PICTURE;
  return frame;
}

bool CDVPrivateVulkan::Repeats(unsigned blSurface, unsigned elSurface, const void* metadata,
                               size_t size, int64_t pts, const dv_source_geometry& geometry,
                               const dv_source_input& input, bool refresh,
                               const DVPrivateOverlay* overlay) const
{
  if (!m_engine || m_failed || !m_last.valid || overlay || m_last.overlay || m_last.overlayBefore ||
      !(m_view == m_last.view) || m_outputMode == DVVK_OUTPUT_HDR10PLUS || WantedOutputMode() != m_outputMode ||
      m_last.outputMode != m_outputMode ||
      (input.transfer == DV_SOURCE_TRANSFER_HLG) != m_outputHLG ||
      (input.transfer == DV_SOURCE_TRANSFER_SDR) != m_outputSDR ||
      (m_outputMode == DVVK_OUTPUT_HDR10 &&
       m_outputHDR10Source != DVBRIDGE::playbackHDR10Source.load()) ||
      (m_outputMode == DVVK_OUTPUT_SDR && m_outputBT2020 != DVBRIDGE::playbackSDRBT2020.load()))
    return false;
  const dvvk_frame frame = Frame(blSurface, elSurface, metadata, size, pts, geometry, input, refresh, nullptr);
  const dvvk_plan_in& a = frame.plan;
  const dvvk_plan_in& b = m_last.frame.plan;
  // Every member of the plan but the packet id (a new member is a new size).
  static_assert(sizeof(dvvk_plan_in) == 160, "Repeats() compares dvvk_plan_in member by member");
  return a.width == b.width && a.height == b.height && a.x == b.x && a.y == b.y && a.dw == b.dw &&
         a.dh == b.dh && a.chroma_top_left == b.chroma_top_left && a.has_el == b.has_el &&
         a.nv12 == b.nv12 && a.el_scaler == b.el_scaler && a.fel == b.fel && a.refresh == b.refresh &&
         a.overlay == b.overlay && a.overlay_visible_before == b.overlay_visible_before &&
         a.pts == b.pts && std::memcmp(a.rgb_to_lms, b.rgb_to_lms, sizeof(a.rgb_to_lms)) == 0 &&
         a.white_nits == b.white_nits && a.cb1_contract == b.cb1_contract &&
         a.dm_options == b.dm_options && frame.bl_surface == m_last.frame.bl_surface &&
         frame.el_surface == m_last.frame.el_surface && frame.flags == m_last.frame.flags &&
         frame.release_wait == m_last.frame.release_wait && size == m_last.metadata.size() &&
         std::memcmp(metadata, m_last.metadata.data(), size) == 0;
}

int CDVPrivateVulkan::Render(unsigned slot, unsigned blSurface, unsigned elSurface,
                             const void* metadata, size_t size, int64_t pts,
                             const dv_source_geometry& geometry, const dv_source_input& input,
                             unsigned packet, bool refresh, const DVPrivateOverlay* overlay)
{
  if (!m_engine || m_failed) return DV_VULKAN_FAILED;
#ifdef HAVE_DEBUG_TOOLS
  if (DVBRIDGE::debugEngineFailure.exchange(false))
  {
    CLog::Log(LOGWARNING, "Vulkan engine: failure injected (DebugEngineFailure)");
    return DV_VULKAN_FAILED;
  }
#endif
  m_guiDirect = overlay && overlay->dmabufFd >= 0 && m_setOverlayEx && m_implicitFailed;
  if (m_guiDirect)
  {
    // Kodi's GUI framebuffer, read in place. Giving it to the engine says
    // "new contents": the engine scans it all again and repaints the whole
    // canvas. When GL has not touched the buffer since the engine was given
    // it (Kodi skipped its GUI pass: no draw, no clear), the engine is not
    // told again and keeps its scan and its damage.
    static const bool skipUnchanged = !EnvIs("DV_PRIVATE_GUI_UNCHANGED_SKIP", "0");
    const bool unchanged = skipUnchanged && m_guiShown && m_guiDirectSet &&
                           overlay->writes == m_gui.writes && overlay->texture == m_gui.texture &&
                           overlay->flipY == m_gui.flipY && overlay->SameBuffer(m_gui);
    if (!unchanged)
    {
      // Flushed, the GUI's writes are fenced on the buffer, and the engine's
      // read fence on it makes the next GUI drawing wait on the GPU.
      glFlush();
      dvvk_dmabuf gui{};
      gui.width = m_width;
      gui.height = m_height;
      gui.format = overlay->dmabufFormat;
      gui.modifier = overlay->dmabufModifier;
      gui.num_planes = std::clamp(overlay->dmabufPlanes, 1u, DVPrivateOverlay::kMaxPlanes);
      for (unsigned plane = 0; plane < DVPrivateOverlay::kMaxPlanes; ++plane)
      {
        const bool used = plane < gui.num_planes;
        gui.fd[plane] = used ? overlay->dmabufFd : -1;
        gui.offset[plane] = used ? overlay->dmabufOffsets[plane] : 0;
        gui.stride[plane] = used ? overlay->dmabufStrides[plane] : 0;
      }
      if (m_setOverlayEx(m_engine, &gui, ++m_guiId, overlay->flipY ? DVVK_OVERLAY_FLIP_Y : 0) != 0)
      {
        // The engine cannot import this layout: the window allocates another.
        m_overlayRefused = true;
        CLog::Log(LOGWARNING, "Vulkan engine refused the GUI buffer: modifier {:#x}, {} planes",
                  gui.modifier, gui.num_planes);
        m_guiShown = m_guiDirectSet = false;
        return -1;
      }
    }
    m_gui = *overlay;
    m_guiShown = m_guiDirectSet = true;
  }
  else if (overlay && !overlay->texture)
  {
    // A buffer with no GL texture can only be read in place.
    m_overlayRefused = true;
    return -1;
  }
  else if (overlay)
  {
    // A nonzero revision names unchanged contents; without one, copy every frame.
    if (!m_guiShown || !overlay->SameContents(m_gui))
    {
      // Into the other copy, once the last frame that read it is done.
      const unsigned next = m_guiShown ? m_guiIndex ^ 1u : m_guiIndex;
      if (m_guis[next].ticket && Done(m_guis[next].ticket, pts, true) != 1) return DV_VULKAN_FAILED;
      m_guiDirectSet = false;
      // The copies exist only on this path: 33 MB each that a GUI read in
      // place never needs.
      if (!m_guis[next].ready && !InitializeGui(next))
      {
        ReleaseGui(m_guis[next]);
        m_guiShown = false;
        return -1;
      }
      if (!CopyGui(*overlay, next) || m_setOverlay(m_engine, &m_guis[next].dmabuf, ++m_guiId) != 0)
      {
        m_guiShown = false;
        return -1;
      }
      m_guiIndex = next;
      m_gui = *overlay;
      m_guiShown = true;
    }
  }
  else if (m_guiShown)
  {
    if (m_setOverlay(m_engine, nullptr, 0) != 0) return -1;
    m_guiShown = m_guiDirectSet = false;
  }
  dvvk_frame frame = Frame(blSurface, elSurface, metadata, size, pts, geometry, input, refresh, overlay);
  frame.plan.packet_id = packet;
  frame.output = slot;
  const bool cb1 = frame.plan.cb1_contract != 0;
  if (cb1)
    m_cb1Refresh = frame.plan.refresh != 0;
  uint64_t ticket = 0;
  m_sourceHLG = input.transfer == DV_SOURCE_TRANSFER_HLG;
  m_sourceSDR = input.transfer == DV_SOURCE_TRANSFER_SDR;
  m_sourceBits = input.bit_depth;
  SelectOutputMode();
  SelectScaler(geometry);
  if (!SelectView())
    return -2;
  // The display's signal is the window's (the tunnel, or an ordinary picture for SDR): a
  // picture of the other kind is never written, whatever kept the engine from changing.
  if ((m_outputMode == DVVK_OUTPUT_SDR) != (WantedOutputMode() == DVVK_OUTPUT_SDR) ||
      (m_outputMode == DVVK_OUTPUT_LLDV) != (WantedOutputMode() == DVVK_OUTPUT_LLDV) ||
      m_sourceHLG != m_outputHLG || m_sourceSDR != m_outputSDR ||
      (m_outputMode == DVVK_OUTPUT_HDR10 &&
       m_outputHDR10Source != DVBRIDGE::playbackHDR10Source.load()) ||
      (m_outputMode == DVVK_OUTPUT_SDR && m_outputBT2020 != DVBRIDGE::playbackSDRBT2020.load()))
    return -1;
  const LeanState state{m_view,
                        m_scaler,
                        m_outputMode,
                        m_guiShown,
                        m_guiDirect,
                        m_guiShown ? m_gui.dmabufModifier : 0,
                        geometry.width,
                        geometry.height,
                        input.format,
                        input.transfer};
  if (m_leanRefused && !(*m_leanRefused == state))
    m_leanRefused.reset();
  const char* full = m_leanOff ? "KODI_ENGINE_FULL"
                     : !(m_outputMode == DVVK_OUTPUT_SDR && m_outputSDR) &&
                               !(m_outputMode == DVVK_OUTPUT_HDR10 && m_outputHDR10Source)
                         ? "not an SDR or HDR10 video shown as it is"
                     : cb1        ? "unscaled, under the Master Reference contract"
                     : m_leanRefused ? "the engine's refusal"
                                     : nullptr;
  int result = -2;
  m_drewImage = false;
  if (m_images && !full)
  {
    frame.flags |= DVVK_FRAME_LEAN;
    frame.output = m_imagesFirst + slot;
    result = m_submit(m_engine, &frame, &ticket);
    m_drewImage = result == 0;
    if (result == -2)
    {
      m_leanRefused = state;
      full = "the engine's refusal";
      frame.flags &= ~DVVK_FRAME_LEAN;
      frame.output = slot;
    }
  }
  if (!m_images || full)
    result = m_submit(m_engine, &frame, &ticket);
  if (m_images && result == 0)
  {
    const std::string pass = full ? std::string("full: ") + full : "lean";
    if (pass != m_pass)
      CLog::Log(LOGINFO, "Engine pass: {} (pts={})", pass, pts);
    m_pass = pass;
  }
  if (result == 0)
  {
    DVBRIDGE::pictureSDRBT2020.store(m_outputMode == DVVK_OUTPUT_SDR && m_outputBT2020);
    DVBRIDGE::pictureLLDV.store(m_outputMode == DVVK_OUTPUT_LLDV);
    // The upscaler the engine used (scaler.rs effective): an enlarged picture's, neither side
    // smaller (a resized plan is never the source's own size).
    const unsigned shownW = m_view.Cropped() ? std::lround(m_view.crop[2]) : frame.plan.width;
    const unsigned shownH = m_view.Cropped() ? std::lround(m_view.crop[3]) : frame.plan.height;
    const bool enlarged = frame.plan.dw && frame.plan.dw >= shownW && frame.plan.dh >= shownH &&
                          (frame.plan.dw != shownW || frame.plan.dh != shownH);
    CDVPlaybackInfo::upscaler.store(
        !enlarged ? 0u
        : CDVPlaybackInfo::ENLARGED | (m_scaler == DVVK_SCALER_FSR1_RCAS   ? CDVPlaybackInfo::RCAS
                                       : m_scaler == DVVK_SCALER_FSR1_EASU ? CDVPlaybackInfo::FSR1
                                                                           : 0u));
    PublishSignal(pts);
    PublishHDR10Plus(ticket, pts);
  }
  if (result != 0)
  {
    if (m_reports < 16)
    {
      ++m_reports;
      CLog::Log(LOGWARNING, "Vulkan engine {} frame pts={} ({}): {}x{}{} at {},{}",
                result == -2 ? "does not take this" : "failed on", pts, result,
                geometry.width, geometry.height, frame.plan.has_el ? " + EL" : "", geometry.x, geometry.y);
    }
    return result;
  }
  m_ticket = ticket;
  m_last.overlayBefore = m_last.overlay;
  m_last.overlay = m_guiShown;
  m_last.frame = frame;
  m_last.frame.metadata = nullptr;
  m_last.frame.flags &= ~DVVK_FRAME_LEAN;
  m_last.metadata.assign(static_cast<const unsigned char*>(metadata),
                         static_cast<const unsigned char*>(metadata) + size);
  m_last.outputMode = m_outputMode;
  m_last.view = m_view;
  m_last.valid = true;
  if (m_dmOptions && m_dmStatus)
  {
    // CM4 / L2 per frame: logged when it changes.
    const uint32_t status = m_dmStatus(m_engine);
    if (status != m_lastDmStatus && m_dmReports < 16)
    {
      ++m_dmReports;
      CLog::Log(LOGINFO, "Vulkan engine CM4 pts={}: status {} ({}), {} L2 blocks removed", pts, status & 0xffu,
                (status & 0xffu) == DVVK_CM4_STATUS_APPENDED ? "appended" : "as the stream has it",
                (status >> 8) & 0xffu);
    }
    m_lastDmStatus = status;
  }
  if (cb1)
  {
    m_cb1LastPts = pts;
    ++m_cb1Frames;
  }
  if (m_guiShown && !m_guiDirect) m_guis[m_guiIndex].ticket = ticket;
  // Without implicit fences (an older kernel) nothing waits for the frame on
  // the GPU: the commit would show an unfinished buffer, and Kodi could draw
  // into the GUI framebuffer before the engine has read it. Each ticket is
  // waited for here instead.
  const bool fenced = !m_implicitFailed || !m_implicitFailed(m_engine);
  if (m_async && fenced) return 0;
  // Synchronous: written means GPU complete, and an out-of-range sample
  // rejects the picture, as with the OpenCL engine.
  bool range = false;
  const int done = Complete(ticket, pts, true, range);
  if (done != 1) return DV_VULKAN_FAILED;
  return range ? -4 : 0;
}

int CDVPrivateVulkan::Done(uint64_t ticket, int64_t pts, bool wait)
{
  bool range = false;
  return Complete(ticket, pts, wait, range);
}

int CDVPrivateVulkan::Complete(uint64_t ticket, int64_t pts, bool wait, bool& range)
{
  if (!m_engine) return DV_VULKAN_FAILED;
  if (wait && m_wait(m_engine, ticket, 2000000000ull) != 1)
  {
    CLog::Log(LOGERROR, "Vulkan engine frame pts={} did not complete", pts);
    return DV_VULKAN_FAILED;
  }
  int done = 0;
  uint32_t flags = 0;
  if (m_poll(m_engine, ticket, &done, &flags) != 0) return DV_VULKAN_FAILED;
  if (!done) return wait ? DV_VULKAN_FAILED : 0;
  range = (flags & 3u) != 0;
  if (range && m_rangeReports < 16)
  {
    // Submitted without waiting, the picture is already on its way to the display.
    ++m_rangeReports;
    CLog::Log(LOGERROR, "Vulkan engine range check failed pts={} flags={:#x}{}", pts, flags,
              m_async ? " (already presented)" : "");
  }
  if ((flags & 0x100u) && m_colourReports < 8)
  {
    ++m_colourReports;
    CLog::Log(LOGWARNING, "Vulkan engine: overlay colour out of range, shown clamped (pts={})", pts);
  }
  return 1;
}

void CDVPrivateVulkan::Reset()
{
  // Drains, then drops the surface imports; a failure leaves the engine
  // unusable (its imports kept) until it is closed.
  if (m_engine && !m_failed)
  {
    if (!m_resetChecked)
      m_reset(m_engine);
    else if (m_resetChecked(m_engine, 2000000000ull) != 1)
    {
      m_failed = true;
      CLog::Log(LOGERROR, "Vulkan engine reset failed: the engine stops for this playback");
    }
  }
  m_last.valid = false;
  // CB1's refresh rule starts over: the next picture is a first one.
  m_cb1Frames = 0;
  m_cb1LastPts = 0;
  m_cb1Refresh = true;
  m_reports = 0;
  m_lastDmStatus = UINT32_MAX;
  m_dmReports = 0;
  m_hdr10PlusCoverage = m_hdr10PlusReason = UINT32_MAX;
  m_hdr10PlusReports = 0;
}

bool CDVPrivateVulkan::Close()
{
  if (m_engine)
  {
    // All submitted work, also a frame that failed without a ticket; until
    // then the engine and its inputs stay.
    if (m_drain ? m_drain(m_engine, 2000000000ull) != 1
                : m_ticket && m_wait(m_engine, m_ticket, 2000000000ull) != 1)
      return false;
    m_destroy(m_engine);
    m_engine = nullptr;
    // an engine made again starts in Dolby Vision
    m_outputMode = DVVK_OUTPUT_DV;
    m_outputHLG = false;
    m_outputSDR = false;
    m_outputHDR10Source = false;
    m_outputBT2020 = false;
    m_outputLLDV = {};
    DVBRIDGE::pictureSDRBT2020.store(false);
    DVBRIDGE::pictureLLDV.store(false);
    CDVPlaybackInfo::upscaler.store(0);
    CDVPlaybackInfo::SetTarget({});
    CDVPlaybackInfo::outputTarget.store(0);
    DVBRIDGE::PublishTunnelHDR10(nullptr);
    DVBRIDGE::PublishTunnelHDR10Plus({});
  }
  for (Gui& gui : m_guis)
    ReleaseGui(gui);
  if (m_readFramebuffer) glDeleteFramebuffers(1, &m_readFramebuffer);
  m_readFramebuffer = 0;
  m_guiIndex = 0;
  m_ticket = 0;
  m_guiShown = m_guiDirectSet = false;
  m_last = Submitted{};
  m_failed = false;
  if (m_library) dlclose(m_library);
  m_library = nullptr;
  return true;
}

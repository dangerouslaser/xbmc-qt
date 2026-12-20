/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

#include "ServiceBroker.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "settings/lib/SettingDefinitions.h"
#include "utils/log.h"
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>

namespace DVBRIDGE
{
// Settings > Player > Dolby Vision > Output mode (dvbridge.outputmode). The values are stored in
// guisettings.xml, so they keep their meaning: a new output takes the next free value, is offered
// by OutputModeOptions where the connection has it, and is accepted by SelectOutputSettings below.
enum class OutputMode : int { Standard = 0, HDR10 = 1, Disabled = 2, HDR10Plus = 3, SDR = 4,
                              PlayerLed = 5 };

// Playback preparation latches the preferences. An open settings dialog must not
// change the output encoding of an already running playback session.
inline std::atomic<OutputMode> playbackMode{OutputMode::Standard};

// Settings > Player > Dolby Vision > Automatic fallback (dvbridge.outputfallback), latched
// per video: where the display does not have the selected output, the next one it has is
// used instead (Dolby Vision, the HDR10 conversion, the SDR conversion; the window's
// DVOutput()), so a display without Dolby Vision or HDR shows a Dolby Vision video rightly
// without a visit to the settings.
inline std::atomic<bool> playbackFallback{true};
// The video's base layer is one Kodi itself shows as HDR on an HDR display: 1 HDR10, 2 HLG
// (every profile but 5, whose base layer has Dolby's own colours, and the SDR-compatible
// ones: 0). The stream probe sets it; with it and a display Kodi sends that to as HDR, a
// video whose selected output is missing plays as its base layer rather than converted to
// SDR.
inline std::atomic<int> playbackBaseLayerHDR{1};

// SDR output (OutputMode SDR, or the fallback to it): the Vulkan engine converts to the
// picture of an SDR display (DVVK_OUTPUT_SDR), shown by the bridge's direct scanout as an
// ordinary RGB framebuffer with no tunnel and no HDR signalling. The window sets it for
// the output it begins and clears it at the end; the engine reads it for every frame.
inline std::atomic<bool> playbackSDR{false};
// The SDR output maps to BT.2020 (DVVK_SDR_BT2020, Settings > Player > Dolby Vision > BT.2020
// colours): the window sets it for an SDR output it begins where the engine, the driver and
// the display all have BT.2020 RGB, and clears it when the link refuses it (BT.709 from the
// next picture). The engine reads it for every frame and says of each SDR picture it made
// whether it is BT.2020 (pictureSDRBT2020), which the commit that shows it signals.
inline std::atomic<bool> playbackSDRBT2020{false};
inline std::atomic<bool> pictureSDRBT2020{false};

// HDR10 output through the tunnel: the Vulkan engine's HDR10 (the Master
// Reference conversion, dvvk_set_output_mode) sent as the tunnel's 12-bit
// YCbCr 4:2:2 with DVBRIDGE_TUNNEL_FORMAT hdr10 (linux-9928). The window sets
// it for the output it begins (OutputMode HDR10 where the connector has it)
// and clears it at the end; the engine reads it for every frame.
inline std::atomic<bool> playbackTunnelHDR10{false};
// With it, an HDR10 video the engine shows as it is (DVBRIDGE::PLAIN_HDR10): the engine's
// HDR10 with DVVK_HDR10_SOURCE, the video's own signal.
inline std::atomic<bool> playbackHDR10Source{false};

// Dolby Vision -> HDR10+ (OutputMode HDR10Plus): the tunnel's HDR10 output
// (playbackTunnelHDR10 is set too) with the engine in DVVK_OUTPUT_HDR10PLUS and
// each picture's HDR10+ vendor InfoFrame in the connector's HDR10PLUS_METADATA
// (linux-9932), committed with that picture. The window sets it with
// playbackTunnelHDR10 where the TV and the connector have HDR10+, and
// playbackHDR10PlusFlags (DVVK_HDR10PLUS_*) from the TV's HDR10+ VSVDB.
inline std::atomic<bool> playbackTunnelHDR10Plus{false};
inline std::atomic<uint32_t> playbackHDR10PlusFlags{0};
// Set once the engine could not represent a picture as HDR10+ (or the kernel
// refused the packets): the rest of the title is HDR10 (the Master Reference
// conversion) and the property is cleared. Cleared when the output ends.
inline std::atomic<bool> playbackHDR10PlusFallback{false};

// Player-led Dolby Vision (OutputMode PlayerLed, never chosen by the fallback): the Vulkan
// engine maps the picture to the TV's own target from its Dolby Vision VSVDB (DVVK_OUTPUT_LLDV)
// and the tunnel's 12-bit YCbCr 4:2:2 goes out with DVBRIDGE_TUNNEL_FORMAT lldv (the Dolby VSIF
// with its low-latency bit, no HDR static metadata). The window sets it and the target for the
// output it begins and clears it at the end; the engine reads both for every frame and says
// of each picture it made whether it is player-led (pictureLLDV), which the commit that shows
// it signals.
struct LLDVTarget
{
  float peakNits{0.0f}, minNits{0.0f};
  float primaries[3][2]{}; // R, G, B (x, y), fitted inside BT.2020
  uint32_t edidVersion{0};
  unsigned bits{12}; // useful bits in the 12-bit carrier: 12, or 10 (DV_LLDV_BITS)
  bool operator==(const LLDVTarget&) const = default;
};
inline std::atomic<bool> playbackTunnelLLDV{false};
inline std::atomic<bool> pictureLLDV{false};
// The kernel refused player-led commits on this connection, or the engine the TV's target: it
// is not offered again until Kodi restarts (the window's SupportsTunnelLLDV).
inline std::atomic<bool> lldvUnavailable{false};
namespace detail
{
inline std::mutex lldvLock;
inline LLDVTarget lldvTarget;
} // namespace detail
inline void SetLLDVTarget(const LLDVTarget& target)
{
  std::lock_guard lock(detail::lldvLock);
  detail::lldvTarget = target;
}
inline LLDVTarget CurrentLLDVTarget()
{
  std::lock_guard lock(detail::lldvLock);
  return detail::lldvTarget;
}

// Settings > Player > Dolby Vision > HDR10+ videos (dvbridge.hdr10plussources), latched per
// video: 1 plays HDR10+ titles as Dolby Vision (Profile 8.1 with metadata made from each
// picture's HDR10+, dvvk_hdr10plus_to_dovi), 0 as Kodi plays them today.
inline std::atomic<bool> playbackHDR10PlusToDV{false};

// Settings > Player > Dolby Vision > HDR videos on an SDR display (dvbridge.sdrsources),
// latched per video: HDR10, HDR10+ and HLG videos are converted by the Vulkan engine's SDR
// output where Kodi would tone-map them (true), or left to Kodi's tone mapping.
inline std::atomic<bool> playbackHDRSourcesSDR{true};

// KODI_ENGINE_VIDEO=1, latched per video (DVBRIDGE::EngineVideo). Output mode Off keeps every
// video on Kodi's renderer whatever it says.
inline std::atomic<bool> playbackEngineVideo{false};

// The video OSD's Output mode (CGUIDialogVideoSettings, during playback): another output for
// the playing title alone, applied over the settings above when that title's playback is
// prepared (SelectOutputSettings) and forgotten when playback stops. The settings are not
// changed. The choices are the outputs this display and the engine have for the video
// (TitleOutputOptions): what it is, and the conversions to Dolby Vision, HDR10, HDR10+, SDR.
enum class TitleOutput : int
{
  None = -1,
  DolbyVision = 0,
  HDR10 = 1,
  HDR10Plus = 2,
  HLG = 3,
  SDR = 4,
  PlayerLed = 5, // a Dolby Vision video's player-led Dolby Vision
};
inline const char* TitleOutputName(TitleOutput output)
{
  static constexpr const char* names[]{"Dolby Vision", "HDR10", "HDR10+", "HLG", "SDR",
                                       "Dolby Vision (player-led)"};
  const int index = static_cast<int>(output);
  return index >= 0 && index < 6 ? names[index] : "none";
}

// HDR10 videos as Dolby Vision (TitleOutput DolbyVision of an HDR10 video): each picture with
// dvvk_hdr10_to_dovi's static metadata, where the HDR10+ conversion makes metadata from the
// picture's HDR10+ (playbackHDR10PlusToDV). The same Dolby Vision output only.
inline std::atomic<bool> playbackHDR10ToDV{false};
// HDR10, HDR10+ and HLG videos through the SDR output also where Kodi would show them as HDR
// (TitleOutput SDR of such a video).
inline std::atomic<bool> playbackPlainSDR{false};
// The playing video's pictures carry HDR10+ (the decoder says so): its OSD choices are an
// HDR10+ video's.
inline std::atomic<bool> playbackSourceHDR10Plus{false};

namespace detail
{
struct TitleOverride
{
  std::string path; // the title it was chosen for
  TitleOutput output{TitleOutput::None};
  OutputMode mode{OutputMode::Standard};
  bool hdr10PlusToDV{false};
  bool hdr10ToDV{false};
  bool plainSDR{false};
};
inline std::mutex titleLock;
inline TitleOverride title;
inline std::string titlePath; // the title whose playback was prepared last
// 1 from a choice that restarts the title until the title has configured its video again (a
// stop in between is the restart's), 2 while it plays: the next stop forgets the choice.
inline std::atomic<int> titleState{0};
// A restart for another output (RestartForOutput) is on its way until the title is prepared
// again; then the title's first picture configures the renderer again (OutputReconfigure).
inline std::atomic<bool> outputRestart{false};
inline std::atomic<bool> outputReconfigure{false};
} // namespace detail

// Restarts the playing title where it is for another output (TMSG_MEDIA_RESTART): the video
// OSD's choice, an output refused while the title plays (the tunnel's HDR10 or player-led
// commits, the engine's player-led mode), the engine not starting or refusing the title's
// pictures. The restart reopens the title in the same player, whose renderer stays
// configured while the pictures keep their size and colours, and the window chooses its
// output (SetVideoOutput, BeginDVBridge) only when the renderer is configured: so the
// restarted title's first picture configures it again, once. Restarts for anything else
// (audio passthrough) are Kodi's own and stay as they are. (WinSystemGbmGLESContext)
void RestartForOutput();
#ifdef HAVE_DEBUG_TOOLS
// Debugging: the next engine picture committed is written to this file (raw rows).
void RequestScanoutDump(const std::string& path);
// Debugging: the engine's next frame fails, as an engine failure would (DVPrivateVulkan).
inline std::atomic<bool> debugEngineFailure{false};
#endif

// The render manager: the first picture of a title restarted for another output.
inline bool OutputReconfigure()
{
  return detail::outputReconfigure.exchange(false);
}

// The window: a video configured its output.
inline void TitleOutputConfigured()
{
  int restarting = 1;
  detail::titleState.compare_exchange_strong(restarting, 2);
}

// The window: no video is playing.
inline void TitleOutputIdle()
{
  int playing = 2;
  if (!detail::titleState.compare_exchange_strong(playing, 0))
    return;
  std::lock_guard lock(detail::titleLock);
  detail::title = {};
}

// The video OSD's Output mode (WinSystemGbmGLESContext): offered (two choices or more), the
// filler of its list, the playing title's output now (TitleOutput), and a choice made (true:
// the title restarts).
bool TitleOutputOffered();
void TitleOutputOptions(const std::shared_ptr<const CSetting>& setting,
                        IntegerSettingOptions& list,
                        int& current);
int TitleOutputCurrent();
bool SelectTitleOutput(int output);

// The HDR static metadata (CTA-861.3 type 1 units) of the last tunnel picture
// the engine made in HDR10, for the HDR_OUTPUT_METADATA the tunnel's link
// carries. The film's (L6 or its source peak, L9's primaries), so it changes
// with the film, not the scene.
struct TunnelHDR10Signal
{
  uint16_t primaries[3][2]{}; // R, G, B x, y in 0.00002
  uint16_t white[2]{};
  uint16_t maxLuminance{0};   // cd/m2
  uint16_t minLuminance{0};   // 0.0001 cd/m2
  uint16_t maxCll{0}, maxFall{0};
  bool operator==(const TunnelHDR10Signal&) const = default;
};

namespace detail
{
inline std::mutex tunnelSignalLock;
inline TunnelHDR10Signal tunnelSignal;
inline bool tunnelSignalValid{false};
} // namespace detail

// The engine, after each frame: the picture's signal, or nullptr (a Dolby Vision picture).
inline void PublishTunnelHDR10(const TunnelHDR10Signal* signal)
{
  std::lock_guard lock(detail::tunnelSignalLock);
  detail::tunnelSignalValid = signal != nullptr;
  detail::tunnelSignal = signal ? *signal : TunnelHDR10Signal{};
}

// The window, at the flip: whether the last picture is HDR10, and its signal.
inline bool CurrentTunnelHDR10(TunnelHDR10Signal& signal)
{
  std::lock_guard lock(detail::tunnelSignalLock);
  signal = detail::tunnelSignal;
  return detail::tunnelSignalValid;
}

// The HDR10+ packet of the last tunnel picture (DVVK_OUTPUT_HDR10PLUS), for the
// HDR10PLUS_METADATA of the commit that shows it.
struct TunnelHDR10PlusPacket
{
  enum class State
  {
    None, // no HDR10+ (not an HDR10+ picture, or the fallback to HDR10): the property is 0
    Keep, // no statistics for this picture yet: the property stays as it is
    Send, // vsif: the picture's 31-byte HDR10+ vendor InfoFrame
  };
  State state{State::None};
  uint8_t vsif[31]{};
};

namespace detail
{
inline TunnelHDR10PlusPacket tunnelPacket;
} // namespace detail

// The engine, after each frame.
inline void PublishTunnelHDR10Plus(const TunnelHDR10PlusPacket& packet)
{
  std::lock_guard lock(detail::tunnelSignalLock);
  detail::tunnelPacket = packet;
}

// The window, at the flip.
inline TunnelHDR10PlusPacket CurrentTunnelHDR10Plus()
{
  std::lock_guard lock(detail::tunnelSignalLock);
  return detail::tunnelPacket;
}

// Settings > Player > Dolby Vision > Output mode: the values this connection
// has (settings.xml's "dvbridgeoutputmodes" filler, WinSystemGbmGLESContext).
void OutputModeOptions(const std::shared_ptr<const CSetting>& setting,
                       IntegerSettingOptions& list,
                       int& current);

// Settings > Player > Dolby Vision > HDR10+ videos is shown: a Dolby Vision TV on this
// connection and an engine that converts HDR10+ (settings condition "dvbridgehdr10plustodv",
// WinSystemGbmGLESContext).
bool HDR10PlusToDVAvailable(const std::string& condition,
                            const std::string& value,
                            const std::shared_ptr<const CSetting>& setting);

// A Dolby Vision video's output here is Dolby Vision itself (the window's DVOutput): not
// one of the conversions the fallback puts in its place, which an HDR10+ video played as
// Dolby Vision (dvbridge.hdr10plussources) must not get instead of its own HDR10+.
bool DolbyVisionOutput();

// The SDR output's settings are shown: this connection and the engine have it (settings
// condition "dvbridgesdroutput", WinSystemGbmGLESContext).
bool SDROutputAvailable(const std::string& condition,
                        const std::string& value,
                        const std::shared_ptr<const CSetting>& setting);

// The SDR display setting is shown: the SDR output's settings are, and the engine library takes
// CroqueMr's CB1 targets (dvvk_sdr_flags), or one is saved (so it can be set back). Settings
// condition "dvbridgesdrtarget"; "dvbridgesdrbt2020" the same for BT.2020 colours.
bool SDRTargetAvailable(const std::string& condition,
                        const std::string& value,
                        const std::shared_ptr<const CSetting>& setting);
bool SDRBT2020Available(const std::string& condition,
                        const std::string& value,
                        const std::shared_ptr<const CSetting>& setting);
// Picture upscaling is shown: the engine library has the upscaler (dvvk_set_scaler), or one is
// saved (settings condition "dvbridgeupscaler", DVPrivateVulkan).
bool UpscalerAvailable(const std::string& condition,
                       const std::string& value,
                       const std::shared_ptr<const CSetting>& setting);
// The HDR10 conversion's Rendering Reference settings are shown: this connection has the HDR10
// output and the engine library takes DVVK_HDR10_TARGET, or Rendering Reference is saved (so it
// can be set back). Settings condition "dvbridgehdr10target", WinSystemGbmGLESContext; the
// filler of the same name gives the display's peak and custom black values.
bool HDR10TargetAvailable(const std::string& condition,
                          const std::string& value,
                          const std::shared_ptr<const CSetting>& setting);
void HDR10TargetOptions(const std::shared_ptr<const CSetting>& setting,
                        IntegerSettingOptions& list,
                        int& current);
// The values of the custom SDR display's white, gamma and black (settings.xml's
// "dvbridgesdrcustom" filler).
void SDRCustomOptions(const std::shared_ptr<const CSetting>& setting,
                      IntegerSettingOptions& list,
                      int& current);

// path: the title whose playback is prepared (the video OSD's choice is that title's).
inline void SelectOutputSettings(const std::string& path)
{
  const auto component = CServiceBroker::GetSettingsComponent();
  const auto settings = component ? component->GetSettings() : nullptr;
  const int mode = settings ? settings->GetInt("dvbridge.outputmode") : 0;
  switch (static_cast<OutputMode>(mode))
  {
    case OutputMode::Standard:
    case OutputMode::HDR10:
    case OutputMode::Disabled:
    case OutputMode::HDR10Plus:
    case OutputMode::SDR:
    case OutputMode::PlayerLed:
      playbackMode.store(static_cast<OutputMode>(mode));
      break;
    default:
      playbackMode.store(OutputMode::Standard);
      break;
  }
  playbackFallback.store(!settings || settings->GetBool("dvbridge.outputfallback"));
  playbackHDR10PlusToDV.store(settings && settings->GetInt("dvbridge.hdr10plussources") == 1);
  playbackHDRSourcesSDR.store(!settings || settings->GetInt("dvbridge.sdrsources") == 0);
  const char* engineVideo = std::getenv("KODI_ENGINE_VIDEO");
  const bool forced = engineVideo && std::strcmp(engineVideo, "1") == 0;
  const bool off = mode == static_cast<int>(OutputMode::Disabled);
  playbackEngineVideo.store(forced && !off);
  if (forced && off)
    CLog::Log(LOGINFO,
              "Engine video: the output mode is Off: this title plays through Kodi's renderer");
  playbackHDR10ToDV.store(false);
  playbackPlainSDR.store(false);
  playbackSourceHDR10Plus.store(false);
  detail::outputReconfigure.store(detail::outputRestart.exchange(false));
  std::lock_guard lock(detail::titleLock);
  detail::titlePath = path;
  if (detail::title.output == TitleOutput::None)
    return;
  if (detail::title.path != path)
  {
    // Another title (the next one of a playlist, or the restart did not happen).
    detail::title = {};
    detail::titleState = 0;
    return;
  }
  playbackMode.store(detail::title.mode);
  playbackHDR10PlusToDV.store(detail::title.hdr10PlusToDV);
  playbackHDR10ToDV.store(detail::title.hdr10ToDV);
  playbackPlainSDR.store(detail::title.plainSDR);
  if (detail::title.plainSDR)
    playbackHDRSourcesSDR.store(true);
  CLog::Log(LOGINFO, "DVBridge: this title's output from the video OSD: {} (output mode {})",
            TitleOutputName(detail::title.output), static_cast<int>(detail::title.mode));
}

// GUI white in the menu output (dvbridge.menubrightness). Read live, as the setting can change while
// the menu is shown.
inline float MenuWhiteNits()
{
  const auto component = CServiceBroker::GetSettingsComponent();
  const auto settings = component ? component->GetSettings() : nullptr;
  const int nits = settings ? settings->GetInt("dvbridge.menubrightness") : 400;
  switch (nits)
  {
    case 203:
    case 300:
    case 500:
    case 600:
    case 800:
      return static_cast<float>(nits);
    default:
      return 400.0f;
  }
}

// Read live: the menu output follows the settings without a playback.
inline bool MenuModeEnabled()
{
  const auto component = CServiceBroker::GetSettingsComponent();
  const auto settings = component ? component->GetSettings() : nullptr;
  return settings && settings->GetBool("dvbridge.menumode") &&
         settings->GetInt("dvbridge.outputmode") == static_cast<int>(OutputMode::Standard);
}

// Menu look (Dolby Vision menu only), read live like the brightness.
inline float MenuSaturation()
{
  const auto component = CServiceBroker::GetSettingsComponent();
  const auto settings = component ? component->GetSettings() : nullptr;
  const int percent = settings ? settings->GetInt("dvbridge.menusaturation") : 100;
  return percent >= 50 && percent <= 200 ? percent / 100.0f : 1.0f;
}

inline unsigned MenuGamma()
{
  const auto component = CServiceBroker::GetSettingsComponent();
  const auto settings = component ? component->GetSettings() : nullptr;
  const int gamma = settings ? settings->GetInt("dvbridge.menugamma") : 0;
  return gamma >= 0 && gamma <= 2 ? static_cast<unsigned>(gamma) : 0u;
}

inline bool MenuWideColour()
{
  const auto component = CServiceBroker::GetSettingsComponent();
  const auto settings = component ? component->GetSettings() : nullptr;
  return settings && settings->GetBool("dvbridge.menuwidecolour");
}

inline bool EnhancedInfoEnabled()
{
  const auto component = CServiceBroker::GetSettingsComponent();
  const auto settings = component ? component->GetSettings() : nullptr;
  return settings && settings->GetBool("dvbridge.enhancedinfo");
}
} // namespace DVBRIDGE

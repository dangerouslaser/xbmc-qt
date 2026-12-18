/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include "ServiceBroker.h"
#include "cores/VideoSettings.h"
#include "settings/MediaSettings.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "settings/lib/ISettingCallback.h"
#include "settings/lib/Setting.h"
#include "settings/SettingsContainer.h"
#include "utils/StringUtils.h"
#include "utils/log.h"

#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

/*!
 * Settings > Player > Dolby Vision: the settings the Vulkan engine path reads
 * through the environment (normally set by native-dv.env). The values are
 * applied once at window-system start, before any playback, and again whenever
 * a setting changes; they take precedence over native-dv.env. Every managed
 * variable is defined at start, so a later change only replaces an existing
 * value and never grows the environment table that other threads may be
 * reading. Each is read when a video starts (the engine is made per video).
 *
 * The other Dolby Vision settings are read by Kodi itself: dvbridge.outputmode
 * and dvbridge.enhancedinfo (DVOutputSettings.h, per video), the menu output's
 * (live).
 */
namespace DVEngineSettings
{
using Values = std::vector<std::pair<const char*, std::string>>;
using Settings = std::shared_ptr<CSettings>;
struct Mapping
{
  const char* setting;
  Values (*values)(const Settings& settings);
};

inline Values Bool(const Settings& settings, const char* id, const Values& on, const Values& off)
{
  return settings->GetBool(id) ? on : off;
}

// HDR10 Rendering Reference's black: CroqueMr's CB1 presets OLED 0, LCD 0.005, projector 0.05
// cd/m2, or the custom value (0.0001 cd/m2 in the setting).
inline Values HDR10TargetBlack(const Settings& s)
{
  static constexpr const char* presets[] = {"0", "0.005", "0.05"};
  const int preset = s->GetInt("dvbridge.hdr10black");
  if (preset >= 0 && preset <= 2)
    return {{"DV_HDR10_TARGET_BLACK", presets[preset]}};
  const int black = s->GetInt("dvbridge.hdr10blackcustom");
  return {{"DV_HDR10_TARGET_BLACK",
           StringUtils::Format("{:.4f}", (black >= 0 && black <= 5000 ? black : 0) / 10000.0)}};
}

inline const std::vector<Mapping>& Mappings()
{
  static const std::vector<Mapping> mappings = {
      // Video
      // Enhancement layer upscaling: Annex B (Master Reference) or Bilinear (DVPrivateVulkan:
      // cb1_contract and plan.el_scaler).
      {"dvbridge.elupscaler",
       [](const Settings& s) -> Values {
         return {{"DV_EL_SCALER", s->GetInt("dvbridge.elupscaler") == 1 ? "bilinear" : "annexb"}};
       }},
      // Dolby Vision metadata: Original, CM4.0 auto (CB1's Auto 2 with the TV's peak; Auto by
      // the mastering peak without one), CM4.0 always (DVPrivateVulkan DmOptions).
      // Picture upscaling of enlarged pictures, for sources of 1080p and above and smaller ones
      // (DVPrivateVulkan SelectScaler: dvvk_set_scaler).
      {"dvbridge.upscalerhd",
       [](const Settings& s) -> Values {
         static constexpr const char* methods[] = {"bilinear", "fsr1", "fsr1-sharp"};
         const int method = s->GetInt("dvbridge.upscalerhd");
         return {{"DV_UPSCALER", methods[method >= 0 && method <= 2 ? method : 0]}};
       }},
      {"dvbridge.upscalersd",
       [](const Settings& s) -> Values {
         static constexpr const char* methods[] = {"bilinear", "fsr1", "fsr1-sharp"};
         const int method = s->GetInt("dvbridge.upscalersd");
         return {{"DV_UPSCALER_SD", methods[method >= 0 && method <= 2 ? method : 0]}};
       }},
      {"dvbridge.dvmetadata",
       [](const Settings& s) -> Values {
         switch (s->GetInt("dvbridge.dvmetadata"))
         {
           case 1:
             return {{"DV_VULKAN_CM4", "auto2"}};
           case 2:
             return {{"DV_VULKAN_CM4", "always"}};
           default:
             return {{"DV_VULKAN_CM4", "off"}};
         }
       }},
      {"dvbridge.removel2",
       [](const Settings& s) { return Bool(s, "dvbridge.removel2", {{"DV_VULKAN_NO_L2", "1"}},
                                           {{"DV_VULKAN_NO_L2", "0"}}); }},
      // 0: from the TV's EDID (DVPrivateVulkan).
      {"dvbridge.tvpeak",
       [](const Settings& s) -> Values {
         const int nits = s->GetInt("dvbridge.tvpeak");
         return {{"DV_VULKAN_TV_PEAK",
                  std::to_string(nits > 0 && nits <= 10000 ? nits : 0)}};
       }},
      // SDR output's display (DVPrivateVulkan SdrMode): its white, and BT.1886 or a 2.2 power.
      {"dvbridge.sdrbrightness",
       [](const Settings& s) -> Values {
         const int nits = s->GetInt("dvbridge.sdrbrightness");
         return {{"DV_SDR_WHITE", std::to_string(nits >= 40 && nits <= 1000 ? nits : 203)}};
       }},
      {"dvbridge.sdrgamma",
       [](const Settings& s) -> Values {
         return {{"DV_SDR_GAMMA", s->GetInt("dvbridge.sdrgamma") == 1 ? "2.2" : "bt1886"}};
       }},
      // ... or another display (DVPrivateVulkan SdrDisplay): the two settings above (default),
      // CroqueMr's CB1 Reference and Bright room, or a custom one; and BT.2020 colours
      // (WinSystemGbmGLESContext SDRBT2020).
      {"dvbridge.sdrtarget",
       [](const Settings& s) -> Values {
         static constexpr const char* targets[] = {"default", "reference", "brightroom", "custom"};
         const int target = s->GetInt("dvbridge.sdrtarget");
         return {{"DV_SDR_TARGET", targets[target >= 0 && target <= 3 ? target : 0]}};
       }},
      {"dvbridge.sdrcustomwhite",
       [](const Settings& s) -> Values {
         const int nits = s->GetInt("dvbridge.sdrcustomwhite");
         return {{"DV_SDR_CUSTOM_WHITE", std::to_string(nits >= 20 && nits <= 500 ? nits : 100)}};
       }},
      // (thousandths in the settings, as the engine takes the gamma)
      {"dvbridge.sdrcustomgamma",
       [](const Settings& s) -> Values {
         const int gamma = s->GetInt("dvbridge.sdrcustomgamma");
         return {{"DV_SDR_CUSTOM_GAMMA", StringUtils::Format("{:.3f}", (gamma >= 1800 && gamma <= 2800
                                                                        ? gamma : 2400) / 1000.0)}};
       }},
      {"dvbridge.sdrcustomblack",
       [](const Settings& s) -> Values {
         const int black = s->GetInt("dvbridge.sdrcustomblack");
         return {{"DV_SDR_CUSTOM_BLACK",
                  StringUtils::Format("{:.3f}", (black >= 0 && black <= 5000 ? black : 0) / 1000.0)}};
       }},
      {"dvbridge.sdrbt2020",
       [](const Settings& s) { return Bool(s, "dvbridge.sdrbt2020", {{"DV_SDR_BT2020", "1"}},
                                           {{"DV_SDR_BT2020", "0"}}); }},
      // The HDR10 conversion: Master Reference (the default) or Rendering Reference to the
      // display described here (DVPrivateVulkan Hdr10Target).
      {"dvbridge.hdr10method",
       [](const Settings& s) -> Values {
         return {{"DV_HDR10_TARGET", s->GetInt("dvbridge.hdr10method") == 1 ? "1" : "0"}};
       }},
      {"dvbridge.hdr10peak",
       [](const Settings& s) -> Values {
         const int nits = s->GetInt("dvbridge.hdr10peak");
         return {{"DV_HDR10_TARGET_PEAK", std::to_string(nits >= 50 && nits <= 10000 ? nits : 1000)}};
       }},
      {"dvbridge.hdr10black", HDR10TargetBlack},
      {"dvbridge.hdr10blackcustom", HDR10TargetBlack},
      {"dvbridge.hdr10gamut",
       [](const Settings& s) -> Values {
         const int gamut = s->GetInt("dvbridge.hdr10gamut");
         return {{"DV_HDR10_TARGET_GAMUT", gamut == 1 ? "bt709" : gamut == 3 ? "bt2020" : "p3"}};
       }},
      // Performance (Kodi's GUI composition over the video)
      {"dvbridge.guicache",
       [](const Settings& s) { return Bool(s, "dvbridge.guicache", {{"DV_PRIVATE_GUI_CACHE", "1"}},
                                           {{"DV_PRIVATE_GUI_CACHE", "0"}}); }},
      {"dvbridge.homecache",
       [](const Settings& s) { return Bool(s, "dvbridge.homecache",
                                           {{"DV_PRIVATE_GUI_CACHE_HOME", "1"}},
                                           {{"DV_PRIVATE_GUI_CACHE_HOME", "0"}}); }},
      {"dvbridge.halfgui",
       [](const Settings& s) { return Bool(s, "dvbridge.halfgui", {{"DV_PRIVATE_GUI_HALF", "1"}},
                                           {{"DV_PRIVATE_GUI_HALF", "0"}}); }},
      // Diagnostics (the Vulkan engine's own, options.rs; read when an engine is made)
      // Every 60th frame rendered again by the engine's staged reference route and compared.
      {"dvbridge.verify",
       [](const Settings& s) { return Bool(s, "dvbridge.verify", {{"DVVK_VERIFY", "60"}},
                                           {{"DVVK_VERIFY", "0"}}); }},
      // Kodi's first-480-frame startup timing lines and the engine's per-frame deadline JSON.
      {"dvbridge.frametrace",
       [](const Settings& s) { return Bool(s, "dvbridge.frametrace",
                                           {{"DV_PRIVATE_FRAME_TIMING", "1"}, {"DVVK_DEADLINE_TRACE", "1"}},
                                           {{"DV_PRIVATE_FRAME_TIMING", "0"}, {"DVVK_DEADLINE_TRACE", "0"}}); }},
      // GPU time per pass over 120 frames.
      {"dvbridge.gputiming",
       [](const Settings& s) { return Bool(s, "dvbridge.gputiming", {{"DVVK_PROFILE", "1"}},
                                           {{"DVVK_PROFILE", "0"}}); }},
  };
  return mappings;
}

/*!
 * Settings of YBLOD 0.3 that 0.4.0 removed with the OpenCL engine and the
 * compatibility renderer. Kodi keeps no values for settings it does not
 * define; the migration below saves the settings once so these are dropped
 * from guisettings.xml instead of lingering until the next change.
 */
inline constexpr const char* kRemovedSettings[] = {
    "dvbridge.engine",        "dvbridge.vulkan",     "dvbridge.elnearest",
    "dvbridge.letterboxskip", "dvbridge.inlineoverlay", "dvbridge.tablecache",
    "dvbridge.packahead",     "dvbridge.chromaupscaler", "dvbridge.qsvmode",
    "dvbridge.matchhardware",
};
// 2 (0.4.0): the Vulkan-only menu. 3: Kodi's own tone mapping, which shows the HDR videos the
// SDR conversion does not take, is Hable where it was saved as off.
inline constexpr int kSettingsVersion = 3;

inline void Apply(const Values& values)
{
  for (const auto& [name, value] : values)
  {
    const char* current = std::getenv(name);
    if (!current || value != current)
      setenv(name, value.c_str(), 1);
  }
}

class Callback : public ISettingCallback
{
public:
  void OnSettingChanged(const std::shared_ptr<const CSetting>& setting) override
  {
    if (!setting)
      return;
    const auto settings = CServiceBroker::GetSettingsComponent()->GetSettings();
    for (const auto& mapping : Mappings())
      if (setting->GetId() == mapping.setting)
      {
        const Values values = mapping.values(settings);
        Apply(values);
        for (const auto& [name, value] : values)
          CLog::Log(LOGINFO, "Dolby Vision setting {}: {}={}", mapping.setting, name, value);
      }
  }
};

//! Apply all settings and watch for changes. Call once settings are loaded.
inline void Register()
{
  static bool registered = false;
  const auto component = CServiceBroker::GetSettingsComponent();
  const auto settings = component ? component->GetSettings() : nullptr;
  if (registered || !settings)
    return;
  registered = true;
  SettingsContainer ids;
  for (const auto& mapping : Mappings())
  {
    Apply(mapping.values(settings));
    ids.insert(mapping.setting);
  }
  static Callback callback;
  settings->RegisterCallback(&callback, ids);
  CLog::Log(LOGINFO, "Dolby Vision settings applied ({} settings)", ids.size());
  if (const int version = settings->GetInt("dvbridge.settingsversion"); version < kSettingsVersion)
  {
    // Every profile's first save wrote the tone mapping method's old default, off: an HDR
    // video on an SDR display then plays washed out. (A user who chose off chooses it again.)
    auto& video = CMediaSettings::GetInstance().GetDefaultVideoSettings();
    if (version < 3 && video.m_ToneMapMethod == VS_TONEMAPMETHOD_OFF)
    {
      video.m_ToneMapMethod = VS_TONEMAPMETHOD_HABLE;
      CLog::Log(LOGINFO, "Tone mapping method: Hable instead of off (settings version 3)");
    }
    settings->SetInt("dvbridge.settingsversion", kSettingsVersion);
    settings->Save();
    std::string removed;
    for (const char* id : kRemovedSettings)
      removed += std::string(removed.empty() ? "" : ", ") + id;
    CLog::Log(LOGINFO, "Dolby Vision settings migrated to version {}: removed {}", kSettingsVersion,
              removed);
  }
}
} // namespace DVEngineSettings

/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

class CDVDStreamInfo;
class CVideoSettings;
class VideoPicture;

namespace DVBRIDGE
{
// Keep software metadata probes and ordinary HDR/SDR playback on Kodi's path.
constexpr bool Eligible(bool standardDVDisplay, bool transportAvailable,
                        bool dolbySource, bool softwareProbe, bool interlaced, bool stereo)
{
  return standardDVDisplay && transportAvailable && dolbySource &&
         !softwareProbe && !interlaced && !stereo;
}

bool WantsNativeOutput(const CDVDStreamInfo& stream);
bool WantsNativeOutput(const VideoPicture* picture);
// HDR10+ videos play as Dolby Vision here: the setting, the Dolby Vision output and the
// engine's converter (the decoder's terms for it).
bool ConvertsHDR10Plus();
// The stream is an HDR10+ one that will play as Dolby Vision: it starts as one that has it.
bool ExpectsHDR10PlusOutput(const CDVDStreamInfo& stream);

// VideoPicture::doviPlain: the picture's metadata was made for a video without Dolby Vision
// that the SDR output shows (HDR10 or HDR10+, whose codes are PQ; or HLG), or that the engine
// shows as it is (EngineVideo): an SDR video through the SDR output, an HDR10 one as HDR10.
enum : unsigned char
{
  PLAIN_NONE = 0,
  PLAIN_PQ = 1,
  PLAIN_HLG = 2,
  PLAIN_SDR = 3,
  PLAIN_HDR10 = 4
};
// HDR10, HDR10+ and HLG videos are shown by the SDR output here (the window's
// PlainSourceSDR): the display is one Kodi would tone-map this video for (hlg: an HLG one).
bool PlainSourceOutput(bool hlg);
// KODI_ENGINE_VIDEO=1, unless the output mode is Off: the engine shows SDR videos
// (EngineSDROutput) and, where the TV takes HDR10, HDR10 ones (EngineHDR10Output). A video or setting it does not take plays through
// Kodi's renderer, with a log line saying why.
bool EngineVideo();
bool EngineSDROutput();
bool EngineHDR10Output();
// The video settings the engine does not apply to such a video (nullptr: none of them).
const char* EngineVideoRefuses(const CVideoSettings& settings);
// A video the engine shows cannot go on there: the title restarts where it is through
// Kodi's renderer, and the next one tries the engine again.
void DeclineEngineVideo(const char* reason);

// Set around a refresh-rate switch made for a stream that will use native output, so the
// window system can leave the mode change for the bridge's first commit (one HDMI change).
void ExpectNativeOutput(bool expected);
bool NativeOutputExpected();
// Set around any refresh-rate switch made for a video stream.
void ExpectVideoModeset(bool expected);
bool VideoModesetExpected();
} // namespace DVBRIDGE

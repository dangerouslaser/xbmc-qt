/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include "DRMObject.h"
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace DVBRIDGE
{
struct TunnelHDR10Signal;
struct TunnelHDR10PlusPacket;
}

namespace KODI::WINDOWING::GBM
{
class CDRMAtomic;

class CDVBridgeState
{
public:
  /* tunnel: the output is the Dolby Vision tunnel (also with its HDR10 formats). Without
   * it (SDR output) the frames are ordinary RGB pictures on an ordinary signal: the
   * connector needs none of the tunnel's properties, the tunnel is staged off where there
   * is one, HDR metadata and colorimetry to none, and the link's depth and RGB range stay
   * the desktop's. */
  bool Capture(CDRMAtomic& drm, bool tunnel = true);
  bool Tunnel() const { return m_tunnel; }
  bool Stage(CDRMAtomic& drm, bool restore);
  void RestoreSDR();
  void Restored() { m_saved.clear(); m_owner = nullptr; m_connector = nullptr; }
  bool Captured() const { return !m_saved.empty(); }
  /* What the tunnel's pictures are, from the next Stage: Dolby Vision
   * (nullptr), or HDR10 with its static metadata (DVBRIDGE_TUNNEL_FORMAT
   * hdr10 and an HDR_OUTPUT_METADATA blob, linux-9928), or with lldv (and
   * no hdr10) player-led Dolby Vision (DVBRIDGE_TUNNEL_FORMAT lldv, no HDR
   * metadata). False when the connector has no such format. changed: the
   * format or the metadata differs from the last Stage's, which the kernel
   * makes a modeset. */
  bool SetSignal(CDRMAtomic& drm, const DVBRIDGE::TunnelHDR10Signal* hdr10, bool lldv,
                 bool& changed);
  /* The connector takes HDR10 tunnel pictures (DVBRIDGE_TUNNEL_FORMAT's hdr10). */
  static bool SupportsHDR10(CDRMObject& connector);
  /* ... and player-led Dolby Vision (its lldv). */
  static bool SupportsLLDV(CDRMObject& connector);
  /* The HDR10+ packet of the next Stage (linux-9932's HDR10PLUS_METADATA, a
   * 31-byte HDR10+ vendor InfoFrame blob), after SetSignal: nullptr or None
   * 0, Keep the current one, Send a new blob. Only with an HDR10 signal (the
   * kernel refuses HDR10+ in the Dolby Vision formats). toggled: HDR10+ turns
   * on or off with it, which the kernel makes a modeset. False when the
   * connector has no such property and a packet is to be sent. */
  bool SetHDR10Plus(CDRMAtomic& drm, const DVBRIDGE::TunnelHDR10PlusPacket* packet, bool& toggled);
  /* The connector has HDR10PLUS_METADATA. */
  static bool SupportsHDR10Plus(CDRMObject& connector);
  /* An ordinary picture's gamut from the next Stage: BT.2020 (Colorspace BT2020_RGB) or
   * BT.709 (Default). changed: the commit changes it, which the kernel makes a modeset.
   * False when the connector cannot signal it. The tunnel's is always Default. */
  bool SetSDRGamut(CDRMAtomic& drm, bool bt2020, bool& changed);
  /* A commit with this state sends an HDR10+ packet. */
  bool HDR10PlusStaged();

private:
  struct Property
  {
    CDRMObject* object;
    std::string name;
    uint64_t original;
    uint64_t transport;
    CDRMPropertyBlob blob;
  };
  Property* Find(const char* name);
  std::vector<Property> m_saved;
  CDRMAtomic* m_owner = nullptr;
  CDRMObject* m_connector = nullptr;
  bool m_tunnel = true;
  // the HDR10 signal staged, and its blob (kept until the next one: the
  // kernel holds its own reference once a commit uses it)
  std::optional<std::array<uint16_t, 12>> m_hdr10;
  CDRMPropertyBlob m_hdr10Blob;
  // the HDR10+ packet staged (the kernel keeps its own reference once committed)
  CDRMPropertyBlob m_hdr10PlusBlob;
};
}

/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "DVBridgeState.h"
#include "DRMAtomic.h"
#include "cores/VideoPlayer/DVDCodecs/Video/DVOutputSettings.h"
#include "utils/log.h"

#include <cstring>
#include <utility>

using namespace KODI::WINDOWING::GBM;

bool CDVBridgeState::Capture(CDRMAtomic& drm, bool tunnel)
{
  if (Captured())
    return false;
  auto* connector = drm.GetConnector();
  auto* crtc = drm.GetCrtc();
  auto* plane = drm.GetGuiPlane() ? drm.GetGuiPlane() : drm.GetVideoPlane();
  if (!connector || !crtc || !plane || (drm.GetGuiPlane() && drm.GetVideoPlane()))
    return false;
  // The tunnel is off now (it is this state's to turn on); without one, nothing to be off.
  if (const auto lab = connector->GetPropertyValue("DVBRIDGE_DV_STANDARD_LAB");
      tunnel ? lab != 0 : lab.value_or(0) != 0)
    return false;

  std::vector<Property> saved;
  const auto save = [&](CDRMObject* object, const char* name, uint64_t transport,
                        bool required, bool blob, const char* enumName = nullptr) {
    auto value = object->GetPropertyValue(name);
    if (!value)
      return !required;
    if (enumName)
    {
      auto selected = object->GetPropertyEnumValue(name, enumName);
      if (!selected)
        return false;
      transport = *selected;
    }
    Property property{object, name, *value, transport, {}};
    if (blob && *value)
    {
      auto* original = drmModeGetPropertyBlob(drm.GetFileDescriptor(), *value);
      if (!original)
        return false;
      property.blob = CDRMPropertyBlob(drm.GetFileDescriptor(), original->data, original->length);
      drmModeFreePropertyBlob(original);
      if (!property.blob.IsValid())
        return false;
      property.original = property.blob.Get();
    }
    saved.push_back(std::move(property));
    return true;
  };

  // linux-9928: what the tunnel's pictures are (Dolby Vision until SetSignal)
  if (!save(connector, "DVBRIDGE_TUNNEL_FORMAT", 0, false, false, "dolby-vision"))
    return false;
  // linux-9932: no HDR10+ packet until the engine makes one; none after the restore either
  // (the GUI never sends HDR10+, and a stale blob id may be gone).
  if (!save(connector, "HDR10PLUS_METADATA", 0, false, false))
    return false;
  // The tunnel: on, 8 bits a channel, full range (its bytes must arrive as they are). An
  // ordinary picture (SDR output): the tunnel off where there is one, and the link's depth
  // and RGB range as the desktop has them (Kodi's limited range setting is the engine's
  // too). Both: no HDR metadata, default colorimetry.
  if (!(tunnel ? save(connector, "DVBRIDGE_DV_STANDARD_LAB", 1, true, false) &&
                     save(connector, "HDR_OUTPUT_METADATA", 0, true, true) &&
                     save(connector, "max bpc", 8, true, false) &&
                     save(connector, "Broadcast RGB", 0, true, false, "Full") &&
                     save(connector, "Colorspace", 0, true, false, "Default")
               : save(connector, "DVBRIDGE_DV_STANDARD_LAB", 0, false, false) &&
                     save(connector, "HDR_OUTPUT_METADATA", 0, false, true) &&
                     (!connector->SupportsProperty("Colorspace") ||
                      save(connector, "Colorspace", 0, false, false, "Default"))) ||
      !save(crtc, "CTM", 0, false, true) ||
      !save(crtc, "GAMMA_LUT", 0, false, true) ||
      !save(crtc, "DEGAMMA_LUT", 0, false, true) ||
      !save(crtc, "VRR_ENABLED", 0, false, false) ||
      !save(plane, "rotation", DRM_MODE_ROTATE_0, false, false) ||
      !save(plane, "alpha", 65535, false, false) ||
      !save(plane, "COLOR_PIPELINE", 0, false, false) ||
      !save(plane, "pixel blend mode", 0, false, false, "None"))
    return false;

  // Do not silently corrupt tunnel bytes with another plane or hardware cursor.
  auto* planes = drmModeGetPlaneResources(drm.GetFileDescriptor());
  if (!planes)
    return false;
  bool safe = true;
  for (uint32_t i = 0; i < planes->count_planes; ++i)
  {
    auto* other = drmModeGetPlane(drm.GetFileDescriptor(), planes->planes[i]);
    if (!other)
    {
      safe = false;
      break;
    }
    safe &= other->plane_id == plane->GetId() || other->crtc_id != crtc->GetCrtcId();
    drmModeFreePlane(other);
  }
  drmModeFreePlaneResources(planes);
  if (!safe)
    return false;
  // (an ordinary output on a connector with none of these properties still has the plane's)
  if (saved.empty())
    return false;
  m_saved = std::move(saved);
  m_owner = &drm;
  m_connector = connector;
  m_tunnel = tunnel;
  m_hdr10.reset();
  m_hdr10Blob = CDRMPropertyBlob();
  m_hdr10PlusBlob = CDRMPropertyBlob();
  if (auto* hdr10plus = Find("HDR10PLUS_METADATA"))
    hdr10plus->original = 0;
  return true;
}

CDVBridgeState::Property* CDVBridgeState::Find(const char* name)
{
  for (auto& property : m_saved)
    if (property.name == name)
      return &property;
  return nullptr;
}

bool CDVBridgeState::SupportsHDR10(CDRMObject& connector)
{
  return connector.SupportsProperty("DVBRIDGE_DV_STANDARD_LAB") &&
         connector.GetPropertyEnumValue("DVBRIDGE_TUNNEL_FORMAT", "hdr10").has_value();
}

bool CDVBridgeState::SupportsLLDV(CDRMObject& connector)
{
  return connector.SupportsProperty("DVBRIDGE_DV_STANDARD_LAB") &&
         connector.GetPropertyEnumValue("DVBRIDGE_TUNNEL_FORMAT", "lldv").has_value();
}

bool CDVBridgeState::SetSignal(CDRMAtomic& drm, const DVBRIDGE::TunnelHDR10Signal* hdr10,
                               bool lldv, bool& changed)
{
  changed = false;
  lldv = lldv && !hdr10;
  if (!Captured() || m_owner != &drm)
    return false;
  // An ordinary picture has no tunnel format and no HDR metadata to change.
  if (!m_tunnel)
    return !hdr10 && !lldv;
  auto* format = Find("DVBRIDGE_TUNNEL_FORMAT");
  auto* metadata = Find("HDR_OUTPUT_METADATA");
  if (!format)
    return !hdr10 && !lldv; // a kernel before linux-9928: Dolby Vision only
  const auto value = format->object->GetPropertyEnumValue(
      "DVBRIDGE_TUNNEL_FORMAT", hdr10 ? "hdr10" : lldv ? "lldv" : "dolby-vision");
  if (!value || !metadata)
    return false;
  const auto before = std::make_pair(format->transport, metadata->transport);
  format->transport = *value;
  if (!hdr10)
  {
    // (player-led Dolby Vision too: the kernel refuses HDR metadata with the Dolby VSIF)
    metadata->transport = 0;
    // no HDR10+ with a Dolby Vision picture
    if (auto* hdr10plus = Find("HDR10PLUS_METADATA"))
      hdr10plus->transport = 0;
    changed = before != std::make_pair(format->transport, metadata->transport);
    return true;
  }
  const std::array<uint16_t, 12> key{hdr10->primaries[0][0], hdr10->primaries[0][1],
      hdr10->primaries[1][0], hdr10->primaries[1][1], hdr10->primaries[2][0], hdr10->primaries[2][1],
      hdr10->white[0], hdr10->white[1], hdr10->maxLuminance, hdr10->minLuminance, hdr10->maxCll,
      hdr10->maxFall};
  if (!m_hdr10 || *m_hdr10 != key || !m_hdr10Blob.IsValid())
  {
    // struct hdr_output_metadata: a u32 metadata_type (0, static type 1), then
    // hdr_metadata_infoframe (eotf 2 PQ, its metadata_type 0, then the u16s
    // in the order above: primaries, white point, max/min mastering, MaxCLL,
    // MaxFALL), native byte order, padded to its 32 bytes (the kernel takes
    // exactly sizeof(struct hdr_output_metadata)).
    uint8_t blob[32]{};
    blob[4] = 2;
    std::memcpy(blob + 6, key.data(), sizeof(key[0]) * key.size());
    m_hdr10Blob = CDRMPropertyBlob(drm.GetFileDescriptor(), blob, sizeof(blob));
    if (!m_hdr10Blob.IsValid())
      return false;
    m_hdr10 = key;
    CLog::Log(LOGINFO, "DVBridge tunnel HDR10 metadata: mastering {} / {:.4f} cd/m2, MaxCLL {}, MaxFALL {}",
              hdr10->maxLuminance, hdr10->minLuminance / 10000.0, hdr10->maxCll, hdr10->maxFall);
  }
  metadata->transport = m_hdr10Blob.Get();
  changed = before != std::make_pair(format->transport, metadata->transport);
  return true;
}

bool CDVBridgeState::SupportsHDR10Plus(CDRMObject& connector)
{
  return connector.SupportsProperty("HDR10PLUS_METADATA");
}

bool CDVBridgeState::HDR10PlusStaged()
{
  const auto* hdr10plus = Find("HDR10PLUS_METADATA");
  return hdr10plus && hdr10plus->transport != 0;
}

bool CDVBridgeState::SetHDR10Plus(CDRMAtomic& drm, const DVBRIDGE::TunnelHDR10PlusPacket* packet,
                                  bool& toggled)
{
  toggled = false;
  using State = DVBRIDGE::TunnelHDR10PlusPacket::State;
  const State state = packet ? packet->state : State::None;
  if (!Captured() || m_owner != &drm)
    return false;
  auto* hdr10plus = Find("HDR10PLUS_METADATA");
  if (!hdr10plus)
    return state != State::Send; // a connector without HDR10+: nothing to clear
  const bool was = hdr10plus->transport != 0;
  switch (state)
  {
    case State::None:
      hdr10plus->transport = 0;
      break;
    case State::Keep:
      break;
    case State::Send:
    {
      // A new blob per picture; the previous one is released here, the kernel holds its own
      // reference for as long as a committed state uses it.
      CDRMPropertyBlob blob(drm.GetFileDescriptor(), packet->vsif, sizeof(packet->vsif));
      if (!blob.IsValid())
        return false;
      m_hdr10PlusBlob = std::move(blob);
      hdr10plus->transport = m_hdr10PlusBlob.Get();
      break;
    }
  }
  toggled = was != (hdr10plus->transport != 0);
  if (toggled)
    CLog::Log(LOGINFO, "DVBridge tunnel HDR10+ metadata: {}", was ? "off" : "on");
  return true;
}

bool CDVBridgeState::SetSDRGamut(CDRMAtomic& drm, bool bt2020, bool& changed)
{
  changed = false;
  if (!Captured() || m_owner != &drm)
    return false;
  auto* colorspace = Find("Colorspace");
  if (m_tunnel || !colorspace)
    return !bt2020;
  const auto value = colorspace->object->GetPropertyEnumValue("Colorspace",
                                                              bt2020 ? "BT2020_RGB" : "Default");
  if (!value)
    return false;
  changed = colorspace->transport != *value;
  colorspace->transport = *value;
  if (changed)
    CLog::Log(LOGINFO, "DVBridge SDR picture: Colorspace {}", bt2020 ? "BT2020_RGB" : "Default");
  return true;
}

void CDVBridgeState::RestoreSDR()
{
  // Renderer teardown invalidates the previous video's HDR/colorimetry snapshot.
  for (auto& property : m_saved)
  {
    // no HDR metadata (an HDR10 tunnel's transport is its blob, not SDR's 0)
    if (property.name == "HDR_OUTPUT_METADATA")
      property.original = 0;
    else if (property.name == "Colorspace") // (Default, also after a BT.2020 SDR picture)
      property.original = property.object->GetPropertyEnumValue("Colorspace", "Default")
                              .value_or(property.transport);
  }
}

bool CDVBridgeState::Stage(CDRMAtomic& drm, bool restore)
{
  if (!Captured() || m_owner != &drm || m_connector != drm.GetConnector())
    return false;
  bool valid = true;
  for (const auto& property : m_saved)
    valid &= drm.AddProperty(property.object, property.name.c_str(),
                             restore ? property.original : property.transport);
  return valid;
}

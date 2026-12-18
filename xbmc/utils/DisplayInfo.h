/*
 *  Copyright (C) 2023 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <memory>
#include <stdint.h>
#include <string>
#include <vector>
#include "DVBridgeEdid.h"

struct di_info;
struct di_cta_colorimetry_block;
struct di_cta_hdr_static_metadata_block;

namespace KODI
{
namespace UTILS
{

enum class Eotf
{
  TRADITIONAL_SDR,
  TRADITIONAL_HDR,
  PQ,
  HLG,
};

enum class Colorimetry
{
  // DRM order (DRM_MODE_COLORIMETRY_*)
  DEFAULT,
  SMPTE_170M_YCC,
  BT709_YCC,
  XVYCC_601,
  XVYCC_709,
  SYCC_601,
  OPYCC_601,
  OPRGB,
  BT2020_CYCC,
  BT2020_RGB,
  BT2020_YCC,
  DCI_P3_RGB_D65,
  DCI_P3_RGB_THEATER,
  RGB_WIDE_FIXED,
  RGB_WIDE_FLOAT,
  BT601_YCC,
  // CTA-861 only (not in DRM)
  ST2113_RGB,
  ICTCP,
};

class CDisplayInfo
{
public:
  static std::unique_ptr<CDisplayInfo> Create(const std::vector<uint8_t>& edid);

  ~CDisplayInfo();

  bool SupportsHDRStaticMetadataType1() const;
  //! The display's desired content max luminance (HDR static metadata block), cd/m2; 0 unknown.
  float GetDesiredMaxLuminance() const;

  bool SupportsEOTF(Eotf eotf) const;

  bool SupportsDolbyVision() const { return m_dolbyVision; }
  bool SupportsStandardDolbyVision() const { return m_dvCaps.status == DV_EDID_STANDARD; }
  //! The kernel's test for DVBRIDGE_TUNNEL_FORMAT lldv (dvbridge_sink_lldv, linux-9901): a
  //! Dolby block with the low-latency interface.
  bool SupportsLowLatencyDolbyVision() const
  {
    return m_dvCaps.status == DV_EDID_LLDV_ONLY ||
           (m_dvCaps.status == DV_EDID_STANDARD &&
            (m_dvCaps.version == 2 || (m_dvCaps.version == 1 && !m_dvCaps.legacy_vsif)));
  }
  //! The Dolby Vision VSVDB from its CTA header byte on (empty without one), for the engine's
  //! player-led target (dvvk_lldv_display_from_vsvdb).
  const std::vector<uint8_t>& GetDolbyVisionBlock() const { return m_dvBlock; }
  //! The HDR10+ application version of the display's HDR10+ VSVDB (0 or 1); -1 no HDR10+.
  int GetHDR10PlusVersion() const { return m_hdr10PlusVersion; }

  bool SupportsColorimetry(Colorimetry colorimetry) const;

private:
  explicit CDisplayInfo(const std::vector<uint8_t>& edid);

  bool IsValid() const;
  void Parse();
  void LogInfo() const;

  struct DiInfoDeleter
  {
    void operator()(di_info* p);
  };

  std::unique_ptr<di_info, DiInfoDeleter> m_info;

  std::string m_make;
  std::string m_model;

  const di_cta_colorimetry_block* m_colorimetry = nullptr;
  const di_cta_hdr_static_metadata_block* m_hdr_static_metadata = nullptr;
  bool m_dolbyVision = false;
  dvbridge_sink_caps m_dvCaps{};
  std::vector<uint8_t> m_dvBlock;
  int m_hdr10PlusVersion = -1;
};

} // namespace UTILS
} // namespace KODI

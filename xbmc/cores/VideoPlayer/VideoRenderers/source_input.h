/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DV_SOURCE_INPUT_H
#define DV_SOURCE_INPUT_H
#include <stdint.h>
enum {DV_SOURCE_INPUT_P010=1,DV_SOURCE_INPUT_NV12=2};
/* transfer: what the picture's codes are. PQ (Dolby Vision, HDR10, HDR10+), HLG for a
 * plain HLG video the SDR output shows (its metadata is dvvk_hdr10_to_dovi's), or SDR for an
 * SDR video it shows as it is (dvvk_sdr_to_dovi's). */
enum {DV_SOURCE_TRANSFER_PQ=0,DV_SOURCE_TRANSFER_HLG=1,DV_SOURCE_TRANSFER_SDR=2};
typedef struct {uint32_t size,format,bit_depth,transfer;} dv_source_input;
#endif

/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DV_SOURCE_GEOMETRY_H
#define DV_SOURCE_GEOMETRY_H
#include <stddef.h>
#include <stdint.h>
enum {DV_SOURCE_CHROMA_CENTER_LEFT=0,DV_SOURCE_CHROMA_TOP_LEFT=1};
typedef struct {
    unsigned width,height,canvas_width,canvas_height,x,y;
    unsigned chroma_siting; /* Reconstructed planes,not the decoded EL. */
    unsigned destination_width,destination_height; /* Both zero means no resize. */
} dv_source_geometry;
#endif

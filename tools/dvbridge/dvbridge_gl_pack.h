/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DVBRIDGE_GL_PACK_H
#define DVBRIDGE_GL_PACK_H
#include <stdbool.h>
#include <stdint.h>
struct dvbridge_gl_packer;
struct dvbridge_gl_packer *dvbridge_gl_packer_create(const char *vertex, const char *fragment);
void dvbridge_gl_packer_destroy(struct dvbridge_gl_packer *packer);
/* Look of a graphics-only frame (the menu). */
struct dvbridge_graphics_style {
    float white_nits;   /* GUI white */
    float saturation;   /* 1 = as authored */
    unsigned gamma;     /* 0 sRGB, 1 2.2, 2 2.4 */
    bool wide_colour;   /* BT.709 values on BT.2020 primaries */
};
/* Current GLES3 context. Packs an sRGB BT.709 GUI texture (bottom-up rows, 3840x2160) drawn over
 * black with its white at white_nits. The destination must be 3840x2160 linear RGB8/RGBA8, without
 * multisampling. */
bool dvbridge_gl_pack_graphics(struct dvbridge_gl_packer *packer, unsigned gui_texture,
                              unsigned framebuffer, int width, int height,
                              const uint32_t packets[512], unsigned count, bool flip_y,
                              const struct dvbridge_graphics_style *style);
#endif

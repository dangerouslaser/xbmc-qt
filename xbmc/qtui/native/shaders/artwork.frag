#version 440

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// Artwork as a card: an image (or a plain fill until it has loaded), its
// corners rounded and its shadow if asked for, a resume bar and a focus
// outline, in one pass.
// Lengths are in item units; colours are premultiplied.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
  mat4 qt_Matrix;
  float qt_Opacity;
  vec2 size;      // the item; larger than the card by the shadow's reach
  vec4 box;       // the card in the item: x, y, w, h
  vec4 crop;      // texture coordinates of the card: x, y, w, h
  float radius;
  float shadow;   // 0..1
  float ready;    // 0: fill only, 1: image only
  float progress; // < 0: no resume bar
  float lit;      // focus, 0..1
  vec4 accent;
  vec4 fill;
};

layout(binding = 1) uniform sampler2D source;

float roundedBox(vec2 p, vec2 halfSize, float r)
{
  vec2 q = abs(p) - halfSize + r;
  return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

void main()
{
  vec2 p = qt_TexCoord0 * size;
  vec2 halfSize = box.zw * 0.5;
  vec2 centre = box.xy + halfSize;
  float d = roundedBox(p - centre, halfSize, radius);
  // A pixel's size, the same over the card: d's own derivatives jump at square
  // corners, where APIs take them differently.
  float aa = max(length(fwidth(p)) * 0.7071, 0.0001);
  float inside = clamp(0.5 - d / aa, 0.0, 1.0);

  vec2 local = (p - box.xy) / box.zw;
  vec4 colour = fill;
  if (ready > 0.0)
    colour = mix(fill, texture(source, crop.xy + clamp(local, 0.0, 1.0) * crop.zw), ready);

  if (progress >= 0.0)
  {
    float bar = max(box.w * 0.016, 4.0);
    if (p.y > box.y + box.w - bar)
      colour = local.x <= progress ? accent : mix(colour, vec4(0.0, 0.0, 0.0, 1.0), 0.6);
  }

  float stroke = max(box.w * 0.013, 4.0);
  float ring = clamp(0.5 - (abs(d + stroke * 0.5) - stroke * 0.5) / aa, 0.0, 1.0) * lit;
  colour = mix(colour, accent, ring);

  // Outside the card: a tight shadow below it, where it meets what is
  // behind it.
  vec4 outside = vec4(0.0);
  if (shadow > 0.0)
  {
    float ds = roundedBox(p - centre - vec2(0.0, 3.0), halfSize, radius);
    outside.a = shadow * 0.6 * (1.0 - smoothstep(-3.0, 8.0, ds));
  }

  fragColor = (colour * inside + outside * (1.0 - inside)) * qt_Opacity;
}

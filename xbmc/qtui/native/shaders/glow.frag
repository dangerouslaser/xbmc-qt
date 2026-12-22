#version 440

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// Light that the focused artwork casts on what is behind it: the image's
// edge colours, taken from its smallest mipmaps, spread out and faded with
// distance from the card; a quarter as far upwards, where the row's header
// is. Colours are premultiplied.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
  mat4 qt_Matrix;
  float qt_Opacity;
  vec2 size;      // the item
  vec4 box;       // the card in the item: x, y, w, h
  vec4 crop;      // texture coordinates of the card: x, y, w, h
  float radius;
  float spread;   // reach of the light beyond the card
  float strength;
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
  vec2 q = p - box.xy - halfSize;
  q.y = min(q.y, -halfSize.y + (q.y + halfSize.y) * 4.0);
  float d = roundedBox(q, halfSize, radius);

  vec2 local = clamp((p - box.xy) / box.zw, 0.0, 1.0);
  vec2 uv = crop.xy + local * crop.zw;
  vec2 step = crop.zw * 0.12;
  vec4 light = texture(source, uv, 5.0) * 0.4
             + texture(source, uv + vec2(step.x, 0.0), 6.0) * 0.15
             + texture(source, uv - vec2(step.x, 0.0), 6.0) * 0.15
             + texture(source, uv + vec2(0.0, step.y), 6.0) * 0.15
             + texture(source, uv - vec2(0.0, step.y), 6.0) * 0.15;

  float t = clamp(d / spread, 0.0, 1.0);
  float falloff = (1.0 - t) * (1.0 - t);
  fragColor = light * (strength * falloff * qt_Opacity);
}

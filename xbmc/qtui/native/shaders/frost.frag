#version 440

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// Frosted glass: what lies behind the item, taken from a small copy of the
// backdrop through a cubic B-spline, which blurs it smoothly however far it
// is magnified, then tinted. A fine noise keeps the soft gradients from
// banding. Colours are premultiplied.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
  mat4 qt_Matrix;
  float qt_Opacity;
  vec4 area;      // the item in the backdrop's texture coordinates: x, y, w, h
  vec2 texel;     // one texel of the backdrop copy
  vec4 tint;
  float edge;     // brightness of the right-hand edge line, 0..1
  vec2 size;
  float radius;   // of the corners; 0: square
};

layout(binding = 1) uniform sampler2D glass;

// The B-spline weights of the four texels around a position, fraction f.
vec4 bspline(float f)
{
  vec4 n = vec4(1.0, 2.0, 3.0, 4.0) - f;
  vec4 s = n * n * n;
  float x = s.x;
  float y = s.y - 4.0 * s.x;
  float z = s.z - 4.0 * s.y + 6.0 * s.x;
  return vec4(x, y, z, 6.0 - x - y - z) / 6.0;
}

// The 4x4 texel filter in four bilinear reads, each placed to weigh its
// four texels as the spline does.
vec4 cubic(vec2 uv)
{
  vec2 p = uv / texel - 0.5;
  vec2 f = fract(p);
  p -= f;
  vec4 wx = bspline(f.x);
  vec4 wy = bspline(f.y);
  vec4 c = p.xxyy + vec2(-0.5, 1.5).xyxy;
  vec4 s = vec4(wx.xz + wx.yw, wy.xz + wy.yw);
  vec4 o = (c + vec4(wx.yw, wy.yw) / s) * texel.xxyy;
  float sx = s.x / (s.x + s.y);
  float sy = s.z / (s.z + s.w);
  return mix(mix(texture(glass, o.yw), texture(glass, o.xw), sx),
             mix(texture(glass, o.yz), texture(glass, o.xz), sx), sy);
}

void main()
{
  vec2 uv = area.xy + qt_TexCoord0 * area.zw;
  vec4 c = cubic(uv);

  // A little more saturation, as light through glass.
  float luma = dot(c.rgb, vec3(0.299, 0.587, 0.114));
  c.rgb = mix(vec3(luma), c.rgb, 1.25);
  c = c * (1.0 - tint.a) + tint;

  vec2 p = qt_TexCoord0 * size;
  float line = edge * (1.0 - smoothstep(0.0, 1.5, size.x - p.x)) * 0.18;
  c.rgb += vec3(line);

  float noise = fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453) - 0.5;
  c.rgb += vec3(noise / 255.0);

  float shape = 1.0;
  if (radius > 0.0)
  {
    vec2 q = abs(p - 0.5 * size) - 0.5 * size + radius;
    float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
    shape = 1.0 - smoothstep(-0.75, 0.75, d);
  }
  fragColor = vec4(clamp(c.rgb, 0.0, 1.0), 1.0) * (qt_Opacity * shape);
}

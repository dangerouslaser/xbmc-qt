#version 440

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// Home's backdrop in one full-screen pass: the skin's background, and the
// focused item's fanart, whole and sharp in the hero area at the top right,
// fading into the background towards the text on its left and the rows
// below it. Two fanart images make a crossfade, each with its own zoom.
// Around a fanart the background keeps its brightness and takes that
// fanart's colour.
// Without fanart the hero area takes a soft light in the accent colour.
// Under the hero's text, the clock and the rows' headers a scrim in each
// fanart's own dark hue is as strong as that fanart needs; it crossfades
// with it.
// Colours are premultiplied.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
  mat4 qt_Matrix;
  float qt_Opacity;
  vec4 tint;      // over the skin's background
  vec4 accent;    // the light without fanart
  vec4 areaA;     // where fanart A is, in the item's coordinates 0..1: x, y, w, h
  vec4 areaB;
  float weightA;  // visibility of fanart A, 0..1
  float weightB;
  float zoomA;    // >= 1, around the image's centre
  float zoomB;
  vec4 textArea;  // the hero's text, from the left edge, as the areas
  vec4 clockArea; // the clock's, to the right edge
  vec4 headerArea; // the rows' headers, to the bottom
  vec3 scrimA;    // fanart A's scrim under the text, the clock and the headers, 0..1
  vec3 scrimB;
  vec4 scrimTintA;
  vec4 scrimTintB;
  vec4 scrimTintNone;
  vec4 washA;     // fanart A's colour at full brightness
  vec4 washB;
};

layout(binding = 1) uniform sampler2D base;
layout(binding = 2) uniform sampler2D fanartA;
layout(binding = 3) uniform sampler2D fanartB;

// Fanart at uv, premultiplied by how much of it shows there: all of it in
// the upper right of its area, none at its left and bottom edges.
vec4 fanart(sampler2D image, vec4 area, float zoom, vec2 uv)
{
  vec2 local = (uv - area.xy) / area.zw;
  if (local.x < 0.0 || local.y > 1.0)
    return vec4(0.0);
  float left = smoothstep(0.0, 0.55, local.x);
  float bottom = 1.0 - smoothstep(0.42, 1.0, local.y);
  float shown = left * left * (3.0 - 2.0 * left) * bottom * bottom;
  return texture(image, (local - 0.5) / zoom + 0.5) * shown;
}

void main()
{
  vec2 uv = qt_TexCoord0;
  // The skin's background, dimmed so that the fanart fades into the dark.
  vec4 colour = texture(base, uv);
  colour = colour * (1.0 - tint.a) + tint;
  colour.rgb *= 0.58;

  // A crossfade: the weights add up to at most 1. Most of the time one of
  // them is 0, and its image is not read.
  vec4 art = vec4(0.0);
  if (weightA > 0.0)
    art += fanart(fanartA, areaA, zoomA, uv) * weightA;
  if (weightB > 0.0)
    art += fanart(fanartB, areaB, zoomB, uv) * weightB;

  float none = 1.0 - weightA - weightB;
  if (none < 1.0)
  {
    const vec3 luma = vec3(0.2126, 0.7152, 0.0722);
    vec3 wash = (washA.rgb * weightA + washB.rgb * weightB) / (weightA + weightB);
    vec3 washed = wash * (dot(colour.rgb, luma) / max(dot(wash, luma), 0.05));
    colour.rgb = mix(colour.rgb, washed, weightA + weightB);
  }
  if (none > 0.0)
  {
    vec2 d = (uv - vec2(0.7, 0.26)) * vec2(1.0, 1.6);
    float light = 1.0 - smoothstep(0.0, 0.55, length(d));
    colour.rgb += accent.rgb * (0.2 * light * light * none);
  }
  colour = art + colour * (1.0 - art.a);

  // The scrim, and darker towards the bottom.
  vec3 scrim = scrimA * weightA + scrimB * weightB;
  vec4 scrimTint = scrimTintA * weightA + scrimTintB * weightB + scrimTintNone * max(none, 0.0);
  // Each from its corner of the screen over its text, falling off past it.
  float text = (1.0 - smoothstep(textArea.x + textArea.z, textArea.x + textArea.z + 0.16, uv.x))
             * (1.0 - smoothstep(textArea.y + textArea.w, textArea.y + textArea.w + 0.1, uv.y));
  float clock = smoothstep(clockArea.x - 0.14, clockArea.x, uv.x)
              * (1.0 - smoothstep(clockArea.y + clockArea.w, clockArea.y + clockArea.w + 0.12, uv.y));
  float headers = smoothstep(headerArea.y - 0.08, headerArea.y, uv.y);
  float bottom = smoothstep(0.6, 1.0, uv.y);
  float shade = clamp(max(max(scrim.x * text, scrim.y * clock), scrim.z * headers) + 0.35 * bottom,
                      0.0, 0.9);
  colour.rgb = mix(colour.rgb, scrimTint.rgb * colour.a, shade);

  fragColor = colour * qt_Opacity;
}

#version 440

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// A clearlogo. A dark one, which would be lost on the dark hero, is lifted
// to a light grey that keeps its detail. Its brightness is that of its
// average colour, which its smallest mipmap holds. Colours are
// premultiplied.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
  mat4 qt_Matrix;
  float qt_Opacity;
};

layout(binding = 1) uniform sampler2D source;

void main()
{
  vec4 c = texture(source, qt_TexCoord0);
  // The bias takes any logo up to 64k wide to its 1x1 level. The
  // coordinate must vary, or its level is not defined.
  vec4 mean = texture(source, qt_TexCoord0, 16.0);
  vec3 average = mean.rgb / max(mean.a, 0.001);
  float brightness = max(average.r, max(average.g, average.b));
  float lift = 1.0 - smoothstep(0.15, 0.3, brightness);

  float own = max(c.r, max(c.g, c.b)) / max(c.a, 0.001);
  float detail = clamp(own / max(2.0 * brightness, 0.05), 0.0, 1.0);
  vec3 light = vec3(0.7 + 0.3 * detail) * c.a;
  fragColor = vec4(mix(c.rgb, light, lift), c.a) * qt_Opacity;
}

#version 440

// Home's backdrop in one full-screen pass: the skin's background, and the
// focused item's fanart, whole and sharp in the hero area at the top right,
// fading into the background towards the text on its left and the rows
// below it. Two fanart images make a crossfade, each with its own zoom.
// Without fanart the hero area takes a soft light in the accent colour.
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
  if (none > 0.0)
  {
    vec2 d = (uv - vec2(0.7, 0.26)) * vec2(1.0, 1.6);
    float light = 1.0 - smoothstep(0.0, 0.55, length(d));
    colour.rgb += accent.rgb * (0.2 * light * light * none);
  }
  colour = art + colour * (1.0 - art.a);

  // Darker behind the hero's text, under the clock and towards the bottom,
  // so that text stays readable over bright fanart.
  float text = (1.0 - smoothstep(0.38, 0.72, uv.x)) * (1.0 - smoothstep(0.5, 0.64, uv.y));
  float clock = (1.0 - smoothstep(0.06, 0.24, uv.y)) * smoothstep(0.62, 0.86, uv.x);
  float bottom = smoothstep(0.6, 1.0, uv.y);
  colour.rgb *= 1.0 - clamp(0.55 * text + 0.7 * clock + 0.35 * bottom, 0.0, 0.85);

  fragColor = colour * qt_Opacity;
}

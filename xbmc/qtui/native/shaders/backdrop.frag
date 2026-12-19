#version 440

// Home's backdrop in one full-screen pass: the skin's background, the two
// fanart images of a crossfade, each with its own zoom, and the shading that
// keeps text readable over them. Colours are premultiplied.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
  mat4 qt_Matrix;
  float qt_Opacity;
  vec2 size;
  vec4 tint;      // over the skin's background
  vec4 cropA;     // texture coordinates of fanart A: x, y, w, h
  vec4 cropB;
  float weightA;  // visibility of fanart A, 0..1
  float weightB;
  float zoomA;    // >= 1, around the centre
  float zoomB;
  float level;    // how much fanart shows through, 0..1
  float shade;    // how dark the edges get, 0..1
};

layout(binding = 1) uniform sampler2D base;
layout(binding = 2) uniform sampler2D fanartA;
layout(binding = 3) uniform sampler2D fanartB;

vec4 fanart(sampler2D image, vec4 crop, float zoom, vec2 uv)
{
  vec2 zoomed = (uv - 0.5) / zoom + 0.5;
  return texture(image, crop.xy + zoomed * crop.zw);
}

void main()
{
  vec2 uv = qt_TexCoord0;
  vec4 colour = texture(base, uv);
  colour = colour * (1.0 - tint.a) + tint;

  // A crossfade: the weights add up to at most 1. Most of the time one of
  // them is 0, and its image is not read.
  vec4 art = vec4(0.0);
  if (weightA > 0.0)
    art += fanart(fanartA, cropA, zoomA, uv) * weightA;
  if (weightB > 0.0)
    art += fanart(fanartB, cropB, zoomB, uv) * weightB;
  colour = mix(colour, art + colour * (1.0 - art.a), level);

  // Darker towards the bottom and the top bar, lighter where content's
  // backdrop is meant to be seen.
  float bottom = smoothstep(0.35, 1.0, uv.y);
  float top = 1.0 - smoothstep(0.0, 0.14, uv.y);
  vec2 v = (uv - vec2(0.62, 0.4)) * vec2(1.0, 1.2);
  float vignette = smoothstep(0.35, 1.05, length(v));
  float dark = clamp(shade * (0.75 * bottom + 0.55 * top + 0.6 * vignette), 0.0, 0.92);
  colour.rgb *= 1.0 - dark;

  fragColor = colour * qt_Opacity;
}

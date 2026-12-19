#version 440

// Artwork as a card: a rounded image (or a plain fill until it has loaded)
// with its soft shadow, a resume bar and a focus outline, in one pass.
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
  float aa = max(fwidth(d), 0.0001);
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

  float stroke = max(box.w * 0.008, 2.5);
  float ring = clamp(0.5 - (abs(d + stroke * 0.5) - stroke * 0.5) / aa, 0.0, 1.0) * lit;
  colour = mix(colour, accent, ring);

  // Outside the card: a shadow below it, lifted and widened by focus.
  float reach = 14.0 + 10.0 * lit;
  float ds = roundedBox(p - centre - vec2(0.0, 6.0 + 6.0 * lit), halfSize, radius);
  float shade = shadow * (0.55 + 0.2 * lit) * (1.0 - smoothstep(-reach * 0.5, reach, ds));
  vec4 outside = vec4(0.0, 0.0, 0.0, shade);

  fragColor = (colour * inside + outside * (1.0 - inside)) * qt_Opacity;
}

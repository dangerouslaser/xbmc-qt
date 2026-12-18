#version 440

layout(location = 0) in vec2 texCoord;
layout(location = 1) in vec4 color;

layout(location = 0) out vec4 fragColor;

layout(binding = 1) uniform sampler2D source;

// The texture and the colour are both premultiplied.
void main()
{
  fragColor = texture(source, texCoord) * color;
}

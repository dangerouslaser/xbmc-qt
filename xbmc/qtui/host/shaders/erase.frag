#version 440

layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf
{
  mat4 qt_Matrix;
  float qt_Opacity;
};

// Only its alpha is used: how much of what is under it is cleared.
void main()
{
  fragColor = vec4(0.0, 0.0, 0.0, qt_Opacity);
}

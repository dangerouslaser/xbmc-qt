#version 440

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

layout(location = 0) in vec4 vertexCoord;
layout(location = 1) in vec2 vertexTexCoord;
layout(location = 2) in vec4 vertexColor;

layout(location = 0) out vec2 texCoord;
layout(location = 1) out vec4 color;

layout(std140, binding = 0) uniform buf
{
  mat4 qt_Matrix;
  float qt_Opacity;
};

out gl_PerVertex
{
  vec4 gl_Position;
};

void main()
{
  texCoord = vertexTexCoord;
  color = vertexColor * qt_Opacity;
  gl_Position = qt_Matrix * vertexCoord;
}

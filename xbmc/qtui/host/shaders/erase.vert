#version 440

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

layout(location = 0) in vec4 vertexCoord;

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
  gl_Position = qt_Matrix * vertexCoord;
}

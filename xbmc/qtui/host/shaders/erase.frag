#version 440

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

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

#version 440

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

layout(location = 0) in vec2 texCoord;
layout(location = 1) in vec4 color;

layout(location = 0) out vec4 fragColor;

layout(binding = 1) uniform sampler2D source;

// The texture and the colour are both premultiplied.
void main()
{
  fragColor = texture(source, texCoord) * color;
}

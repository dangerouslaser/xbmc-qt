/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// <control type="multiimage">: guilib's ControlState.texture is the image it
// shows now; without an id only the texture itself can be shown.
KImage {
    property int timePerImage: 0
    property bool randomize: false
    property bool loop: true
}

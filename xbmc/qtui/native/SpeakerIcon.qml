/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import QtQuick.Shapes

// A speaker with two sound waves, filled and stroked white as the skin's
// OSD icons are, in a square of `size`.
Shape {
    id: icon

    property real size: 56
    property color color: Style.text
    readonly property real u: size / 56

    width: size
    height: size
    preferredRendererType: Shape.CurveRenderer

    ShapePath {
        strokeWidth: -1
        fillColor: icon.color
        scale: Qt.size(icon.u, icon.u)
        PathSvg { path: "M 10 23 L 17 23 L 27 14 L 27 42 L 17 33 L 10 33 Z" }
    }
    ShapePath {
        strokeWidth: 3.5 * icon.u
        strokeColor: icon.color
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap
        scale: Qt.size(icon.u, icon.u)
        PathSvg { path: "M 33 22 A 8 8 0 0 1 33 34 M 37 16 A 14 14 0 0 1 37 40" }
    }
}

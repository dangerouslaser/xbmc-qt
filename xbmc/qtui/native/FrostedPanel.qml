/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick

// Frosted glass over a Backdrop: shows the backdrop behind it blurred and
// tinted. Over the playing video, which nothing here can read, the tint
// alone.
Item {
    id: panel

    property Item backdrop
    // Where the panel is in the backdrop.
    property point origin: Qt.point(x, y)
    property color tint: Style.glass
    property real edge: 1
    // Of the corners; 0 square.
    property real radius: 0

    readonly property bool flat: !backdrop || backdrop.video

    ShaderEffect {
        anchors.fill: parent
        visible: !panel.flat

        readonly property real backdropWidth: panel.backdrop ? Math.max(1, panel.backdrop.width) : 1
        readonly property real backdropHeight: panel.backdrop ? Math.max(1, panel.backdrop.height) : 1

        property rect area: Qt.rect(panel.origin.x / backdropWidth, panel.origin.y / backdropHeight,
                                    width / backdropWidth, height / backdropHeight)
        property size texel: panel.backdrop ? Qt.size(1 / panel.backdrop.glass.textureSize.width,
                                                      1 / panel.backdrop.glass.textureSize.height)
                                            : Qt.size(0, 0)
        property color tint: panel.tint
        property real edge: panel.edge
        property size size: Qt.size(width, height)
        property real radius: panel.radius
        property var glass: panel.backdrop ? panel.backdrop.glass : null

        fragmentShader: "shaders/frost.frag.qsb"
    }
    Rectangle {
        anchors.fill: parent
        visible: panel.flat
        radius: panel.radius
        color: panel.tint
    }
    Rectangle {
        anchors.right: parent.right
        width: 1
        height: parent.height
        visible: panel.flat && panel.edge > 0
        color: Qt.rgba(1, 1, 1, 0.18 * panel.edge)
    }
}

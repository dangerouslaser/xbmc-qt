/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The panel of live TV's dialogs at the left of the picture: dark under
// what it holds, clearing into the picture at its right edge, with a
// heading, a line under it and the clock. It slides in with appear (0..1).
Item {
    id: panel

    property string heading
    property string subheading
    property real appear: 1
    default property alias content: body.data

    width: 820
    height: 1080
    x: -60 * (1 - appear)
    opacity: appear

    Rectangle {
        width: parent.width + 160
        height: parent.height
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: "#f20b1215" }
            GradientStop { position: 0.8; color: "#e60b1215" }
            GradientStop { position: 1; color: "#000b1215" }
        }
    }
    Text {
        x: 60
        y: 40
        width: clock.x - x - 32
        text: panel.heading
        elide: Text.ElideRight
        font.family: Style.font
        font.pixelSize: 36
        color: Style.text
    }
    Text {
        x: 60
        y: 92
        text: panel.subheading
        font.family: Style.font
        font.pixelSize: 22
        color: Style.dimText
    }
    Text {
        id: clock
        anchors.right: parent.right
        anchors.rightMargin: 60
        y: 28
        text: visible ? Style.clockOf(Kodi.clock.now.getTime()) : ""
        font.family: Style.thinFont
        font.pixelSize: 56
        color: Style.text
    }
    Item {
        id: body
        anchors.fill: parent
    }
}

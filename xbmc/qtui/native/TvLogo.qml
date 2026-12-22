/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// A channel's logo fitted on a neutral ground: dark under a logo whose ink
// is light (white wordmarks, most colour) or that brings its own ground (no
// transparency), light under dark ink on transparency. Its initials while
// it has none.
Rectangle {
    id: logo

    property string source
    property string name
    property real initialsSize: height * 0.38
    // the margin around the logo, of the height
    property real inset: 0.1
    // the light ground only behind the logo, the rest dark: for a large box
    property bool chip: false

    readonly property bool shown: image.status === Image.Ready
    readonly property var tone: shown ? Kodi.imageTone(source, Qt.rect(0, 0, 1, 1)) : null
    // The ink's mean relative luminance (alpha weighted); past 0.19 a dark
    // ground contrasts more than a light one.
    readonly property bool light: !tone || tone.cover > 0.95 || tone.luminance > 0.19

    color: light || chip ? "#2a3439" : "#cfd5d8"

    Rectangle {
        visible: logo.chip && !logo.light
        anchors.centerIn: image
        width: image.paintedWidth + 2 * padding
        height: image.paintedHeight + 2 * padding
        readonly property real padding: Math.round(logo.height * 0.04)
        color: "#cfd5d8"
    }

    Image {
        id: image
        anchors.fill: parent
        anchors.margins: Math.round(logo.height * logo.inset)
        fillMode: Image.PreserveAspectFit
        sourceSize: Qt.size(width, height)
        source: logo.source !== "" && width > 0 ? Kodi.image(logo.source) : ""
    }
    Text {
        anchors.centerIn: parent
        visible: !logo.shown
        text: logo.name.split(/\s+/).filter(w => w).slice(0, 2).map(w => w[0]).join("").toUpperCase()
        font.family: Style.boldFont
        font.bold: true
        font.pixelSize: logo.initialsSize
        color: Style.text
    }
}

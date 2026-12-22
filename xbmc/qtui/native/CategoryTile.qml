/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// A library node or a folder: its icon and name on a card that takes the
// accent colour when focused.
Item {
    id: tile

    required property int index
    required property string label
    required property var art

    readonly property Item row: ListView.view ? ListView.view.row : null
    property bool lit: ListView.isCurrentItem && row !== null && row.lit
    // Categories cast no light: there is no artwork to take it from.
    readonly property Item artwork: null

    width: row ? row.tileSize.width : 300
    height: row ? row.tileSize.height : 170

    Item {
        id: body

        readonly property real enter: tile.row ? tile.row.tileEnter(tile.index - Math.floor(tile.ListView.view.contentX / (tile.width + Style.gap))) : 1

        anchors.fill: parent
        opacity: tile.row ? enter * tile.row.edge(tile.x, tile.row.tileSize.width) : 1
        transform: Translate { x: (1 - body.enter) * 90 }
        scale: tile.lit ? 1.06 : 1
        Behavior on scale { SpringAnimation { spring: 4.5; damping: 0.32; epsilon: 0.002 } }

        Artwork {
            anchors.fill: parent
            fill: tile.lit ? Style.accent : Style.card
            Behavior on fill { enabled: !tile.row || !tile.row.repeating; ColorAnimation { duration: Style.quick } }
        }

        Image {
            x: (tile.width - width) / 2
            y: 24
            width: 96
            height: 80
            fillMode: Image.PreserveAspectFit
            sourceSize: Qt.size(width, height)
            source: tile.row && !tile.row.holds(tile) ? "" : Kodi.image(tile.art.icon || tile.art.thumb || "")
        }

        Text {
            x: 16
            y: tile.height - 54
            width: tile.width - 32
            horizontalAlignment: Text.AlignHCenter
            text: tile.label
            font.family: Style.font
            font.pixelSize: 25
            color: Style.text
            elide: Text.ElideRight
        }
    }
}

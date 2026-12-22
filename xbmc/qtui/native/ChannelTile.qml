/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// A TV or radio channel: its logo, its name and what is on now, with how far
// through it is.
Item {
    id: tile

    required property int index
    required property string label
    required property var art

    readonly property Item row: ListView.view ? ListView.view.row : null
    readonly property bool lit: ListView.isCurrentItem && row !== null && row.lit
    readonly property Item artwork: null
    // Again when infoLater() has the labels.
    readonly property int infoRevision: row ? row.items.infoRevision : 0
    readonly property string now: row && infoRevision >= 0 ? row.items.infoLater(index, "ListItem.EpgEventTitle") : ""
    readonly property real progress: row && infoRevision >= 0 ? Number(row.items.infoLater(index, "ListItem.Progress")) || 0 : 0

    width: row ? row.tileSize.width : 380
    height: row ? row.tileSize.height : 214

    Item {
        id: body

        readonly property real enter: tile.row ? tile.row.tileEnter(tile.index - Math.floor(tile.ListView.view.contentX / (tile.width + Style.gap))) : 1

        anchors.fill: parent
        opacity: tile.row ? enter * tile.row.edge(tile.x, tile.row.tileSize.width) : 1
        transform: Translate { x: (1 - body.enter) * 90 }
        scale: tile.lit ? 1.05 : 1
        Behavior on scale { SpringAnimation { spring: 4.5; damping: 0.32; epsilon: 0.002 } }

        Artwork {
            anchors.fill: parent
            fill: Style.card
            lit: tile.lit ? 1 : 0
            progress: tile.now ? tile.progress / 100 : -1
            Behavior on lit { enabled: !tile.row || !tile.row.repeating; NumberAnimation { duration: Style.quick } }
        }

        Image {
            x: 24
            y: 22
            width: 150
            height: 84
            fillMode: Image.PreserveAspectFit
            horizontalAlignment: Image.AlignLeft
            sourceSize: Qt.size(width, height)
            source: tile.row && !tile.row.holds(tile) ? "" : Kodi.image(tile.art.icon || tile.art.thumb || "")
        }

        Column {
            x: 24
            y: 122
            width: tile.width - 48
            spacing: 2

            Text {
                width: parent.width
                text: tile.label
                font.family: Style.font
                font.pixelSize: 25
                color: Style.text
                elide: Text.ElideRight
            }
            Text {
                width: parent.width
                text: tile.now
                font.family: Style.font
                font.pixelSize: 22
                color: Style.dimText
                elide: Text.ElideRight
            }
        }
    }
}

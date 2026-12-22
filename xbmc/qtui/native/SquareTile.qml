/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick

// Square artwork with two lines under it: albums, artists, add-ons,
// favourites.
Item {
    id: tile

    required property int index
    required property string label
    required property string label2
    required property var art

    readonly property Item row: ListView.view ? ListView.view.row : null
    property bool lit: ListView.isCurrentItem && row !== null && row.lit
    readonly property alias artwork: artwork

    width: row ? row.tileSize.width : 250
    height: row ? row.tileSize.height + row.captionHeight : 326

    Item {
        id: body

        readonly property real enter: tile.row ? tile.row.tileEnter(tile.index - Math.floor(tile.ListView.view.contentX / (tile.width + Style.gap))) : 1

        anchors.fill: parent
        opacity: tile.row ? enter * tile.row.edge(tile.x, tile.row.tileSize.width) : 1
        transform: Translate { x: (1 - body.enter) * 90 }

        Artwork {
            id: artwork
            width: tile.width
            height: width
            source: tile.art.thumb || tile.art.icon || tile.art.poster || ""
            admitted: !tile.row || tile.row.holds(tile)
            fallbackIcon: Style.typeIcon("", tile.art)
            lit: tile.lit ? 1 : 0
            scale: tile.lit ? 1.06 : 1
            Behavior on lit { enabled: !tile.row || !tile.row.repeating; NumberAnimation { duration: Style.quick } }
            Behavior on scale { SpringAnimation { spring: 4.5; damping: 0.32; epsilon: 0.002 } }
        }

        Column {
            y: artwork.height + 16
            width: tile.width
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
                text: tile.label2
                font.family: Style.font
                font.pixelSize: 22
                color: Style.dimText
                elide: Text.ElideRight
            }
        }
    }
}

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick

// A 16:9 thumbnail with two lines under it: an episode, a recording, a music
// video.
Item {
    id: tile

    required property int index
    required property string label
    required property string title
    required property string tvShowTitle
    required property var art
    required property int season
    required property int episode
    required property real resumePercent

    readonly property Item row: ListView.view ? ListView.view.row : null
    readonly property bool lit: ListView.isCurrentItem && row !== null && row.lit
    readonly property alias artwork: artwork

    width: row ? row.tileSize.width : 384
    height: row ? row.tileSize.height + row.captionHeight : 292

    Item {
        id: body

        readonly property real enter: tile.row ? tile.row.tileEnter(tile.index - Math.floor(tile.ListView.view.contentX / (tile.width + Style.gap))) : 1

        anchors.fill: parent
        opacity: tile.row ? enter * tile.row.edge(tile.x, tile.row.tileSize.width) : 1
        transform: Translate { x: (1 - body.enter) * 90 }

        Artwork {
            id: artwork
            width: tile.width
            height: tile.row ? tile.row.tileSize.height : 216
            source: tile.art.thumb || tile.art.landscape || tile.art.fanart || ""
            admitted: !tile.row || tile.row.holds(tile)
            fallbackIcon: Style.typeIcon("episode")
            lit: tile.lit ? 1 : 0
            progress: tile.resumePercent > 0 ? tile.resumePercent / 100 : -1
            scale: tile.lit ? 1.05 : 1
            Behavior on lit { enabled: !tile.row || !tile.row.repeating; NumberAnimation { duration: Style.quick } }
            Behavior on scale { SpringAnimation { spring: 4.5; damping: 0.32; epsilon: 0.002 } }
        }

        Column {
            y: artwork.height + 16
            width: tile.width
            spacing: 2

            Text {
                width: parent.width
                text: tile.tvShowTitle || tile.title || tile.label
                font.family: Style.font
                font.pixelSize: 25
                color: Style.text
                elide: Text.ElideRight
            }
            Text {
                width: parent.width
                text: tile.episode >= 0 ? "S" + tile.season + " E" + tile.episode + "  " + (tile.title || tile.label)
                                        : (tile.tvShowTitle ? tile.title : "")
                font.family: Style.font
                font.pixelSize: 22
                color: Style.dimText
                elide: Text.ElideRight
            }
        }
    }
}

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// Kodi's favourites as a wall of the square tiles Home's favourites row
// shows, the focused one named above it. Kodi's window stays the
// controller: Enter runs the favourite, the context menu moves, renames
// and removes it, Back leaves.
FocusScope {
    id: win

    property bool open

    width: 1920
    height: 1080
    focus: true

    MediaWindow {
        id: media
        onCurrentIndexChanged: wall.place()
        onCountChanged: wall.place()
    }

    readonly property var focusedRow: media.count > 0 && media.currentIndex >= 0 ? media.get(media.currentIndex) : null

    function move(to) {
        to = Math.max(0, Math.min(media.count - 1, to))
        if (to !== media.currentIndex)
            media.currentIndex = to
    }

    ItemActions {
        media: media
        row: media.currentIndex
        enabled: win.activeFocus && media.count > 0
    }

    Keys.onPressed: event => {
        const at = Math.max(0, media.currentIndex)
        const columns = wall.columns
        const column = at % columns
        const row = Math.floor(at / columns)
        const lastRow = Math.floor((media.count - 1) / columns)
        switch (event.key) {
        case Qt.Key_Left:
            event.accepted = column > 0
            if (event.accepted)
                move(at - 1)
            break
        case Qt.Key_Right:
            event.accepted = column < columns - 1 && at < media.count - 1
            if (event.accepted)
                move(at + 1)
            break
        case Qt.Key_Up:
            event.accepted = row > 0
            if (event.accepted)
                move(at - columns)
            break
        case Qt.Key_Down:
            // to a row below, or to its last item
            event.accepted = row < lastRow
            if (event.accepted)
                move(at + columns)
            break
        case Qt.Key_PageUp:
            move(at - wall.pageRows * columns)
            event.accepted = true
            break
        case Qt.Key_PageDown:
            move(at + wall.pageRows * columns)
            event.accepted = true
            break
        case Qt.Key_Home:
            move(0)
            event.accepted = true
            break
        case Qt.Key_End:
            move(media.count - 1)
            event.accepted = true
            break
        case Qt.Key_Return:
        case Qt.Key_Enter:
            event.accepted = media.count > 0 && media.activate(at)
            break
        case Qt.Key_Menu:
            event.accepted = media.count > 0 && media.contextMenu(at)
            break
        case Qt.Key_Info:
            event.accepted = media.count > 0 && media.showInfo(at)
            break
        default:
            event.accepted = false
        }
    }

    Backdrop {
        anchors.fill: parent
        textArea: Qt.rect(0, 0, (name.x + name.contentWidth) / width, (name.y + name.height) / height)
        clockArea: Qt.rect(clock.x / width, clock.y / height, clock.width / width, clock.height / height)
    }

    Text {
        x: 96
        y: 22
        text: Kodi.localize(1036) + (media.count > 0 ? "  ·  " + media.count : "")
        font.family: Style.font
        font.pixelSize: 26
        color: "#d8f0f0f0"
    }

    Text {
        id: clock
        anchors.right: parent.right
        anchors.rightMargin: 60
        y: 10
        text: visible ? Kodi.clock.time : ""
        font.family: Style.thinFont
        font.pixelSize: 56
        color: Style.text
    }

    Text {
        id: name
        x: wall.x
        y: 62
        width: wall.width
        text: win.focusedRow ? Style.plainLabel(win.focusedRow.label) : ""
        elide: Text.ElideRight
        font.family: Style.font
        font.pixelSize: 38
        color: Style.text
    }

    GridView {
        id: wall

        readonly property int columns: 6
        readonly property real tileWidth: 250
        readonly property real rowHeight: tileWidth + 76 + 40
        readonly property real wallTop: 156
        readonly property int pageRows: Math.max(1, Math.floor((win.height - wallTop) / rowHeight))

        x: (win.width - columns * cellWidth + Style.gap) / 2
        y: wallTop
        width: columns * cellWidth
        height: win.height - y
        cellWidth: tileWidth + Style.gap
        cellHeight: rowHeight
        bottomMargin: height
        interactive: false
        currentIndex: -1
        keyNavigationEnabled: false
        highlightFollowsCurrentItem: false
        model: media.level

        // the focused row a row below the top, the wall full at its end
        function place() {
            const row = Math.floor(Math.max(0, media.currentIndex) / columns)
            const last = Math.floor((media.count - 1) / columns)
            scroll = Math.max(0, Math.min(row - 1, last - pageRows + 1)) * rowHeight
        }
        property real scroll: 0
        contentY: originY + scroll
        Behavior on contentY {
            NumberAnimation { duration: Style.move; easing.type: Easing.OutCubic }
        }

        delegate: SquareTile {
            width: wall.tileWidth
            height: wall.tileWidth + 76
            lit: index === media.currentIndex && win.activeFocus
            // the top row fades as it leaves
            opacity: Math.max(0, Math.min(1, 1 + (y - wall.contentY) / (wall.rowHeight * 0.3)))
        }
    }

    Text {
        visible: media.count === 0 && !media.loading
        x: 96
        y: 240
        width: 1000
        wrapMode: Text.WordWrap
        lineHeight: 1.2
        text: Kodi.localize(31025)
        font.family: Style.font
        font.pixelSize: 33
        color: Style.text
    }
}

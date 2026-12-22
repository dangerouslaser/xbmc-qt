/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// A view of a guilib fixed list that Kodi moves: its selected row at the
// slot Kodi keeps it at (ContainerState's cursor), the rows scrolling under
// it. Rows are stride apart. The model is the list's WindowItems.
ListView {
    id: list

    required property ContainerState kodiList
    property real stride: 96
    // Scrolls when shown; jumps while not.
    property bool shown: true
    readonly property int selected: Math.min(Math.max(kodiList.offset + kodiList.cursor, 0), Math.max(count - 1, 0))

    clip: true
    spacing: 8
    interactive: false
    highlightFollowsCurrentItem: false
    currentIndex: selected

    // The row in the top slot; above the first row when Kodi leaves slots
    // empty there.
    readonly property int topRow: selected - kodiList.cursor
    property int shownTop: 0
    // whether contentY was put from a row the view has made
    property bool placed: false
    onTopRowChanged: {
        if (!placed || !shown || Math.abs(topRow - shownTop) * stride > height) {
            jump()
        } else {
            scroll.to = (scroll.running ? scroll.to : contentY) + (topRow - shownTop) * stride
            shownTop = topRow
            scroll.restart()
        }
    }
    // The view estimates where rows it has not made are, so a jump is put
    // from a row it has made.
    function jump() {
        scroll.stop()
        shownTop = topRow
        const first = Math.min(Math.max(topRow, 0), count - 1)
        let item = null
        if (first >= 0) {
            positionViewAtIndex(first, ListView.Beginning)
            item = itemAtIndex(first)
        }
        placed = item !== null
        contentY = (placed ? item.y : originY + first * stride) + (topRow - first) * stride
    }
    Connections {
        target: list.model
        function onRowsInserted() { Qt.callLater(list.jump) }
        function onRowsRemoved() { Qt.callLater(list.jump) }
        function onRowsMoved() { Qt.callLater(list.jump) }
        function onModelReset() { Qt.callLater(list.jump) }
        function onLayoutChanged() { Qt.callLater(list.jump) }
    }
    NumberAnimation { id: scroll; target: list; property: "contentY"; duration: 160; easing.type: Easing.OutCubic }

    // A native window's keys do not reach its controls: a moving key is
    // given to Kodi's list, which moves as it would on it.
    function move(key) {
        const name = key === Qt.Key_Up ? "up" : key === Qt.Key_Down ? "down"
                   : key === Qt.Key_PageUp ? "pageup" : key === Qt.Key_PageDown ? "pagedown"
                   : key === Qt.Key_Home ? "firstpage" : key === Qt.Key_End ? "lastpage" : ""
        if (!name)
            return false
        if (count > 0)
            model.act(selected, name)
        return true
    }
}

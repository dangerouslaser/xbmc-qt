/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The channel groups, sliding in over the left of the TV windows: each with
// its count, the group shown marked.
Rectangle {
    id: panel

    property bool open
    property var groups: [] // { id, name, count }
    property int group: -1 // the id shown
    property int row: 0 // focused

    signal chosen(int id)
    signal closed()

    function show() {
        row = Math.max(groups.findIndex(g => g.id === group), 0)
        open = true
    }

    // Up, Down, Select; anything else closes it.
    function key(event) {
        switch (event.key) {
        case Qt.Key_Up: row = Math.max(row - 1, 0); break
        case Qt.Key_Down: row = Math.min(row + 1, groups.length - 1); break
        case Qt.Key_Return: case Qt.Key_Enter:
            open = false
            chosen(groups[row].id)
            break
        default:
            open = false
            closed()
        }
    }

    x: open ? 0 : -width
    Behavior on x { NumberAnimation { duration: Style.move; easing.type: Easing.OutCubic } }
    visible: x > -width
    width: 640
    height: parent.height
    color: Style.dialog

    Text {
        x: 80
        y: 26
        text: Kodi.localize(19146)
        font.family: Style.font
        font.pixelSize: 26
        color: Style.dimText
    }
    Flickable {
        x: 60
        y: 150
        width: 520
        height: parent.height - 200
        contentHeight: column.height
        contentY: Math.max(0, Math.min(panel.row * 80 - height / 2 + 40, contentHeight - height))
        interactive: false
        clip: true
        Column {
            id: column
            width: parent.width
            spacing: 4
            Repeater {
                model: panel.groups
                Rectangle {
                    required property int index
                    required property var modelData
                    readonly property bool lit: index === panel.row
                    width: column.width
                    height: 76
                    color: lit ? Style.accent : "transparent"
                    Rectangle {
                        width: 6
                        height: parent.height
                        visible: modelData.id === panel.group
                        color: parent.lit ? Style.text : Style.accent
                    }
                    Text {
                        x: 28
                        width: parent.width - 130
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.name
                        font.family: Style.font
                        font.pixelSize: 30
                        elide: Text.ElideRight
                        color: Style.text
                    }
                    Text {
                        anchors.right: parent.right
                        anchors.rightMargin: 24
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.count
                        font.family: Style.font
                        font.pixelSize: 26
                        color: parent.lit ? Style.text : Style.dimText
                    }
                }
            }
        }
    }
}

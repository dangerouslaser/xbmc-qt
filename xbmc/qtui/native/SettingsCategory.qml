/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The settings sections (player, media, PVR, services, interface, system,
// games): Kodi's categories (group list 3) on the left, the category's rows
// (SettingsRows, group list 5) on the right, the focused row's or
// category's help under them and the settings level (20) under the
// categories. Kodi keeps the focus: the keys move it with Kodi's own
// navigation, and what is lit follows it. Kodi shows the category it is
// in as focused even while a row has the focus.
FocusScope {
    id: win

    property bool open

    width: 1920
    height: 1080
    focus: true

    GroupState {
        id: categoryGroup
        controlId: 3
    }
    ControlState { id: section; controlId: 2 }
    ControlState { id: help; controlId: 6 }
    ControlState { id: level; controlId: 20 }
    ControlState { id: rowGroup; controlId: 5 }

    // the category Kodi is in
    property var category: null
    readonly property string zone: level.focused ? "level" : rowGroup.focused ? "rows" : "categories"

    Keys.onPressed: event => {
        if (!open) {
            event.accepted = event.key !== Qt.Key_Back
            return
        }
        event.accepted = true
        switch (zone) {
        case "categories":
            switch (event.key) {
            case Qt.Key_Up: if (category) category.act("up"); break
            case Qt.Key_Down: if (category) category.act("down"); break
            case Qt.Key_Right: case Qt.Key_Return: case Qt.Key_Enter:
                if (category && rows.count > 0) category.act("right")
                break
            case Qt.Key_Left: break
            default: event.accepted = false
            }
            return
        case "level":
            switch (event.key) {
            case Qt.Key_Up: level.act("up"); break
            case Qt.Key_Down: level.act("down"); break
            case Qt.Key_Right: if (rows.count > 0) level.act("right"); break
            case Qt.Key_Return: case Qt.Key_Enter: level.act("select"); break
            case Qt.Key_Left: break
            default: event.accepted = false
            }
            return
        }
        switch (event.key) {
        case Qt.Key_Up: rows.step(false); break
        case Qt.Key_Down: rows.step(true); break
        default:
            if (rows.key(event))
                break
            if (event.key === Qt.Key_Left && rows.currentRow)
                rows.currentRow.ctl.act("left")
            else if (event.key !== Qt.Key_Right)
                event.accepted = false
        }
    }

    TvBackdrop {
        anchors.fill: parent
    }

    Row {
        x: 80
        y: 22
        spacing: 16
        Text {
            text: Kodi.localize(5)
            font.family: Style.font
            font.pixelSize: 40
            color: Style.dimText
        }
        Text {
            visible: section.label !== ""
            text: "/"
            font.family: Style.font
            font.pixelSize: 40
            color: Style.dimText
        }
        Text {
            text: section.label
            font.family: Style.font
            font.pixelSize: 40
            color: Style.text
        }
    }
    Text {
        anchors.right: parent.right
        anchors.rightMargin: 80
        y: 6
        text: visible ? Style.clockOf(Kodi.clock.now.getTime()) : ""
        font.family: Style.thinFont
        font.pixelSize: 64
        color: Style.text
    }

    // the categories
    Column {
        id: categories
        x: 80
        y: 132
        width: 440

        Repeater {
            model: categoryGroup.children

            delegate: Rectangle {
                id: entry

                required property var modelData
                readonly property bool current: control.focused
                readonly property bool lit: current && win.zone === "categories"

                ControlState {
                    id: control
                    controlId: entry.modelData.id
                    onFocusedChanged: if (focused) win.category = control
                }
                Component.onCompleted: if (control.focused) win.category = control

                visible: control.exists && control.visible
                width: categories.width
                height: visible ? 76 : 0
                color: lit ? Style.accent : current ? "#1fffffff" : "transparent"

                Rectangle {
                    visible: entry.current && !entry.lit
                    width: 6
                    height: parent.height
                    color: Style.accent
                }
                Text {
                    x: 32
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 56
                    text: control.label
                    elide: Text.ElideRight
                    font.family: Style.font
                    font.pixelSize: 30
                    color: entry.current ? Style.text : Style.dimText
                }
            }
        }
    }

    // the settings level: Enter steps it on
    Rectangle {
        x: 80
        y: 1080 - 72 - height
        width: categories.width
        height: 72
        visible: level.exists && level.visible
        color: win.zone === "level" ? Style.accent : "transparent"
        border.width: win.zone === "level" ? 0 : 2
        border.color: "#40ffffff"

        Image {
            id: levelIcon
            x: 28
            anchors.verticalCenter: parent.verticalCenter
            width: 36
            height: 36
            sourceSize: Qt.size(36, 36)
            source: Kodi.image("icons/settings.png")
        }
        Text {
            anchors.left: levelIcon.right
            anchors.leftMargin: 20
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - 28
            text: level.label
            elide: Text.ElideRight
            font.family: Style.font
            font.pixelSize: 27
            color: Style.text
        }
    }

    Rectangle {
        id: panel
        x: 560
        y: 132
        width: 1920 - 80 - x
        height: rows.shown
        color: Style.card

        SettingsRows {
            id: rows
            width: parent.width
            maxHeight: 1080 - 132 - 200
            active: win.zone === "rows"
        }
    }

    // the help: the focused row's, else the category's
    Text {
        x: panel.x + 28
        y: 1080 - 72 - 104
        width: panel.width - 56
        height: 104
        verticalAlignment: Text.AlignTop
        text: help.label
        wrapMode: Text.WordWrap
        maximumLineCount: 3
        elide: Text.ElideRight
        font.family: Style.font
        font.pixelSize: 24
        lineHeight: 1.15
        color: Style.dimText
    }
}

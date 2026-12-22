/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The power menu: the skin's choices (panel 9000), those whose conditions
// hold, under its heading (2). Kodi's panel keeps the cursor and moves it
// (round from the last to the first); Enter clicks the choice, which runs
// its built-ins and closes the dialog.
FocusScope {
    id: menu

    property bool open
    property bool busy
    property bool keepAlive: true

    width: 1920
    height: 1080
    focus: true

    readonly property int rowHeight: 68
    // the heading Kodi gives the power menu; a menu without one says its own
    property string title: heading.label

    WindowItems {
        id: items
        control: 9000
    }
    ContainerState {
        id: kodiList
        controlId: 9000
    }
    ControlState { id: panel; controlId: 9000 }
    ControlState { id: heading; controlId: 2 }

    property real appear: 0
    onOpenChanged: {
        busy = true
        if (open) {
            leaving.stop()
            arrival.restart()
        } else {
            arrival.stop()
            leaving.restart()
        }
    }
    NumberAnimation {
        id: arrival
        target: menu
        property: "appear"
        to: 1
        duration: Style.quick
        easing.type: Easing.OutCubic
        onFinished: menu.busy = false
    }
    NumberAnimation {
        id: leaving
        target: menu
        property: "appear"
        to: 0
        duration: 120
        easing.type: Easing.InCubic
        onFinished: menu.busy = false
    }

    Rectangle {
        anchors.fill: parent
        color: "#99000000"
        opacity: menu.appear
    }

    Rectangle {
        anchors.centerIn: parent
        width: 640
        height: header.height + list.height
        color: Style.dialog
        opacity: menu.appear
        scale: 0.96 + 0.04 * menu.appear

        Rectangle {
            id: header
            width: parent.width
            height: 84
            color: "#e6101418"

            Text {
                anchors.verticalCenter: parent.verticalCenter
                x: 36
                width: parent.width - 72
                text: menu.title
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 32
                color: Style.text
            }
        }

        ListView {
            id: list
            y: header.height
            width: parent.width
            height: Math.min(items.count, 10) * menu.rowHeight
            clip: true
            interactive: false
            highlightFollowsCurrentItem: false
            currentIndex: Math.min(kodiList.offset + kodiList.cursor, items.count - 1)
            model: items
            onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)

            delegate: Rectangle {
                id: row
                required property int index
                required property string label
                readonly property bool lit: index === list.currentIndex

                width: list.width
                height: menu.rowHeight
                color: lit ? Style.accent : "transparent"

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    x: 36
                    width: parent.width - 72
                    text: row.label
                    elide: Text.ElideRight
                    font.family: Style.font
                    font.pixelSize: 30
                    color: Style.text
                }
            }
        }
    }

    Keys.onPressed: event => {
        if (!open || items.count === 0) {
            event.accepted = event.key !== Qt.Key_Back
            return
        }
        event.accepted = true
        switch (event.key) {
        case Qt.Key_Up:
            panel.act("up")
            break
        case Qt.Key_Down:
            panel.act("down")
            break
        case Qt.Key_Left:
        case Qt.Key_Right:
            break
        case Qt.Key_Return:
        case Qt.Key_Enter:
            items.act(list.currentIndex, "select")
            break
        default:
            event.accepted = false
        }
    }
}

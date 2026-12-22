/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The context menu. CGUIDialogContextMenu makes a button for each choice,
// with ids from 1001 in order; this lists their labels and clicks the one
// chosen, so the dialog does what it does for that button.
FocusScope {
    id: menu

    property bool open
    property bool busy
    // Hidden, not destroyed, when the window closes.
    property bool keepAlive: true
    // Its key handler answers moves ahead of Kodi's main loop.
    readonly property bool earlyKeys: true

    width: 1920
    height: 1080
    focus: true

    readonly property int firstId: 1001
    readonly property int rowHeight: 68
    readonly property int maxRows: 11

    WindowItems {
        id: window
        active: false
    }

    // Kodi's buttons: as many as it made. Made once, as making and
    // destroying them on every open costs a long frame; while the menu is
    // closed they follow no control.
    Instantiator {
        id: buttons
        model: 40
        delegate: ControlState {
            controlId: menu.open || menu.busy ? menu.firstId + index : 0
            onExistsChanged: Qt.callLater(menu.recount)
        }
    }
    property int count: 0
    function recount() {
        let n = 0
        while (n < buttons.count && buttons.objectAt(n).exists)
            ++n
        count = n
    }
    function label(index) {
        const button = buttons.objectAt(index)
        return button ? button.label : ""
    }

    property real appear: 0

    onOpenChanged: {
        if (open) {
            busy = true
            leaving.stop()
            arrival.restart()
        } else {
            arrival.stop()
            busy = true
            leaving.restart()
        }
    }
    // the button Kodi focuses when it opens
    onCountChanged: if (open && count > 0) {
        let at = 0
        for (let i = 0; i < count; ++i) {
            if (buttons.objectAt(i).focused) {
                at = i
                break
            }
        }
        list.currentIndex = at
        list.positionViewAtIndex(at, ListView.Contain)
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
        id: panel
        anchors.centerIn: parent
        width: 640
        height: list.height
        color: Style.dialog
        opacity: menu.appear
        scale: 0.96 + 0.04 * menu.appear

        ListView {
            id: list
            width: parent.width
            height: Math.min(menu.count, menu.maxRows) * menu.rowHeight
            clip: true
            interactive: false
            highlightFollowsCurrentItem: false
            model: menu.count
            onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)

            delegate: Rectangle {
                id: row
                required property int index
                readonly property bool lit: index === list.currentIndex

                width: list.width
                height: menu.rowHeight
                color: lit ? Style.accent : "transparent"

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    x: 36
                    width: parent.width - 72
                    text: menu.label(row.index)
                    elide: Text.ElideRight
                    font.family: Style.font
                    font.pixelSize: 30
                    color: Style.text
                }
            }
        }
    }

    Keys.onPressed: event => {
        if (!open || count === 0) {
            event.accepted = event.key !== Qt.Key_Back
            return
        }
        switch (event.key) {
        case Qt.Key_Up:
        case Qt.Key_Down:
            // round from the last to the first, as Kodi's menu does
            list.currentIndex = (list.currentIndex + (event.key === Qt.Key_Down ? 1 : count - 1)) % count
            // Kodi's focus too, so that System.CurrentControl names the lit entry
            buttons.objectAt(list.currentIndex).act("noop")
            event.accepted = true
            break
        case Qt.Key_Left:
        case Qt.Key_Right:
            event.accepted = true
            break
        case Qt.Key_Return:
        case Qt.Key_Enter:
            window.click(firstId + list.currentIndex)
            event.accepted = true
            break
        case Qt.Key_Menu:
            Kodi.execute("Dialog.Close(contextmenu)")
            event.accepted = true
            break
        default:
            event.accepted = false
        }
    }
}

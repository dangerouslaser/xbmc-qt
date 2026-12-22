/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The colour picker a colour setting opens. CGUIDialogColorPicker fills
// its panel (6) with the colours, each named, its ARGB in label2, and
// starts on the setting's colour; this shows them as swatches beside its
// cancel button (7) and gives it the presses.
FocusScope {
    id: dialog

    property bool open
    property bool busy
    // Hidden, not destroyed, when the window closes.
    property bool keepAlive: true
    // Its key handler answers moves ahead of Kodi's main loop.
    readonly property bool earlyKeys: true

    width: 1920
    height: 1080
    focus: true

    WindowItems {
        id: window
        active: false
    }
    WindowItems {
        id: colours
        control: 6
    }
    ContainerState {
        id: kodiList
        controlId: 6
    }
    ControlState { id: heading; controlId: 1 }
    ControlState { id: panelControl; controlId: 6 }
    ControlState { id: cancel; controlId: 7 }

    readonly property int count: colours.count
    readonly property int columns: 7
    readonly property int visibleRows: 7
    // "grid" or "cancel"
    property string zone: "grid"
    // the setting's colour, where Kodi starts
    property int current: -1
    // the place Kodi gives the dialog, until a key moves it
    property bool moved: false

    function place() {
        if (!open || moved)
            return
        if (count === 0 || cancel.focused) {
            zone = "cancel"
            return
        }
        zone = "grid"
        grid.currentIndex = Math.min(Math.max(kodiList.offset + kodiList.cursor, 0), count - 1)
        current = grid.currentIndex
    }
    // once the view is laid out, which a model change does
    function reveal() {
        if (grid.currentIndex >= 0)
            grid.positionViewAtIndex(grid.currentIndex, GridView.Contain)
    }
    onCountChanged: place()
    // Kodi's focus follows the lit swatch or button
    onZoneChanged: {
        if (!moved)
            return
        if (zone === "cancel") {
            cancel.act("noop")
        } else {
            panelControl.act("noop")
            colours.act(grid.currentIndex, "noop")
        }
    }
    Connections {
        target: kodiList
        function onOffsetChanged() { dialog.place() }
        function onCursorChanged() { dialog.place() }
    }
    Connections {
        target: cancel
        function onFocusedChanged() { dialog.place() }
    }

    property real appear: 0

    onOpenChanged: {
        busy = true
        if (open) {
            moved = false
            current = -1
            place()
            leaving.stop()
            arrival.restart()
        } else {
            arrival.stop()
            leaving.restart()
        }
    }

    NumberAnimation {
        id: arrival
        target: dialog
        property: "appear"
        to: 1
        duration: Style.quick
        easing.type: Easing.OutCubic
        onFinished: dialog.busy = false
    }
    NumberAnimation {
        id: leaving
        target: dialog
        property: "appear"
        to: 0
        duration: 120
        easing.type: Easing.InCubic
        onFinished: dialog.busy = false
    }

    function argb(label2) {
        return /^[0-9A-Fa-f]{8}$/.test(label2) ? "#" + label2 : "transparent"
    }

    Rectangle {
        anchors.fill: parent
        color: "#99000000"
        opacity: dialog.appear
    }

    Rectangle {
        id: panel
        anchors.centerIn: parent
        width: 1220
        height: footer.y + footer.height
        color: Style.dialog
        opacity: dialog.appear
        scale: 0.96 + 0.04 * dialog.appear

        Rectangle {
            id: header
            width: parent.width
            height: 84
            color: "#e6101418"

            Text {
                anchors.verticalCenter: parent.verticalCenter
                x: 36
                width: parent.width - 72
                text: heading.label
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 34
                color: Style.text
            }
        }

        GridView {
            id: grid
            x: 28
            y: header.height + 20
            width: dialog.columns * cellWidth
            height: dialog.visibleRows * cellHeight
            cellWidth: 124
            cellHeight: 84
            clip: true
            interactive: false
            highlightFollowsCurrentItem: false
            keyNavigationEnabled: false
            model: colours
            onCurrentIndexChanged: {
                Qt.callLater(dialog.reveal)
                if (dialog.moved && dialog.zone === "grid")
                    colours.act(currentIndex, "noop")
            }

            delegate: Item {
                id: swatch

                required property int index
                required property string label2

                readonly property bool lit: dialog.zone === "grid" && index === grid.currentIndex

                width: grid.cellWidth
                height: grid.cellHeight
                z: lit ? 1 : 0

                Rectangle {
                    anchors.centerIn: parent
                    width: 108
                    height: 68
                    color: dialog.argb(swatch.label2)
                    border.width: swatch.lit ? 4 : 0
                    border.color: Style.text
                    scale: swatch.lit ? 1.14 : 1
                    Behavior on scale { NumberAnimation { duration: Style.quick; easing.type: Easing.OutCubic } }

                    // the setting's colour
                    Rectangle {
                        anchors.centerIn: parent
                        width: 14
                        height: 14
                        visible: swatch.index === dialog.current
                        color: Style.text
                        border.width: 2
                        border.color: "#99000000"
                    }
                }
            }
        }

        // the focused colour's name and value
        Item {
            id: footer
            y: grid.y + grid.height
            width: grid.x + grid.width
            height: 76

            Row {
                x: 36
                anchors.verticalCenter: parent.verticalCenter
                spacing: 16
                visible: dialog.zone === "grid" && grid.currentIndex >= 0

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 28
                    height: 28
                    color: grid.currentIndex >= 0 ? dialog.argb(colours.get(grid.currentIndex).label2 || "") : "transparent"
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: grid.currentIndex >= 0 ? colours.get(grid.currentIndex).label || "" : ""
                    font.family: Style.font
                    font.pixelSize: 28
                    color: Style.text
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: grid.currentIndex >= 0 ? "#" + (colours.get(grid.currentIndex).label2 || "") : ""
                    font.family: Style.font
                    font.pixelSize: 24
                    color: Style.dimText
                }
            }
        }

        Rectangle {
            x: grid.x + grid.width + 28
            y: header.height
            width: panel.width - x
            height: 70
            visible: cancel.exists
            color: dialog.zone === "cancel" ? Style.accent : "transparent"

            Text {
                anchors.centerIn: parent
                width: parent.width - 48
                horizontalAlignment: Text.AlignHCenter
                text: cancel.label || Kodi.localize(222)
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 28
                color: Style.text
            }
        }
    }

    Keys.onPressed: event => {
        if (!open) {
            event.accepted = event.key !== Qt.Key_Back
            return
        }
        const at = grid.currentIndex
        const column = at % columns
        switch (event.key) {
        case Qt.Key_Up:
        case Qt.Key_Down: {
            moved = true
            const to = at + (event.key === Qt.Key_Down ? columns : -columns)
            if (zone === "grid" && to >= 0 && to < count)
                grid.currentIndex = to
            event.accepted = true
            break
        }
        case Qt.Key_PageUp:
        case Qt.Key_PageDown: {
            moved = true
            const by = visibleRows * columns * (event.key === Qt.Key_PageDown ? 1 : -1)
            if (zone === "grid")
                grid.currentIndex = Math.min(Math.max(at + by, column), count - 1)
            event.accepted = true
            break
        }
        case Qt.Key_Left:
            moved = true
            if (zone === "cancel" && count > 0)
                zone = "grid"
            else if (zone === "grid" && column > 0)
                grid.currentIndex = at - 1
            event.accepted = true
            break
        case Qt.Key_Right:
            moved = true
            if (zone === "grid" && column < columns - 1 && at < count - 1)
                grid.currentIndex = at + 1
            else if (zone === "grid" && cancel.exists)
                zone = "cancel"
            event.accepted = true
            break
        case Qt.Key_Return:
        case Qt.Key_Enter:
            moved = true
            if (zone === "grid" && at >= 0)
                colours.act(at, "select")
            else if (zone === "cancel")
                window.click(7)
            event.accepted = true
            break
        default:
            event.accepted = false
        }
    }
}

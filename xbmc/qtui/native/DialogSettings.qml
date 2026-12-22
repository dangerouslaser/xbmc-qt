/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// Every settings dialog Kodi builds on DialogSettings.xml: the player's audio,
// subtitle and video settings, timer settings, and the others. Kodi builds
// the rows (SettingsRows) and the buttons it offers (OK 28, cancel 29, a
// custom one 30); Back is Kodi's. Over the playing video it is a panel at the
// right edge, as small as its rows, so the picture and what a change does to
// it stay in sight; elsewhere it is a dialog in the middle.
FocusScope {
    id: dialog

    property bool open
    property bool busy
    property bool keepAlive: true

    width: 1920
    height: 1080
    focus: true

    WindowItems {
        id: window
        active: false
    }
    ControlState { id: heading; controlId: 2 }
    ControlState { id: ok; controlId: 28 }
    ControlState { id: cancel; controlId: 29 }
    ControlState { id: custom; controlId: 30 }
    readonly property var buttons: [ok, cancel, custom].filter(b => b.exists && b.visible && b.label !== "")

    InfoBool {
        id: overVideo
        expression: "Window.IsActive(fullscreenvideo)"
    }
    // Decided as it opens, and followed while open, not while kept hidden:
    // a start would lay it out again for the video under it.
    property bool side: false
    Binding on side {
        when: dialog.open
        value: overVideo.value
        restoreMode: Binding.RestoreNone
    }

    // "rows" or "buttons"
    property string zone: "rows"
    property int button: 0

    property real appear: 0
    onOpenChanged: {
        busy = true
        if (open) {
            zone = "rows"
            button = 0
            rows.follow()
            leaving.stop()
            arrival.restart()
        } else {
            NativeState.remember("DialogSettings", "anchor", null)
            arrival.stop()
            leaving.restart()
        }
    }
    // where the dialog a row opens (DialogSlider) is to sit: on that row
    function rememberRow() {
        const row = rows.currentRow
        NativeState.remember("DialogSettings", "anchor", !row ? null : {
            side: dialog.side,
            x: panel.x,
            width: panel.width,
            top: panel.y + panel.headerHeight,
            bottom: panel.y + panel.headerHeight + rows.height,
            row: row.mapToItem(dialog, 0, 0).y,
            rowHeight: row.height
        })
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

    Rectangle {
        anchors.fill: parent
        visible: !dialog.side
        color: "#99000000"
        opacity: dialog.appear
    }

    Rectangle {
        id: panel

        readonly property real headerHeight: 84
        readonly property real footHeight: dialog.buttons.length > 0 ? 70 + 24 : 12

        width: dialog.side ? 720 : 1160
        height: headerHeight + rows.height + footHeight
        x: dialog.side ? dialog.width - width - 48 + (1 - dialog.appear) * 40 : (dialog.width - width) / 2
        y: dialog.side ? Math.max((dialog.height - height) / 2, 48) : (dialog.height - height) / 2
        color: Style.dialog
        opacity: dialog.appear
        scale: dialog.side ? 1 : 0.96 + 0.04 * dialog.appear

        Rectangle {
            width: parent.width
            height: panel.headerHeight
            color: "#e6101418"

            Text {
                anchors.verticalCenter: parent.verticalCenter
                x: 28
                width: parent.width - 56
                text: heading.label
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 32
                color: Style.text
            }
        }

        SettingsRows {
            id: rows
            y: panel.headerHeight
            width: parent.width
            maxHeight: dialog.height - 96 - panel.headerHeight - panel.footHeight
            active: dialog.zone === "rows"
        }

        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            y: panel.headerHeight + rows.height + 12
            spacing: 16

            Repeater {
                model: dialog.buttons

                delegate: Rectangle {
                    required property int index
                    required property var modelData
                    readonly property bool lit: dialog.zone === "buttons" && index === dialog.button

                    width: 260
                    height: 70
                    color: lit ? Style.accent : "#1fffffff"
                    opacity: modelData.enabled ? 1 : 0.4

                    Text {
                        anchors.centerIn: parent
                        width: parent.width - 32
                        horizontalAlignment: Text.AlignHCenter
                        text: modelData.label
                        elide: Text.ElideRight
                        font.family: Style.font
                        font.pixelSize: 27
                        color: Style.text
                    }
                }
            }
        }
    }

    Keys.onPressed: event => {
        if (!open) {
            event.accepted = event.key !== Qt.Key_Back
            return
        }
        event.accepted = true
        if (zone === "buttons") {
            switch (event.key) {
            case Qt.Key_Left: button = Math.max(button - 1, 0); buttons[button].act("noop"); break
            case Qt.Key_Right: button = Math.min(button + 1, buttons.length - 1); buttons[button].act("noop"); break
            case Qt.Key_Up:
                if (rows.currentRow) {
                    zone = "rows"
                    rows.currentRow.ctl.act("noop")
                }
                break
            case Qt.Key_Return: case Qt.Key_Enter:
                if (button < buttons.length && buttons[button].enabled)
                    window.click(buttons[button].controlId)
                break
            case Qt.Key_Down: break
            default: event.accepted = false
            }
            return
        }
        switch (event.key) {
        case Qt.Key_Up:
            rows.step(false)
            break
        case Qt.Key_Down:
            if (!rows.step(true) && buttons.length > 0) {
                zone = "buttons"
                button = Math.min(button, buttons.length - 1)
                // Kodi's focus too, so that System.CurrentControl names the lit button
                buttons[button].act("noop")
            }
            break
        default:
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                rememberRow()
            event.accepted = rows.key(event)
        }
    }
}

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// Kodi's slider dialog (CGUIDialogSlider): a heading (control 10), the value
// as text (12) and the slider (11) whose moves Kodi hands to whoever opened
// it, as they happen. Left and Right go to the slider; Select and Back are
// Kodi's and close it. Opened from a row of the settings panel over the
// video, it sits on that row in the panel's column, below the panel's
// heading, so the picture shows what the change does; over the video
// otherwise, at the right edge; elsewhere, in the middle.
FocusScope {
    id: dialog

    property bool open
    property bool busy
    property bool keepAlive: true

    width: 1920
    height: 1080
    focus: true

    ControlState { id: heading; controlId: 10 }
    ControlState { id: slider; controlId: 11 }
    ControlState { id: valueText; controlId: 12 }

    InfoBool {
        id: overVideo
        expression: "Window.IsActive(fullscreenvideo)"
    }
    // the settings panel's row it was opened from, if any (DialogSettings)
    property var anchor: null
    readonly property bool onPanel: anchor !== null && anchor.side
    // Decided as it opens, and followed while open, not while kept hidden:
    // a start would lay it out again for the video under it.
    property bool overVideoOpen: false
    Binding on overVideoOpen {
        when: dialog.open
        value: overVideo.value
        restoreMode: Binding.RestoreNone
    }
    readonly property bool side: onPanel || overVideoOpen

    property real appear: 0
    onOpenChanged: {
        busy = true
        if (open) {
            anchor = NativeState.value("DialogSettings", "anchor", null)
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

    Rectangle {
        anchors.fill: parent
        visible: !dialog.side
        color: "#99000000"
        opacity: dialog.appear
    }

    Rectangle {
        id: card

        width: dialog.onPanel ? dialog.anchor.width : 720
        height: 156
        x: dialog.onPanel ? dialog.anchor.x
                          : dialog.side ? dialog.width - width - 48 : (dialog.width - width) / 2
        y: dialog.onPanel ? Math.max(dialog.anchor.top,
                                     Math.min(dialog.anchor.row + (dialog.anchor.rowHeight - height) / 2,
                                              dialog.anchor.bottom - height))
                          : dialog.side ? dialog.height - height - 48 : (dialog.height - height) / 2
        color: Style.dialog
        border.width: dialog.onPanel ? 2 : 0
        border.color: Style.accent
        opacity: dialog.appear
        scale: dialog.side ? 1 : 0.96 + 0.04 * dialog.appear

        Text {
            x: 28
            y: 22
            width: parent.width - 56 - value.implicitWidth - 24
            text: Style.plainLabel(heading.label)
            elide: Text.ElideRight
            font.family: Style.font
            font.pixelSize: 27
            color: Style.text
        }
        Text {
            id: value
            anchors.right: parent.right
            anchors.rightMargin: 28
            y: 22
            text: Style.plainLabel(valueText.label !== "" ? valueText.label : slider.label2)
            font.family: Style.font
            font.pixelSize: 27
            color: Style.text
        }

        // the slider, with the keys that move it
        Text {
            id: less
            x: 24
            anchors.verticalCenter: bar.verticalCenter
            text: "\u2039"
            font.family: Style.font
            font.pixelSize: 40
            color: Style.accent
        }
        Text {
            id: more
            anchors.right: parent.right
            anchors.rightMargin: 24
            anchors.verticalCenter: bar.verticalCenter
            text: "\u203a"
            font.family: Style.font
            font.pixelSize: 40
            color: Style.accent
        }
        Rectangle {
            id: bar
            x: 64
            y: 104
            width: parent.width - 128
            height: 6
            color: "#33ffffff"
            readonly property real position: Math.max(0, Math.min(slider.value, 100)) / 100
            Rectangle {
                width: parent.width * parent.position
                height: parent.height
                color: Style.accent
            }
            // the mark of the OSD seek bar while it seeks
            Rectangle {
                x: parent.width * parent.position - width / 2
                anchors.verticalCenter: parent.verticalCenter
                width: 6
                height: 36
                color: Style.text
            }
        }
    }

    Keys.onPressed: event => {
        if (!open) {
            event.accepted = event.key !== Qt.Key_Back
            return
        }
        switch (event.key) {
        case Qt.Key_Left:
        case Qt.Key_Right:
            slider.act(event.key === Qt.Key_Left ? "left" : "right")
            event.accepted = true
            break
        case Qt.Key_Up:
        case Qt.Key_Down:
            event.accepted = true
            break
        default:
            // Select and Back: Kodi closes it
            event.accepted = false
        }
    }
}

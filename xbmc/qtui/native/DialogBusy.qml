/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// Kodi's busy dialog (CGUIDialogBusy, and the one Back cannot cancel): a
// ring turning on a small card in the middle of the screen, which stays as
// it is under it. Shown, as the skin has it, only while it is the topmost
// modal dialog and the player is not caching. Keys go on to Kodi, where
// Back cancels what it waits for.
Item {
    id: dialog

    property bool open
    property bool busy
    // Hidden, not destroyed, when the window closes.
    property bool keepAlive: true
    // Keys and focus stay with the window under it, which keeps its look.
    readonly property bool takesKeys: false

    width: 1920
    height: 1080

    InfoBool {
        id: topmost
        expression: "Window.IsModalDialogTopmost(busydialog) | Window.IsModalDialogTopmost(busydialognocancel)"
    }
    readonly property bool shown: open && topmost.value && !Kodi.player.caching

    property real appear: 0
    onShownChanged: {
        busy = true
        if (shown) {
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
        anchors.centerIn: parent
        width: 152
        height: 152
        visible: dialog.appear > 0
        opacity: dialog.appear
        scale: 0.92 + 0.08 * dialog.appear
        color: Style.dialog

        ProgressRing {
            anchors.centerIn: parent
            size: 72
            value: 0.28

            RotationAnimator on rotation {
                from: 0
                to: 360
                duration: 900
                loops: Animation.Infinite
                running: dialog.appear > 0
            }
        }
    }
}

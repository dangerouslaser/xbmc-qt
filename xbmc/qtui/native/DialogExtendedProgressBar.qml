/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// Kodi's background tasks: library updates, EPG imports, add-on jobs.
// CGUIDialogExtendedProgressBar shows one task at a time in its header (30),
// title (31) and progress (32), every 2 s the next when there are several;
// this shows them on the notifications' card at the right edge, under a
// notification while one is up, and changes task with a short fade.
Item {
    id: dialog

    property bool open
    property bool busy
    // Hidden, not destroyed, when the window closes.
    property bool keepAlive: true

    width: 1920
    height: 1080

    ControlState { id: header; controlId: 30 }
    ControlState { id: title; controlId: 31 }
    ControlState { id: bar; controlId: 32 }
    WindowStatus {
        id: notification
        window: "notification"
    }

    readonly property string wanted: header.label + "\n" + title.label
    property string shown

    function take() {
        shown = wanted
        card.caption = header.label
        card.message = title.label
    }

    property real appear: 0

    onOpenChanged: {
        if (open) {
            leaving.stop()
            swap.stop()
            card.textOpacity = 1
            take()
            arrival.restart()
        } else {
            arrival.stop()
            busy = true
            leaving.restart()
        }
    }
    onWantedChanged: {
        if (!open || wanted === shown)
            return
        // the same task's next step changes in place, another task fades in
        if (appear < 0.5 || header.label === card.caption)
            take()
        else if (!swap.running)
            swap.restart()
    }

    NumberAnimation {
        id: arrival
        target: dialog
        property: "appear"
        to: 1
        duration: Style.move
        easing.type: Easing.OutCubic
    }
    NumberAnimation {
        id: leaving
        target: dialog
        property: "appear"
        to: 0
        duration: Style.quick
        easing.type: Easing.InCubic
        onFinished: dialog.busy = false
    }
    SequentialAnimation {
        id: swap
        NumberAnimation {
            target: card
            property: "textOpacity"
            to: 0
            duration: 120
        }
        ScriptAction { script: dialog.take() }
        NumberAnimation {
            target: card
            property: "textOpacity"
            to: 1
            duration: Style.quick
        }
    }

    Toast {
        id: card
        x: dialog.width - width * dialog.appear
        y: notification.visible ? 160 + height + 16 : 160
        visible: dialog.appear > 0
        progress: bar.exists ? bar.value / 100 : -1

        Behavior on y {
            NumberAnimation { duration: Style.move; easing.type: Easing.OutCubic }
        }
    }
}

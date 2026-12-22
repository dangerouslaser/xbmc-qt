/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// Kodi's notifications. CGUIDialogKaiToast takes them from its queue one at
// a time and puts the icon (400), caption (401) and message (402) in its
// controls; this shows each as a card sliding in at the right edge under
// the clock. The next one in the queue slides the one shown away.
Item {
    id: dialog

    property bool open
    property bool busy
    // Hidden, not destroyed, when the window closes.
    property bool keepAlive: true

    width: 1920
    height: 1080

    ControlState { id: icon; controlId: 400 }
    ControlState { id: caption; controlId: 401 }
    ControlState { id: message; controlId: 402 }
    readonly property string wanted: [icon.texture, caption.label, message.label].join("\n")
    property string shown

    function take() {
        shown = wanted
        card.icon = icon.texture
        card.caption = caption.label
        card.message = message.label
    }

    property real appear: 0

    onOpenChanged: {
        if (open) {
            leaving.stop()
            if (!next.running) {
                take()
                arrival.restart()
            }
        } else {
            arrival.stop()
            next.stop()
            busy = true
            leaving.restart()
        }
    }
    onWantedChanged: {
        if (!open || wanted === shown || caption.label === "" && message.label === "")
            return
        // still coming in: the card is barely on screen yet
        if (arrival.running && appear < 0.5) {
            take()
            return
        }
        arrival.stop()
        next.restart()
    }

    NumberAnimation {
        id: arrival
        target: dialog
        property: "appear"
        to: 1
        duration: Style.move
        easing.type: Easing.OutCubic
    }
    SequentialAnimation {
        id: next
        NumberAnimation {
            target: dialog
            property: "appear"
            to: 0
            duration: Style.quick
            easing.type: Easing.InCubic
        }
        ScriptAction { script: dialog.take() }
        NumberAnimation {
            target: dialog
            property: "appear"
            to: 1
            duration: Style.move
            easing.type: Easing.OutCubic
        }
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

    Toast {
        id: card
        x: dialog.width - width * dialog.appear
        y: 160
        visible: dialog.appear > 0
    }
}

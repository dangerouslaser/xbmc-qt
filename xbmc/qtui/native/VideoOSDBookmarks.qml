/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The bookmarks and chapters of the playing video (CGUIDialogVideoBookmarks),
// a strip at the foot of the picture: Kodi's buttons (create, clear, the
// episode bookmark while it is enabled) over its panel of bookmarks and
// chapters (11). Kodi keeps the panel's cursor: Left and Right move it
// there, so Select goes to the item Kodi has and its context menu (remove)
// is for that item.
FocusScope {
    id: dialog

    property bool open
    property bool busy
    property bool keepAlive: true

    width: 1920
    height: 1080
    focus: true

    WindowItems {
        id: items
        control: 11
    }
    ContainerState { id: kodiPanel; controlId: 11 }
    ControlState { id: panelControl; controlId: 11 }
    ControlState { id: addButton; controlId: 2 }
    ControlState { id: clearButton; controlId: 3 }
    ControlState { id: episodeButton; controlId: 4 }
    readonly property var buttons: [addButton, clearButton, episodeButton].filter(b => b.exists && b.enabled)
    readonly property int current: Math.min(Math.max(kodiPanel.offset + kodiPanel.cursor, 0), items.count - 1)

    // "buttons" or "items"
    property string zone: "buttons"
    property int button: 0
    // the last bookmark removed: back to the buttons
    Connections {
        target: items
        function onCountChanged() {
            if (items.count === 0 && dialog.zone === "items" && dialog.buttons.length > 0) {
                dialog.zone = "buttons"
                dialog.buttons[dialog.button].act("noop")
            }
        }
    }

    property real appear: 0
    onOpenChanged: {
        busy = true
        if (open) {
            zone = "buttons"
            button = 0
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
        id: panel

        readonly property real pad: 28
        readonly property real buttonsHeight: 64

        x: 40
        width: dialog.width - 80
        height: pad + buttonsHeight + 24 + 252 + pad
        y: dialog.height - 40 - height + (1 - dialog.appear) * 24
        color: "#e6101418"
        opacity: dialog.appear

        Row {
            x: panel.pad
            y: panel.pad
            spacing: 16

            Text {
                height: panel.buttonsHeight
                verticalAlignment: Text.AlignVCenter
                rightPadding: 24
                text: Kodi.localize(298)
                font.family: Style.font
                font.pixelSize: 30
                color: Style.text
            }
            Repeater {
                model: dialog.buttons
                Rectangle {
                    required property int index
                    required property var modelData
                    readonly property bool lit: dialog.zone === "buttons" && index === dialog.button

                    width: Math.max(label.implicitWidth + 48, 240)
                    height: panel.buttonsHeight
                    color: lit ? Style.accent : "#1fffffff"
                    Text {
                        id: label
                        anchors.centerIn: parent
                        text: modelData.label
                        font.family: Style.font
                        font.pixelSize: 24
                        color: Style.text
                    }
                }
            }
        }

        Text {
            x: panel.pad
            y: panel.pad + panel.buttonsHeight + 24
            width: panel.width - 2 * panel.pad
            height: 252
            visible: items.count === 0
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            text: Kodi.localize(31155)
            font.family: Style.font
            font.pixelSize: 30
            color: Style.dimText
        }

        ListView {
            id: strip
            x: panel.pad
            y: panel.pad + panel.buttonsHeight + 24
            width: panel.width - 2 * panel.pad
            height: 252
            orientation: ListView.Horizontal
            spacing: 24
            clip: true
            interactive: false
            highlightFollowsCurrentItem: false
            model: items
            currentIndex: dialog.current
            onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)

            delegate: Item {
                id: entry

                required property int index
                required property string label
                required property string label2
                required property var art
                readonly property bool lit: dialog.zone === "items" && index === strip.currentIndex

                width: 320
                height: strip.height

                Rectangle {
                    id: frame
                    width: parent.width
                    height: 180
                    color: "#33000000"
                    border.width: entry.lit ? 4 : 0
                    border.color: Style.accent
                    Image {
                        anchors.fill: parent
                        anchors.margins: frame.border.width
                        visible: !!entry.art.thumb
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                        sourceSize: Qt.size(320, 180)
                        source: visible ? Kodi.image(entry.art.thumb) : ""
                    }
                    // a chapter without a picture of its own
                    Image {
                        anchors.centerIn: parent
                        width: 96
                        height: 96
                        visible: !entry.art.thumb
                        fillMode: Image.PreserveAspectFit
                        sourceSize: Qt.size(width, height)
                        source: visible ? Kodi.image("DefaultVideo.png") : ""
                    }
                }
                Text {
                    y: frame.height + 10
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: entry.label
                    elide: Text.ElideRight
                    font.family: Style.font
                    font.pixelSize: 24
                    color: Style.text
                }
                Text {
                    y: frame.height + 40
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: entry.label2
                    font.family: Style.font
                    font.pixelSize: 21
                    color: entry.lit ? Style.text : Style.dimText
                }
            }
        }
    }

    Keys.onPressed: event => {
        if (!open) {
            event.accepted = event.key !== Qt.Key_Back
            return
        }
        switch (event.key) {
        case Qt.Key_Up:
        case Qt.Key_Down:
            // the skin's buttons and panel lead to each other
            if (zone === "buttons" && items.count > 0) {
                zone = "items"
                panelControl.act("noop")
            } else if (zone === "items" && buttons.length > 0) {
                zone = "buttons"
                button = Math.min(button, buttons.length - 1)
                buttons[button].act("noop")
            }
            event.accepted = true
            break
        case Qt.Key_Left:
        case Qt.Key_Right: {
            const step = event.key === Qt.Key_Right ? 1 : -1
            if (zone === "items") {
                panelControl.act(step > 0 ? "right" : "left")
            } else if (buttons.length > 0) {
                button = Math.min(Math.max(button + step, 0), buttons.length - 1)
                buttons[button].act("noop")
            }
            event.accepted = true
            break
        }
        case Qt.Key_Return:
        case Qt.Key_Enter:
            if (zone === "items")
                panelControl.act("select")
            else if (button < buttons.length)
                buttons[button].act("select")
            event.accepted = true
            break
        default:
            // Back closes, the context menu removes a bookmark: Kodi's
            event.accepted = false
        }
    }
}

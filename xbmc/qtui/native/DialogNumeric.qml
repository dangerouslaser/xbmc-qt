/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The numeric input: what is asked (1), the value as Kodi formats it (4),
// with the field of a date, time or IP address being typed lit and the rest
// dimmed, the pad (digits 10-19, previous field 20, next field 22) and
// backspace (23) and done (21). The arrows and Select go to the control
// Kodi has focused; digits, Backspace, a keyboard's Enter and the remote's
// previous and next are not taken, so the dialog has them. A card in the
// middle, or at the lower right over the playing video.
FocusScope {
    id: pad

    property bool open
    property bool busy
    property bool keepAlive: true

    width: 1920
    height: 1080
    focus: true

    InfoBool {
        id: overVideo
        expression: "Window.IsActive(fullscreenvideo)"
    }
    // Decided as it opens, and followed while open, not while kept hidden:
    // a start would lay it out again for the video under it.
    property bool compact: false
    Binding on compact {
        when: pad.open
        value: overVideo.value
        restoreMode: Binding.RestoreNone
    }

    readonly property int keyWidth: compact ? 100 : 120
    readonly property int keyHeight: compact ? 72 : 96
    readonly property int gap: 8
    readonly property int sideWidth: compact ? 130 : 160
    readonly property int margin: compact ? 24 : 32

    ControlState { id: message; controlId: 1 }
    ControlState { id: value; controlId: 4 }
    ControlState { id: done; controlId: 21 }

    // the control Kodi has focused (the dialog focuses done on opening)
    property var current: done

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
        target: pad
        property: "appear"
        to: 1
        duration: Style.quick
        easing.type: Easing.OutCubic
        onFinished: pad.busy = false
    }
    NumberAnimation {
        id: leaving
        target: pad
        property: "appear"
        to: 0
        duration: 120
        easing.type: Easing.InCubic
        onFinished: pad.busy = false
    }

    component Key: Rectangle {
        id: key

        required property int controlId
        readonly property alias control: ctl
        readonly property bool lit: ctl.focused

        width: pad.keyWidth
        height: pad.keyHeight
        visible: ctl.visible
        color: lit ? Style.accent : "#1fffffff"

        ControlState {
            id: ctl
            controlId: key.controlId
            onFocusedChanged: if (focused) pad.current = ctl
            Component.onCompleted: if (focused) pad.current = ctl
        }
    }

    Rectangle {
        anchors.fill: parent
        visible: !pad.compact
        color: "#99000000"
        opacity: pad.appear
    }

    Rectangle {
        id: card

        x: pad.compact ? parent.width - 60 - width : (parent.width - width) / 2
        y: pad.compact ? parent.height - 60 - height : (parent.height - height) / 2
        width: pad.margin + keys.width + pad.gap + pad.sideWidth + pad.margin
        height: keys.y + keys.height + pad.margin
        color: Style.dialog
        opacity: pad.appear
        scale: 0.96 + 0.04 * pad.appear

        Rectangle {
            id: header
            width: parent.width
            height: pad.compact ? 64 : 84
            color: "#e6101418"

            Text {
                anchors.verticalCenter: parent.verticalCenter
                x: pad.margin
                width: parent.width - 2 * pad.margin
                text: Kodi.localize(31161)
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: pad.compact ? 26 : 32
                color: Style.text
            }
        }

        Text {
            id: question
            x: pad.margin
            y: header.height + 20
            width: parent.width - 2 * pad.margin
            visible: text !== ""
            text: message.label
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            font.family: Style.font
            font.pixelSize: pad.compact ? 22 : 26
            color: Style.dimText
        }

        // the value; outside Kodi's highlight, when it has one, dimmed
        Rectangle {
            id: field

            readonly property string text: value.label
            readonly property bool parts: value.highlightStart < value.highlightEnd
            readonly property var chars: Array.from(text)

            x: pad.margin
            y: question.visible ? question.y + question.height + 16 : header.height + 24
            width: parent.width - 2 * pad.margin
            height: pad.compact ? 64 : 84
            color: "#1fffffff"

            Row {
                anchors.centerIn: parent

                Repeater {
                    model: field.parts
                           ? [field.chars.slice(0, value.highlightStart).join(""),
                              field.chars.slice(value.highlightStart, value.highlightEnd).join(""),
                              field.chars.slice(value.highlightEnd).join("")]
                           : ["", field.text, ""]
                    delegate: Text {
                        id: part
                        required property int index
                        required property string modelData

                        text: modelData
                        font.family: Style.font
                        font.pixelSize: pad.compact ? 34 : 42
                        color: index === 1 ? Style.text : Style.dimText

                        Rectangle {
                            anchors.top: parent.bottom
                            width: parent.width
                            height: 3
                            visible: field.parts && part.index === 1
                            color: Style.accent
                        }
                    }
                }
            }
        }

        Grid {
            id: keys
            x: pad.margin
            y: field.y + field.height + 24
            columns: 3
            spacing: pad.gap

            Repeater {
                model: [11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 10, 22]
                delegate: Key {
                    id: digit
                    required property int modelData
                    readonly property string icon: modelData === 20 ? "icons/keyboard/arrowleft.png"
                                                   : modelData === 22 ? "icons/keyboard/arrowright.png" : ""
                    controlId: modelData

                    Text {
                        anchors.centerIn: parent
                        visible: digit.icon === ""
                        text: digit.control.label
                        font.family: Style.font
                        font.pixelSize: pad.compact ? 30 : 38
                        color: Style.text
                    }
                    Image {
                        anchors.centerIn: parent
                        visible: digit.icon !== ""
                        width: 24
                        height: 36
                        fillMode: Image.PreserveAspectFit
                        source: digit.icon !== "" ? Kodi.image(digit.icon) : ""
                    }
                }
            }
        }

        Column {
            x: keys.x + keys.width + pad.gap
            y: keys.y
            spacing: pad.gap

            Repeater {
                model: [23, 21]
                delegate: Key {
                    id: button
                    required property int modelData
                    controlId: modelData
                    width: pad.sideWidth
                    height: (keys.height - pad.gap) / 2

                    Text {
                        anchors.centerIn: parent
                        width: parent.width - 24
                        horizontalAlignment: Text.AlignHCenter
                        text: button.control.label
                        wrapMode: Text.WordWrap
                        fontSizeMode: Text.HorizontalFit
                        minimumPixelSize: 16
                        font.family: Style.font
                        font.pixelSize: pad.compact ? 22 : 26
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
        switch (event.key) {
        case Qt.Key_Up:
            current.act("up")
            break
        case Qt.Key_Down:
            current.act("down")
            break
        case Qt.Key_Left:
            current.act("left")
            break
        case Qt.Key_Right:
            current.act("right")
            break
        case Qt.Key_Return:
        case Qt.Key_Enter:
            current.act("select")
            break
        default:
            event.accepted = false
        }
    }
}

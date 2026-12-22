/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// qtui-when: Window.Is(yesnodialog) | Window.Is(okdialog) | Window.Is(progressdialog)
import QtQuick
import Kodi

// The yes/no, OK and progress dialogs. CGUIDialogYesNo, CGUIDialogOK and
// CGUIDialogProgress give their heading (1), text (9), the progress (20,
// shown by the progress dialog alone) and the labels of the buttons they
// offer (11 yes or OK, 10 no or cancel, 12 a third choice) to the
// controls; this shows them and clicks the one chosen.
FocusScope {
    id: dialog

    property bool open
    property bool busy
    // Hidden, not destroyed, when the window closes.
    property bool keepAlive: true

    width: 1920
    height: 1080
    focus: true

    WindowItems {
        id: window
        active: false
    }
    ControlState { id: heading; controlId: 1 }
    ControlState { id: textbox; controlId: 9 }
    ControlState { id: yes; controlId: 11 }
    ControlState { id: no; controlId: 10 }
    ControlState { id: custom; controlId: 12 }
    ControlState { id: progress; controlId: 20 }
    readonly property bool progressShown: progress.exists && progress.visible
    readonly property var buttons: [yes, no, custom].filter(b => b.exists && b.visible)

    // Kodi's label markup taken out: [CR] a new line, the others dropped
    function plain(label) {
        return label.replace(/\[CR\]/g, "\n")
                    .replace(/\[\/?(B|I|LIGHT|UPPERCASE|LOWERCASE|CAPITALIZE|TABS)\]|\[COLOR [^\]]*\]|\[\/COLOR\]/g, "")
    }

    property int button: 0
    // the button Kodi focuses, until a key moves
    property bool moved: false

    function place() {
        if (open && !moved)
            button = Math.max(buttons.findIndex(b => b.focused), 0)
    }
    onButtonsChanged: place()
    Connections {
        target: yes
        function onFocusedChanged() { dialog.place() }
    }
    Connections {
        target: no
        function onFocusedChanged() { dialog.place() }
    }
    Connections {
        target: custom
        function onFocusedChanged() { dialog.place() }
    }

    property real appear: 0

    onOpenChanged: {
        busy = true
        if (open) {
            moved = false
            text.first = 0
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

    Rectangle {
        anchors.fill: parent
        color: "#99000000"
        opacity: dialog.appear
    }

    Rectangle {
        id: panel
        anchors.centerIn: parent
        width: 1000
        height: header.height + text.height + 80 + (dialog.progressShown ? bar.height + 40 : 0)
                + (row.height > 0 ? row.height + 40 : 0)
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
                x: 40
                width: parent.width - 80
                text: heading.label
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 34
                color: Style.text
            }
        }

        // Kodi's text, whole lines of it: scrolled by Up and Down, three lines
        // at a time, when there are more than fit
        Item {
            id: text
            // the first line shown
            property int first: 0
            readonly property real line: body.lineCount > 0 ? body.implicitHeight / body.lineCount : 0
            readonly property int rows: Math.min(body.lineCount, 12)
            readonly property int lastFirst: Math.max(body.lineCount - rows, 0)

            x: 40
            y: header.height + 40
            width: parent.width - 80
            // a progress dialog's text changes as it goes: room for three lines, so the card keeps its size
            height: Math.max(rows, dialog.progressShown ? 3 : 2) * line
            clip: true

            Text {
                id: body
                y: -text.first * text.line
                width: parent.width
                text: dialog.plain(textbox.label)
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                font.family: Style.font
                font.pixelSize: 28
                lineHeight: 1.1
                color: Style.text
            }
        }

        Rectangle {
            id: bar
            visible: dialog.progressShown
            x: 40
            y: text.y + text.height + 40
            width: parent.width - 80
            height: 8
            color: "#1fffffff"

            Rectangle {
                width: parent.width * Math.max(0, Math.min(progress.value, 100)) / 100
                height: parent.height
                color: Style.accent
            }
        }

        Row {
            id: row
            anchors.horizontalCenter: parent.horizontalCenter
            y: (dialog.progressShown ? bar.y + bar.height : text.y + text.height) + 40

            Repeater {
                model: dialog.buttons

                delegate: Rectangle {
                    required property int index
                    required property var modelData
                    readonly property bool lit: index === dialog.button

                    width: 280
                    height: 70
                    color: lit ? Style.accent : "#1fffffff"

                    Text {
                        anchors.centerIn: parent
                        width: parent.width - 32
                        horizontalAlignment: Text.AlignHCenter
                        text: modelData.label
                        elide: Text.ElideRight
                        font.family: Style.font
                        font.pixelSize: 28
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
        switch (event.key) {
        case Qt.Key_Left:
        case Qt.Key_Right:
            moved = true
            button = Math.min(Math.max(button + (event.key === Qt.Key_Right ? 1 : -1), 0), buttons.length - 1)
            event.accepted = true
            break
        case Qt.Key_Up:
        case Qt.Key_Down:
            text.first = Math.min(Math.max(text.first + (event.key === Qt.Key_Down ? 3 : -3), 0), text.lastFirst)
            event.accepted = true
            break
        case Qt.Key_Return:
        case Qt.Key_Enter:
            moved = true
            if (button < buttons.length)
                window.click(buttons[button].controlId)
            event.accepted = true
            break
        default:
            event.accepted = false
        }
    }
}

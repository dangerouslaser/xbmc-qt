/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The guide's Navigate sheet, as Kodi's guide controls: a row of jumps in
// time and one of channels, and a channel number typed. It lies over the
// guide's details, so the grid moves in sight under it with each jump, and
// stays open until Back.
Rectangle {
    id: sheet

    property bool open
    // a channel of the list plays
    property bool playing
    // the focused channel and programme time, and the programme's title
    property string when
    property string title

    // "first", "back", "now", "forward", "last", "date"; "firstChannel", "playingChannel",
    // "lastChannel"
    signal go(string what)
    signal number(string digits)

    readonly property var rows: [
        [{ what: "first", label: Kodi.localize(19063) }, { what: "back", label: Kodi.localize(19317) },
         { what: "now", label: Kodi.localize(19070) }, { what: "forward", label: Kodi.localize(19318) },
         { what: "last", label: Kodi.localize(19064) }, { what: "date", label: Kodi.localize(19288) }],
        [{ what: "firstChannel", label: Kodi.localize(19322) }]
            .concat(playing ? [{ what: "playingChannel", label: Kodi.localize(19323) }] : [])
            .concat([{ what: "lastChannel", label: Kodi.localize(19324) }])
    ]
    property int row: 0
    property int column: 2
    property string digits: ""

    // on Kodi's "Current programme", as its menu opens
    function show() {
        row = 0
        column = 2
        digits = ""
        open = true
    }
    // REMOTE_0..9
    function digit(n) {
        digits = (digits + n).slice(-5)
        digitsDone.restart()
    }
    Delay {
        id: digitsDone
        interval: 1500
        onTriggered: {
            sheet.number(sheet.digits)
            sheet.digits = ""
        }
    }

    // Left, Right, Up, Down, Select; Back closes it.
    function key(event) {
        switch (event.key) {
        case Qt.Key_Left: column = Math.max(column - 1, 0); break
        case Qt.Key_Right: column = Math.min(column + 1, rows[row].length - 1); break
        case Qt.Key_Up:
        case Qt.Key_Down:
            row = event.key === Qt.Key_Down ? 1 : 0
            column = Math.min(column, rows[row].length - 1)
            break
        case Qt.Key_Return: case Qt.Key_Enter:
            if (digits !== "") {
                digitsDone.stop()
                digitsDone.triggered()
            } else {
                go(rows[row][column].what)
            }
            break
        case Qt.Key_Back:
            digitsDone.stop()
            digits = ""
            open = false
            break
        }
    }

    x: 80
    y: 96
    width: parent.width - 160
    height: 250
    color: Style.dialog
    opacity: open ? 1 : 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: Style.quick } }

    // where the guide is: the focused programme
    Text {
        x: 32
        y: 22
        width: parent.width - 64 - (digitsBox.visible ? digitsBox.width + 24 : 0)
        text: sheet.when + (sheet.title ? "   \u00b7   " + sheet.title : "")
        elide: Text.ElideRight
        font.family: Style.font
        font.pixelSize: 24
        color: Style.dimText
    }

    Column {
        x: 32
        y: 74
        spacing: 16
        Repeater {
            model: sheet.rows.length
            Row {
                id: line
                required property int index
                spacing: 12
                Text {
                    width: 180
                    height: 64
                    verticalAlignment: Text.AlignVCenter
                    text: Kodi.localize(line.index === 0 ? 19325 : 19148)
                    font.family: Style.boldFont
                    font.bold: true
                    font.pixelSize: 20
                    font.letterSpacing: 2
                    font.capitalization: Font.AllUppercase
                    color: Style.dimText
                }
                Repeater {
                    model: sheet.rows[line.index]
                    Rectangle {
                        required property int index
                        required property var modelData
                        readonly property bool lit: sheet.row === line.index && sheet.column === index
                        width: label.implicitWidth + 48
                        height: 64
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
        }
    }

    // a channel number being typed
    Rectangle {
        id: digitsBox
        visible: sheet.digits !== ""
        anchors.right: parent.right
        anchors.rightMargin: 32
        y: 14
        width: digitsRow.width + 32
        height: 48
        color: Style.dialog
        border.color: Style.text
        border.width: 2
        Row {
            id: digitsRow
            anchors.centerIn: parent
            spacing: 14
            Text {
                anchors.baseline: digitsText.baseline
                text: Kodi.localize(19029)
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 20
                font.letterSpacing: 2
                font.capitalization: Font.AllUppercase
                color: Style.dimText
            }
            Text {
                id: digitsText
                text: sheet.digits + "_"
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 26
                color: Style.text
            }
        }
    }
}

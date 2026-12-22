/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The guide search form (CGUIDialogPVRGuideSearch): the term, the filter in
// two columns as Estuary lays it out, and the dialog's buttons. Every row is
// Kodi's control, shown as Kodi has it and operated through it: Select toggles
// a radio button, opens an edit's keyboard or date input, clicks a button;
// Left and Right step a spin. Rows Kodi disables are dimmed and passed over.
FocusScope {
    id: dialog

    property bool open
    property bool busy
    // Hidden, not destroyed, when the window closes.
    property bool keepAlive: true

    width: 1920
    height: 1080
    focus: true

    readonly property var columns: [
        [10, 11, 14, 32, 16, 30, 18, 20, 22, 24],
        [12, 13, 15, 33, 17, 31, 19, 21, 23, 27]
    ]
    readonly property var buttonIds: [26, 29, 28, 25]

    ControlState { id: term; controlId: 9 }

    // What has focus: "term", "rows" (column, row) or "buttons" (button).
    property string section: "term"
    property int column: 0
    property int row: 0
    property int button: 0

    function rowControl(c, r) {
        const entry = (c === 0 ? leftRows : rightRows).itemAt(r)
        return entry ? entry.control : null
    }
    function usable(control) { return control && control.exists && control.visible && control.enabled }
    function focusedControl() {
        if (section === "term")
            return term
        if (section === "rows")
            return rowControl(column, row)
        const entry = buttons.itemAt(button)
        return entry ? entry.control : null
    }

    // the usable row of column c nearest r, looking in direction step first
    function nearest(c, r, step) {
        const n = columns[c].length
        for (let d = 0; d < n; ++d) {
            for (const s of [step, -step]) {
                const i = r + s * d
                if (i >= 0 && i < n && usable(rowControl(c, i)))
                    return i
            }
        }
        return -1
    }
    // the next usable row of column c from r in direction step, or -1 past the end
    function next(c, r, step) {
        for (let i = r + step; i >= 0 && i < columns[c].length; i += step) {
            if (usable(rowControl(c, i)))
                return i
        }
        return -1
    }
    function toRow(c, r, step) {
        const i = nearest(c, r, step)
        if (i < 0)
            return false
        section = "rows"
        column = c
        row = i
        return true
    }

    function move(key) {
        switch (key) {
        case Qt.Key_Up:
        case Qt.Key_Down: {
            const step = key === Qt.Key_Down ? 1 : -1
            if (section === "term") {
                toRow(0, step > 0 ? 0 : columns[0].length - 1, step)
            } else if (section === "rows") {
                const i = next(column, row, step)
                if (i >= 0)
                    row = i
                else
                    section = "term"
            } else {
                button = (button + step + buttonIds.length) % buttonIds.length
            }
            return
        }
        case Qt.Key_Left:
        case Qt.Key_Right: {
            const forward = key === Qt.Key_Right
            if (section === "rows" && rowControl(column, row).type === "spincontrolex") {
                rowControl(column, row).act(forward ? "right" : "left")
            } else if (section === "rows" && column === (forward ? 0 : 1)) {
                toRow(forward ? 1 : 0, row, 1)
            } else if (section === "buttons") {
                toRow(forward ? 0 : 1, row, 1)
            } else {
                section = "buttons"
            }
            return
        }
        }
    }

    // A row Kodi disables while it has focus gives it to the nearest usable one.
    function keepUsable() {
        if (section === "rows" && !usable(rowControl(column, row)) && !toRow(column, row, 1))
            section = "term"
    }

    property real appear: 0

    onOpenChanged: {
        busy = true
        if (open) {
            section = "term"
            column = 0
            row = 0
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
        anchors.fill: parent
        color: "#99000000"
        opacity: dialog.appear
    }

    component Value: Text {
        anchors.verticalCenter: parent.verticalCenter
        elide: Text.ElideRight
        font.family: Style.font
        font.pixelSize: 26
    }

    Rectangle {
        id: panel

        readonly property real pad: 40
        readonly property real columnWidth: 680
        readonly property real gap: 24
        readonly property real formWidth: 2 * columnWidth + gap
        readonly property real rowHeight: 64

        anchors.centerIn: parent
        width: pad + formWidth + 32 + 248 + pad
        height: rows.y + rows.height + pad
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
                x: panel.pad
                text: Kodi.localize(19142)
                font.family: Style.font
                font.pixelSize: 34
                color: Style.text
            }
        }

        // the search term
        Rectangle {
            id: field
            readonly property bool lit: dialog.section === "term"

            x: panel.pad
            y: header.height + 32
            width: panel.formWidth
            height: 80
            color: lit ? Style.accent : "#1fffffff"

            Text {
                x: 28
                width: parent.width - 56
                anchors.verticalCenter: parent.verticalCenter
                text: term.label2 !== "" ? term.label2 : term.hint
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 32
                color: term.label2 !== "" || field.lit ? Style.text : Style.dimText
            }
        }

        Text {
            id: help
            x: panel.pad
            y: field.y + field.height + 16
            width: panel.formWidth
            text: Kodi.localize(19001) + " " + Kodi.localize(19002)
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            font.family: Style.font
            font.pixelSize: 22
            color: Style.dimText
        }

        Row {
            id: rows
            x: panel.pad
            y: help.y + help.height + 24
            spacing: panel.gap

            Repeater {
                model: 2
                delegate: Column {
                    id: formColumn
                    required property int index

                    Repeater {
                        id: entries
                        model: dialog.columns[formColumn.index]
                        Component.onCompleted: if (formColumn.index === 0) dialog.leftRows = entries
                                               else dialog.rightRows = entries

                        delegate: Item {
                            id: entry

                            required property int index
                            required property int modelData
                            readonly property alias control: ctl
                            readonly property bool lit: dialog.section === "rows" &&
                                                        dialog.column === formColumn.index &&
                                                        dialog.row === index
                            readonly property bool spin: ctl.type === "spincontrolex"
                            readonly property bool radio: ctl.type === "radiobutton"

                            width: panel.columnWidth
                            height: panel.rowHeight
                            opacity: ctl.enabled ? 1 : 0.35

                            ControlState {
                                id: ctl
                                controlId: entry.modelData
                                onEnabledChanged: Qt.callLater(dialog.keepUsable)
                            }

                            Rectangle {
                                anchors.fill: parent
                                color: entry.lit ? Style.accent : "transparent"
                            }
                            Rectangle {
                                y: parent.height - 1
                                width: parent.width
                                height: 1
                                color: "#14ffffff"
                                visible: !entry.lit
                            }

                            Value {
                                x: 24
                                width: parent.width - x - 24 - (entry.radio ? toggle.width + 24 : value.width + 24)
                                text: ctl.label
                                color: Style.text
                            }

                            // a radio button's state
                            Rectangle {
                                id: toggle
                                anchors.right: parent.right
                                anchors.rightMargin: 24
                                anchors.verticalCenter: parent.verticalCenter
                                width: 52
                                height: 26
                                visible: entry.radio
                                color: ctl.selected ? (entry.lit ? Style.text : Style.accent) : "#33ffffff"

                                Rectangle {
                                    x: ctl.selected ? parent.width - width - 4 : 4
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 18
                                    height: 18
                                    color: ctl.selected && entry.lit ? Style.accent : Style.text
                                }
                            }

                            // a spin's or an edit's value, a spin's arrows while it has focus
                            Row {
                                id: value
                                anchors.right: parent.right
                                anchors.rightMargin: 24
                                height: parent.height
                                spacing: 14
                                visible: !entry.radio

                                Value {
                                    visible: entry.spin && entry.lit
                                    text: "‹"
                                    color: Style.text
                                }
                                Value {
                                    width: Math.min(implicitWidth, 300)
                                    text: ctl.label2
                                    font.family: Style.boldFont
                                    color: entry.lit ? Style.text : Style.dimText
                                }
                                Value {
                                    visible: entry.spin && entry.lit
                                    text: "›"
                                    color: Style.text
                                }
                            }
                        }
                    }
                }
            }
        }

        // the dialog's buttons, with Kodi's labels
        Column {
            x: rows.x + panel.formWidth + 32
            y: field.y
            spacing: 16

            Repeater {
                id: buttons
                model: dialog.buttonIds

                delegate: Rectangle {
                    id: action

                    required property int index
                    required property int modelData
                    readonly property alias control: ctl
                    readonly property bool lit: dialog.section === "buttons" && dialog.button === index

                    width: 248
                    height: 70
                    color: lit ? Style.accent : "#1fffffff"

                    ControlState { id: ctl; controlId: action.modelData }

                    Text {
                        anchors.centerIn: parent
                        width: parent.width - 32
                        horizontalAlignment: Text.AlignHCenter
                        text: ctl.label
                        elide: Text.ElideRight
                        font.family: Style.font
                        font.pixelSize: 28
                        color: Style.text
                    }
                }
            }
        }
    }

    property Repeater leftRows
    property Repeater rightRows

    Keys.onPressed: event => {
        if (!open) {
            event.accepted = event.key !== Qt.Key_Back
            return
        }
        switch (event.key) {
        case Qt.Key_Up:
        case Qt.Key_Down:
        case Qt.Key_Left:
        case Qt.Key_Right:
            move(event.key)
            event.accepted = true
            break
        case Qt.Key_Return:
        case Qt.Key_Enter: {
            const control = focusedControl()
            if (control)
                control.act(control.type === "spincontrolex" ? "right" : "select")
            event.accepted = true
            break
        }
        default:
            event.accepted = false
        }
    }
}

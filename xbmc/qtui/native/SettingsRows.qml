/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The rows Kodi's settings dialogs build at run time in a group list: a
// mirror of them, whatever they are. Each row is drawn from its control's
// state and operated through it (ControlState.act), so Kodi changes the
// setting, opens its select, slider or keyboard, and shows or hides the rows
// that depend on it. Kinds this does not know show as a plain row and are
// clicked.
Item {
    id: rows

    // the group list Kodi fills (CGUIDialogSettingsBase's options group)
    property int group: 5
    // the rows' area: they scroll in it
    property real maxHeight: 700
    readonly property real contentHeight: column.height
    // the row with the focus, by control id; 0: none
    property int current: 0
    // the focus is on the rows (not on the dialog's buttons)
    property bool active: true
    readonly property Item currentRow: rowOf(current)
    readonly property int count: repeater.count
    // where the view starts, a row's top: the rows below it that fit whole
    // are shown, never part of one
    property real viewTop: 0
    readonly property real shown: wholeFrom(viewTop)

    width: 1000
    height: Math.min(column.height, maxHeight)
    clip: true

    GroupState {
        id: kodiGroup
        controlId: rows.group
    }

    function rowOf(id) {
        for (let i = 0; i < repeater.count; ++i) {
            const row = repeater.itemAt(i)
            if (row && row.controlId === id)
                return row
        }
        return null
    }
    function usable(row) {
        return row && row.focusable && row.ctl.exists && row.ctl.visible && row.ctl.enabled
    }
    // Kodi's focus, when it has it on a row; else the first usable row
    function follow() {
        for (let i = 0; i < repeater.count; ++i) {
            const row = repeater.itemAt(i)
            if (row && row.ctl.focused && usable(row)) {
                current = row.controlId
                reveal()
                return
            }
        }
        if (!usable(currentRow))
            current = first()
    }
    function first() {
        for (let i = 0; i < repeater.count; ++i)
            if (usable(repeater.itemAt(i)))
                return repeater.itemAt(i).controlId
        return 0
    }
    // The next usable row up or down from the current one; false at the end.
    function step(down) {
        const from = currentRow ? currentRow.index : -1
        for (let i = from + (down ? 1 : -1); i >= 0 && i < repeater.count; i += down ? 1 : -1) {
            const row = repeater.itemAt(i)
            if (usable(row)) {
                current = row.controlId
                // so that Kodi's own focus, and what follows it, are on the row too
                row.ctl.act("noop")
                reveal()
                return true
            }
        }
        return false
    }
    // once the rows are laid out
    function reveal() {
        Qt.callLater(rows.keepVisible)
    }
    function keepVisible() {
        const row = currentRow
        if (!row)
            return
        let to = viewTop
        if (topOf(row) < to) {
            to = topOf(row)
        } else if (row.y + row.height > to + wholeFrom(to)) {
            // the highest row top that keeps the current row whole
            for (let i = 0; i < repeater.count; ++i) {
                const above = repeater.itemAt(i)
                if (above && above.height > 0 && row.y + row.height - above.y <= maxHeight) {
                    to = above.y
                    break
                }
            }
        }
        viewTop = to
    }
    // where the view starts to show a row from above: at its group's heading
    // when it is the first under one, at 0 when it is the first row
    function topOf(row) {
        if (row.controlId === first())
            return 0
        for (let i = row.index - 1; i >= 0; --i) {
            const above = repeater.itemAt(i)
            if (above && above.height > 0)
                return above.kind === "label" ? above.y : row.y
        }
        return row.y
    }
    // the height of the rows wholly in the view when it starts at y; a
    // heading or separator only with the first row under it
    function wholeFrom(y) {
        let bottom = y
        for (let i = 0; i < repeater.count; ++i) {
            const row = repeater.itemAt(i)
            if (!row || row.height === 0 || row.y < y)
                continue
            if (row.y + row.height - y > maxHeight)
                break
            if (row.focusable)
                bottom = row.y + row.height
        }
        return bottom - y
    }
    // Left, Right and Select on the current row: true when taken.
    function key(event) {
        const row = currentRow
        if (!usable(row))
            return false
        switch (event.key) {
        case Qt.Key_Left:
        case Qt.Key_Right:
            if (!row.steps)
                return false
            row.ctl.act(event.key === Qt.Key_Left ? "left" : "right")
            return true
        case Qt.Key_Return:
        case Qt.Key_Enter:
            // a spin steps on, as its right arrow; a slider takes Left and Right
            // until selected again or left
            row.ctl.act(row.kind === "spincontrolex" ? "right" : "select")
            return true
        }
        return false
    }

    // a line in Kodi's log for each kind of control the rows do not know
    property var reported: ({})
    function report(kind) {
        if (reported[kind])
            return
        reported[kind] = true
        console.info("SettingsRows: control kind \"" + kind + "\" shown as a plain row")
    }

    Flickable {
        id: flick
        width: parent.width
        height: rows.shown
        clip: true
        contentHeight: column.height
        contentY: rows.viewTop
        interactive: false
        Behavior on contentY { NumberAnimation { duration: Style.quick; easing.type: Easing.OutCubic } }

        Column {
            id: column
            width: rows.width

            Repeater {
                id: repeater
                model: kodiGroup.children
                onCountChanged: Qt.callLater(rows.follow)

                delegate: Item {
                    id: row

                    required property int index
                    required property var modelData
                    readonly property int controlId: modelData.id
                    readonly property string kind: modelData.type
                    readonly property bool known: ["button", "radiobutton", "spincontrolex", "sliderex", "edit",
                                                   "colorbutton", "togglebutton", "label", "image"].indexOf(kind) >= 0
                    readonly property bool focusable: kind !== "label" && kind !== "image"
                    // Left and Right change it
                    readonly property bool steps: kind === "spincontrolex" || kind === "sliderex" && control.selected
                    readonly property bool lit: rows.current === controlId && rows.active
                    readonly property alias ctl: control

                    ControlState {
                        id: control
                        controlId: row.controlId
                        onFocusedChanged: if (focused) rows.follow()
                        onEnabledChanged: Qt.callLater(rows.follow)
                        onVisibleChanged: Qt.callLater(rows.follow)
                    }
                    Component.onCompleted: if (!known) rows.report(kind)

                    width: column.width
                    visible: control.exists && control.visible
                    height: !visible ? 0 : kind === "image" ? 17 : kind === "label" ? 64 : 72

                    // separator
                    Rectangle {
                        visible: row.kind === "image"
                        x: 28
                        y: 8
                        width: parent.width - 56
                        height: 1
                        color: "#33ffffff"
                    }

                    // a group's heading
                    Text {
                        visible: row.kind === "label"
                        x: 28
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 10
                        width: parent.width - 56
                        text: control.label
                        elide: Text.ElideRight
                        font.family: Style.boldFont
                        font.bold: true
                        font.pixelSize: 20
                        font.letterSpacing: 2
                        font.capitalization: Font.AllUppercase
                        color: Style.dimText
                    }

                    Rectangle {
                        visible: row.focusable
                        anchors.fill: parent
                        color: row.lit ? Style.accent : "transparent"

                        Text {
                            id: name
                            x: 28
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 56 - (value.visible ? Math.min(value.implicitWidth, parent.width * 0.45) + 24 : 0)
                                   - (toggle.visible ? toggle.width + 24 : 0) - (swatch.visible ? swatch.width + 24 : 0)
                            text: Style.plainLabel(control.label)
                            elide: Text.ElideRight
                            font.family: Style.font
                            font.pixelSize: 27
                            color: control.enabled ? Style.text : Style.grey
                        }

                        // the value Kodi shows: a spin's, a slider's, an edit's text, a button's
                        Text {
                            id: value
                            visible: text !== "" && row.kind !== "radiobutton"
                            anchors.right: parent.right
                            anchors.rightMargin: (row.lit && row.steps ? 64 : 28) + (swatch.visible ? swatch.width + 24 : 0)
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.verticalCenterOffset: row.kind === "sliderex" ? -7 : 0
                            width: Math.min(implicitWidth, parent.width * 0.45)
                            horizontalAlignment: Text.AlignRight
                            text: Style.plainLabel(control.label2)
                            elide: Text.ElideRight
                            font.family: Style.font
                            font.pixelSize: 25
                            color: !control.enabled ? Style.grey : row.lit ? Style.text : Style.dimText
                        }

                        // a spin's or slider's arrows, while it has the focus
                        Text {
                            visible: row.lit && row.steps
                            anchors.right: parent.right
                            anchors.rightMargin: 24
                            anchors.verticalCenter: value.verticalCenter
                            text: "\u2039 \u203a"
                            font.family: Style.font
                            font.pixelSize: 30
                            color: Style.text
                        }

                        // a slider's position
                        Rectangle {
                            visible: row.kind === "sliderex"
                            anchors.right: parent.right
                            anchors.rightMargin: 28
                            y: parent.height - 18
                            width: Math.max(value.width, 220)
                            height: 4
                            color: row.lit ? "#4d000000" : "#33ffffff"
                            Rectangle {
                                width: parent.width * Math.max(0, Math.min(control.value, 100)) / 100
                                height: parent.height
                                color: row.lit ? Style.text : Style.accent
                            }
                        }

                        // a colour button's colour
                        Rectangle {
                            id: swatch
                            visible: row.kind === "colorbutton"
                            anchors.right: parent.right
                            anchors.rightMargin: 28
                            anchors.verticalCenter: parent.verticalCenter
                            width: 40
                            height: 40
                            color: control.color
                            border.width: 2
                            border.color: "#808080"
                            opacity: control.enabled ? 1 : 0.4
                        }

                        // on or off
                        Rectangle {
                            id: toggle
                            visible: row.kind === "radiobutton" || row.kind === "togglebutton"
                            anchors.right: parent.right
                            anchors.rightMargin: 28
                            anchors.verticalCenter: parent.verticalCenter
                            width: 56
                            height: 28
                            color: control.selected ? (row.lit ? Style.text : Style.accent) : "transparent"
                            border.width: 2
                            border.color: control.selected ? color : row.lit ? Style.text : Style.dimText
                            opacity: control.enabled ? 1 : 0.4
                            Rectangle {
                                x: control.selected ? parent.width - width - 5 : 5
                                anchors.verticalCenter: parent.verticalCenter
                                width: 18
                                height: 18
                                color: control.selected ? (row.lit ? Style.accent : Style.text)
                                                        : row.lit ? Style.text : Style.dimText
                                Behavior on x { NumberAnimation { duration: Style.quick; easing.type: Easing.OutCubic } }
                            }
                        }
                    }
                }
            }
        }
    }
}

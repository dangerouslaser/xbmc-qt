/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The on-screen keyboard, a sheet at the bottom: the heading (311), the text
// being typed (312, masked by Kodi for hidden input), the keys of the current
// layout (100-172; Kodi hides those it leaves empty), the function row and
// Kodi's buttons (done, cancel, reveal, layout, IP address). Above it, the
// skin's autocompletion (9010) or the Chinese input's code and candidates
// (313, 314). The arrows and Select go to the control Kodi has focused, so
// its navigation and clicks are the skin's; typed characters, Backspace and a
// keyboard's Enter are not taken and reach the dialog. Over the playing
// video the sheet is smaller and nothing is dimmed.
FocusScope {
    id: board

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
    // the IP address button opens it over the keyboard, which the skin hides
    InfoBool {
        id: numeric
        expression: "Window.IsVisible(numericinput)"
    }
    // Decided as it opens, and followed while open, not while kept hidden:
    // a start would lay it out again for the video under it.
    property bool compact: false
    Binding on compact {
        when: board.open
        value: overVideo.value
        restoreMode: Binding.RestoreNone
    }

    readonly property int keyWidth: 100
    readonly property int keyHeight: compact ? 46 : 76
    readonly property int gap: compact ? 6 : 8
    readonly property int columns: 13
    readonly property int margin: 80
    readonly property int gridWidth: columns * keyWidth + (columns - 1) * gap
    readonly property real iconScale: compact ? 0.72 : 1

    ControlState { id: heading; controlId: 311 }
    ControlState {
        id: edit
        controlId: 312
        onFocusedChanged: if (focused) board.current = edit
    }
    ControlState { id: hzCode; controlId: 313 }
    ControlState { id: hzList; controlId: 314 }
    ControlState {
        id: completion
        controlId: 9010
        onFocusedChanged: if (focused) board.current = completion
    }
    WindowItems {
        id: completions
        control: 9010
    }
    ContainerState {
        id: completionList
        controlId: 9010
    }
    ControlState { id: done; controlId: 300 }

    // the control Kodi has focused (the dialog focuses done on opening)
    property var current: done

    readonly property var functionKeys: [
        { id: 304, icon: "icons/keyboard/accents.png", selectedIcon: "icons/keyboard/letters.png", iconWidth: 56 },
        { id: 303, icon: "icons/keyboard/capslock.png", iconWidth: 42, toggle: true },
        { id: 302, icon: "icons/keyboard/shift.png", iconWidth: 36, toggle: true },
        { id: 32, icon: "icons/keyboard/spacebar.png", iconWidth: 328, space: true },
        { id: 305, icon: "icons/keyboard/arrowleft.png", iconWidth: 24 },
        { id: 306, icon: "icons/keyboard/arrowright.png", iconWidth: 24 },
        { id: 8, icon: "icons/keyboard/backspace.png", iconWidth: 51 }
    ]
    readonly property int spaceWidth: gridWidth - (functionKeys.length - 1) * (keyWidth + gap)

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
        target: board
        property: "appear"
        to: 1
        duration: Style.quick
        easing.type: Easing.OutCubic
        onFinished: board.busy = false
    }
    NumberAnimation {
        id: leaving
        target: board
        property: "appear"
        to: 0
        duration: 120
        easing.type: Easing.InCubic
        onFinished: board.busy = false
    }

    component Key: Rectangle {
        id: key

        required property int controlId
        readonly property alias control: ctl
        readonly property bool lit: ctl.focused

        width: board.keyWidth
        height: board.keyHeight
        visible: ctl.visible
        color: lit ? Style.accent : "#1fffffff"

        ControlState {
            id: ctl
            controlId: key.controlId
            onFocusedChanged: if (focused) board.current = ctl
            Component.onCompleted: if (focused) board.current = ctl
        }
    }

    Item {
        anchors.fill: parent
        opacity: numeric.value ? 0 : board.appear
        visible: opacity > 0

        Rectangle {
            anchors.fill: parent
            visible: !board.compact
            color: "#99000000"
        }

        // autocompletion, or the Chinese input's code and its candidates
        Rectangle {
            id: strip
            readonly property bool candidates: hzCode.visible
            readonly property bool shown: candidates || (completion.visible && completions.count > 0)

            x: board.margin - 20
            y: sheet.y - height
            width: board.gridWidth + 40
            height: candidates ? hzText.height + 32 : completionGrid.height + 32
            visible: shown
            color: Style.dialog

            Text {
                id: hzText
                visible: strip.candidates
                x: 20
                y: 16
                width: parent.width - 40
                text: hzCode.label + "    " + hzList.label
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: board.compact ? 26 : 32
                color: Style.text
            }

            Grid {
                id: completionGrid
                visible: !strip.candidates
                x: 20
                y: 16
                columns: 3
                spacing: board.gap

                Repeater {
                    model: completions
                    delegate: Rectangle {
                        id: suggestion
                        required property int index
                        required property string label
                        readonly property bool lit: completion.focused
                                                    && index === completionList.offset * 3 + completionList.cursor

                        width: (board.gridWidth - 2 * board.gap) / 3
                        height: board.compact ? 40 : 56
                        color: lit ? Style.accent : "#1fffffff"

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            x: 20
                            width: parent.width - 40
                            text: suggestion.label
                            elide: Text.ElideRight
                            font.family: Style.font
                            font.pixelSize: board.compact ? 22 : 27
                            color: Style.text
                        }
                    }
                }
            }
        }

        Rectangle {
            id: sheet

            readonly property int pad: board.compact ? 16 : 32
            readonly property int fieldTop: board.compact ? pad : pad + 46 + 12

            y: parent.height - height + Math.round((1 - board.appear) * 40)
            width: parent.width
            height: keys.y + keys.height + (board.compact ? 20 : 36)
            color: Style.dialog

            Text {
                id: title
                x: board.margin
                y: board.compact ? sheet.fieldTop : sheet.pad
                width: board.compact ? Math.min(Math.ceil(titleWidth.advanceWidth), 420) : board.gridWidth
                height: board.compact ? field.height : 46
                visible: text !== ""
                text: heading.visible ? heading.label : ""
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: board.compact ? 26 : 34
                color: Style.text
            }

            TextMetrics {
                id: titleWidth
                font: title.font
                text: title.text
            }

            // the text being typed, with Kodi's cursor; scrolled to keep the
            // cursor in sight
            Rectangle {
                id: field

                readonly property bool empty: edit.label2 === ""
                readonly property real room: width - 56
                readonly property real scroll: edit.cursor >= 0
                                               ? Math.max(0, beforeCursor.advanceWidth - room + 8)
                                               : Math.max(0, typed.implicitWidth - room + 5)

                x: board.compact && title.visible ? title.x + title.width + 28 : board.margin
                y: sheet.fieldTop
                width: 1840 - x
                height: board.compact ? 56 : 84
                color: edit.focused ? Style.accent : "#1fffffff"

                Item {
                    x: 23
                    width: field.room
                    height: parent.height
                    clip: true

                    Text {
                        id: typed
                        x: 5 - field.scroll
                        anchors.verticalCenter: parent.verticalCenter
                        text: field.empty ? edit.hint : edit.label2
                        font.family: Style.font
                        font.pixelSize: board.compact ? 28 : 36
                        color: field.empty ? Style.dimText : Style.text
                    }
                    Rectangle {
                        x: 3 + beforeCursor.advanceWidth - field.scroll
                        anchors.verticalCenter: parent.verticalCenter
                        width: 3
                        height: typed.font.pixelSize * 1.2
                        visible: edit.cursor >= 0 && edit.cursorShown
                        color: Style.text
                    }
                }

                TextMetrics {
                    id: beforeCursor
                    font: typed.font
                    // the cursor counts code points
                    text: Array.from(edit.label2).slice(0, Math.max(edit.cursor, 0)).join("")
                }
            }

            Column {
                id: keys
                x: board.margin
                y: field.y + field.height + (board.compact ? 12 : 24)
                spacing: board.gap

                Repeater {
                    model: 4
                    delegate: Row {
                        id: keyRow
                        required property int index
                        spacing: board.gap

                        Repeater {
                            model: board.columns
                            delegate: Key {
                                id: letter
                                required property int index
                                controlId: 100 + keyRow.index * 20 + index

                                Text {
                                    anchors.centerIn: parent
                                    text: letter.control.label
                                    font.family: Style.font
                                    font.pixelSize: board.compact ? 26 : 34
                                    color: Style.text
                                }
                            }
                        }
                    }
                }

                Row {
                    spacing: board.gap

                    Repeater {
                        model: board.functionKeys
                        delegate: Key {
                            id: functionKey
                            required property var modelData
                            controlId: modelData.id
                            width: modelData.space ? board.spaceWidth : board.keyWidth

                            Image {
                                anchors.centerIn: parent
                                width: Math.round(functionKey.modelData.iconWidth * board.iconScale)
                                height: Math.round(36 * board.iconScale)
                                fillMode: Image.PreserveAspectFit
                                source: Kodi.image(functionKey.control.selected && functionKey.modelData.selectedIcon
                                                   ? functionKey.modelData.selectedIcon : functionKey.modelData.icon)
                            }
                            // caps lock or shift is on
                            Rectangle {
                                anchors.bottom: parent.bottom
                                width: parent.width
                                height: 4
                                visible: functionKey.modelData.toggle === true && functionKey.control.selected
                                color: functionKey.lit ? Style.text : Style.accent
                            }
                        }
                    }
                }
            }

            Column {
                x: board.margin + board.gridWidth + 56
                y: keys.y
                spacing: board.gap

                Repeater {
                    model: [300, 301, 310, 309, 307]
                    delegate: Key {
                        id: button
                        required property int modelData
                        controlId: modelData
                        width: 1840 - board.margin - board.gridWidth - 56
                        visible: control.visible && control.label !== ""

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            x: 24
                            width: parent.width - 48
                            horizontalAlignment: Text.AlignHCenter
                            text: button.control.label
                            elide: Text.ElideRight
                            font.family: Style.font
                            font.pixelSize: board.compact ? 22 : 27
                            color: Style.text
                        }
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
            // Select in the text is the dialog's: it closes with the text
            if (current === edit)
                event.accepted = false
            else
                current.act("select")
            break
        default:
            event.accepted = false
        }
    }
}

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// An add-on's settings, as the settings sections show theirs: the add-on's
// categories (group list 3) on the left, the category's rows (SettingsRows,
// group list 5) beside them, OK, cancel and defaults (28, 29, 30) at the
// right, the focused row's or category's help (6) under the rows and the
// settings level (20) under the categories. Kodi keeps the focus: the keys
// move it with the skin's navigation, and what is lit follows it.
FocusScope {
    id: dialog

    property bool open
    property bool busy
    property bool keepAlive: true

    width: 1920
    height: 1080
    focus: true

    WindowItems {
        id: window
        active: false
    }
    GroupState {
        id: categoryGroup
        controlId: 3
    }
    ControlState { id: heading; controlId: 2 }
    ControlState { id: categoryList; controlId: 3 }
    ControlState { id: help; controlId: 6 }
    ControlState { id: level; controlId: 20 }
    ControlState { id: rowGroup; controlId: 5 }
    ControlState { id: ok; controlId: 28 }
    ControlState { id: cancel; controlId: 29 }
    ControlState { id: defaults; controlId: 30 }
    readonly property var buttons: [ok, cancel, defaults].filter(b => b.exists && b.visible && b.label !== "")
    readonly property var focusedButton: buttons.find(b => b.focused) || null

    // the category Kodi is in
    property var category: null
    readonly property bool hasCategories: categoryList.exists && categoryList.visible
    readonly property string zone: level.focused ? "level" : rowGroup.focused ? "rows"
                                   : focusedButton ? "buttons" : "categories"
    // Kodi's heading is "Settings - <add-on>"
    readonly property string prefix: Kodi.localize(10004) + " - "
    readonly property string addonName: heading.label.startsWith(prefix) ? heading.label.slice(prefix.length) : heading.label

    property real appear: 0
    onOpenChanged: {
        busy = true
        if (open) {
            rows.follow()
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

    Keys.onPressed: event => {
        if (!open) {
            event.accepted = event.key !== Qt.Key_Back
            return
        }
        const dirs = { [Qt.Key_Up]: "up", [Qt.Key_Down]: "down", [Qt.Key_Left]: "left", [Qt.Key_Right]: "right" }
        const dir = dirs[event.key]
        const enter = event.key === Qt.Key_Return || event.key === Qt.Key_Enter
        event.accepted = true
        switch (zone) {
        case "categories":
            if (dir === "right" || enter) {
                if (category && rows.count > 0)
                    category.act("right")
            } else if (dir && category) {
                category.act(dir)
            } else if (!dir) {
                event.accepted = false
            }
            return
        case "level":
            if (enter)
                level.act("select")
            else if (dir && (dir !== "right" || rows.count > 0))
                level.act(dir)
            else if (!dir)
                event.accepted = false
            return
        case "buttons":
            if (enter && focusedButton.enabled)
                window.click(focusedButton.controlId)
            else if (dir)
                focusedButton.act(dir)
            else if (!enter)
                event.accepted = false
            return
        }
        if (dir === "up") {
            rows.step(false)
        } else if (dir === "down") {
            rows.step(true)
        } else if (!rows.key(event)) {
            if ((dir === "left" || dir === "right") && rows.currentRow)
                rows.currentRow.ctl.act(dir)
            else
                event.accepted = false
        }
    }

    Rectangle {
        anchors.fill: parent
        color: "#99000000"
        opacity: dialog.appear
    }

    Rectangle {
        id: card
        x: 80
        y: 60
        width: 1760
        height: 960
        color: Style.dialog
        opacity: dialog.appear
        scale: 0.98 + 0.02 * dialog.appear

        Rectangle {
            id: header
            width: parent.width
            height: 84
            color: "#e6101418"

            Row {
                x: 40
                anchors.verticalCenter: parent.verticalCenter
                spacing: 14
                Text {
                    visible: dialog.addonName !== heading.label
                    text: Kodi.localize(10004)
                    font.family: Style.font
                    font.pixelSize: 34
                    color: Style.dimText
                }
                Text {
                    visible: dialog.addonName !== heading.label
                    text: "/"
                    font.family: Style.font
                    font.pixelSize: 34
                    color: Style.dimText
                }
                Text {
                    width: Math.min(implicitWidth, card.width - 400)
                    text: dialog.addonName
                    elide: Text.ElideRight
                    font.family: Style.font
                    font.pixelSize: 34
                    color: Style.text
                }
            }
        }

        // the categories
        Column {
            id: categories
            x: 32
            y: header.height + 32
            width: 380
            visible: dialog.hasCategories

            Repeater {
                model: categoryGroup.children

                delegate: Rectangle {
                    id: entry

                    required property var modelData
                    readonly property bool current: control.focused
                    readonly property bool lit: current && dialog.zone === "categories"

                    ControlState {
                        id: control
                        controlId: entry.modelData.id
                        onFocusedChanged: if (focused) dialog.category = control
                    }
                    Component.onCompleted: if (control.focused) dialog.category = control

                    visible: control.exists && control.visible
                    width: categories.width
                    height: visible ? 72 : 0
                    color: lit ? Style.accent : current ? "#1fffffff" : "transparent"

                    Rectangle {
                        visible: entry.current && !entry.lit
                        width: 6
                        height: parent.height
                        color: Style.accent
                    }
                    Text {
                        x: 28
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 56
                        text: Style.plainLabel(control.label)
                        elide: Text.ElideRight
                        font.family: Style.font
                        font.pixelSize: 28
                        color: entry.current ? Style.text : Style.dimText
                    }
                }
            }
        }

        // the settings level: Enter steps it on
        Rectangle {
            id: levelButton
            x: categories.x
            y: card.height - 32 - height
            width: categories.width
            height: 72
            visible: level.exists && level.visible
            color: dialog.zone === "level" ? Style.accent : "transparent"
            border.width: dialog.zone === "level" ? 0 : 2
            border.color: "#40ffffff"

            Image {
                id: levelIcon
                x: 28
                anchors.verticalCenter: parent.verticalCenter
                width: 36
                height: 36
                sourceSize: Qt.size(36, 36)
                source: Kodi.image("icons/settings.png")
            }
            Text {
                anchors.left: levelIcon.right
                anchors.leftMargin: 20
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - 28
                text: level.label
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 27
                color: Style.text
            }
        }

        Rectangle {
            id: panel
            x: dialog.hasCategories ? categories.x + categories.width + 24 : 32
            y: header.height + 32
            width: buttonColumn.x - 24 - x
            height: rows.shown
            color: "#1fffffff"

            SettingsRows {
                id: rows
                width: parent.width
                maxHeight: card.height - panel.y - 32 - 130
                active: dialog.zone === "rows"
            }
        }

        // the help: the focused row's, else the category's; beside the level without categories
        Text {
            x: Math.max(panel.x, levelButton.visible ? levelButton.x + levelButton.width + 24 : 0) + 28
            y: card.height - 32 - height
            width: panel.x + panel.width - 28 - x
            height: 104
            verticalAlignment: Text.AlignBottom
            text: help.label
            wrapMode: Text.WordWrap
            maximumLineCount: 3
            elide: Text.ElideRight
            font.family: Style.font
            font.pixelSize: 24
            lineHeight: 1.15
            color: Style.dimText
        }

        Column {
            id: buttonColumn
            x: card.width - 32 - width
            y: header.height + 32
            width: 280
            spacing: 12

            Repeater {
                model: dialog.buttons

                delegate: Rectangle {
                    required property var modelData
                    readonly property bool lit: dialog.zone === "buttons" && modelData.focused

                    width: buttonColumn.width
                    height: 70
                    color: lit ? Style.accent : "#1fffffff"
                    opacity: modelData.enabled ? 1 : 0.4

                    Text {
                        anchors.centerIn: parent
                        width: parent.width - 32
                        horizontalAlignment: Text.AlignHCenter
                        text: modelData.label
                        elide: Text.ElideRight
                        font.family: Style.font
                        font.pixelSize: 27
                        color: Style.text
                    }
                }
            }
        }
    }
}

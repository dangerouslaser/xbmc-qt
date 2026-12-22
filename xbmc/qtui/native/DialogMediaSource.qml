/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// Adding or editing a source. CGUIDialogMediaSource lists its paths in list
// 10 (Select on one types it), browses for the selected one with 11, adds
// and removes paths with 13 and 14, keeps the name in edit 12, and takes OK
// (18) or cancel (19). Browse and remove go by the path Kodi has selected,
// so its selection and focus follow this one's.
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
        id: paths
        control: 10
    }
    ContainerState {
        id: kodiList
        controlId: 10
    }
    ControlState { id: pathList; controlId: 10 }
    ControlState { id: heading; controlId: 2 }
    ControlState { id: browse; controlId: 11 }
    ControlState { id: add; controlId: 13 }
    ControlState { id: remove; controlId: 14 }
    ControlState { id: name; controlId: 12 }
    ControlState { id: ok; controlId: 18 }
    ControlState { id: cancel; controlId: 19 }
    readonly property var side: [browse, add, remove]
    readonly property var footer: [ok, cancel]
    // Kodi moves the focus to add when remove leaves one path
    readonly property int kodiSide: side.findIndex(b => b.focused)
    onKodiSideChanged: if (zone === "side" && kodiSide >= 0) sideAt = kodiSide

    // "paths", "side", "name" or "footer"
    property string zone: "paths"
    property int row: 0
    property int sideAt: 0
    property int footerAt: 0

    // the path Kodi has selected
    function selected() {
        row = Math.min(Math.max(kodiList.offset + kodiList.cursor, 0), Math.max(paths.count - 1, 0))
    }
    function place() {
        zone = "paths"
        selected()
        sideAt = 0
        footerAt = 0
    }
    // the next enabled one of \p buttons from \p from, \p by 1 or -1; \p from if none
    function step(buttons, from, by) {
        for (let at = from + by; at >= 0 && at < buttons.length; at += by) {
            if (buttons[at].enabled)
                return at
        }
        return from
    }
    function firstEnabled(buttons) {
        const at = buttons.findIndex(b => b.enabled)
        return at >= 0 ? at : 0
    }
    // Kodi's focus follows the lit control, and its selection the lit path
    function follow() {
        if (zone === "paths" && row < paths.count) {
            pathList.act("noop")
            paths.act(row, "noop")
        } else if (zone === "side") {
            side[sideAt].act("noop")
        } else if (zone === "name") {
            name.act("noop")
        } else if (zone === "footer") {
            footer[footerAt].act("noop")
        }
    }
    // Kodi selects the path it adds, and keeps its selection as it lists them again
    Connections {
        target: paths
        function onModelReset() { dialog.selected() }
        function onRowsInserted() { dialog.selected() }
        function onRowsRemoved() { dialog.selected() }
    }
    Connections {
        target: kodiList
        function onCursorChanged() { dialog.selected() }
        function onOffsetChanged() { dialog.selected() }
    }

    property real appear: 0

    Component.onCompleted: place()
    onOpenChanged: {
        busy = true
        if (open) {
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
        width: 1240
        height: buttons.y + buttons.height + 36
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
                x: 36
                width: parent.width - 72
                text: heading.label
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 34
                color: Style.text
            }
        }

        Text {
            id: pathsLabel
            x: 36
            y: header.height + 24
            width: parent.width - 72
            text: Kodi.localize(1021)
            wrapMode: Text.WordWrap
            font.family: Style.font
            font.pixelSize: 24
            color: Style.dimText
        }

        ListView {
            id: list
            x: 28
            y: pathsLabel.y + pathsLabel.height + 16
            width: 860
            height: 70 * 4
            clip: true
            interactive: false
            keyNavigationEnabled: false
            highlightFollowsCurrentItem: false
            model: paths
            currentIndex: dialog.row
            onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)

            delegate: Rectangle {
                id: entry

                required property int index
                required property string label

                // lit, or the path the side's buttons act on
                readonly property bool lit: dialog.zone === "paths" && index === dialog.row
                readonly property bool chosen: dialog.zone === "side" && index === dialog.row

                width: list.width
                height: 70
                color: lit ? Style.accent : chosen ? "#33ffffff" : index % 2 ? "transparent" : "#0dffffff"

                Text {
                    x: 20
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 40
                    text: entry.label
                    elide: Text.ElideMiddle
                    font.family: Style.font
                    font.pixelSize: 28
                    color: entry.lit || entry.chosen ? Style.text : Style.dimText
                }
            }
        }

        Column {
            x: list.x + list.width + 24
            y: list.y
            width: panel.width - x - 28
            spacing: 8

            Repeater {
                model: dialog.side

                delegate: Rectangle {
                    required property int index
                    required property var modelData

                    readonly property bool lit: dialog.zone === "side" && index === dialog.sideAt

                    width: parent.width
                    height: 70
                    color: lit ? Style.accent : "#1fffffff"
                    opacity: modelData.enabled ? 1 : 0.4

                    Text {
                        anchors.centerIn: parent
                        width: parent.width - 32
                        horizontalAlignment: Text.AlignHCenter
                        text: parent.modelData.label
                        elide: Text.ElideRight
                        font.family: Style.font
                        font.pixelSize: 26
                        color: Style.text
                    }
                }
            }
        }

        Text {
            id: nameLabel
            x: 36
            y: list.y + list.height + 32
            width: parent.width - 72
            text: Kodi.localize(1022)
            wrapMode: Text.WordWrap
            font.family: Style.font
            font.pixelSize: 24
            color: Style.dimText
        }

        Rectangle {
            id: nameField
            x: 28
            y: nameLabel.y + nameLabel.height + 16
            width: parent.width - 56
            height: 76
            color: dialog.zone === "name" ? Style.accent : "#1fffffff"

            Text {
                x: 24
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 48
                text: name.label2
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 30
                color: Style.text
            }
        }

        Row {
            id: buttons
            anchors.horizontalCenter: parent.horizontalCenter
            y: nameField.y + nameField.height + 36
            spacing: 16

            Repeater {
                model: dialog.footer

                delegate: Rectangle {
                    required property int index
                    required property var modelData

                    readonly property bool lit: dialog.zone === "footer" && index === dialog.footerAt

                    width: 300
                    height: 70
                    color: lit ? Style.accent : "#1fffffff"
                    opacity: modelData.enabled ? 1 : 0.4

                    Text {
                        anchors.centerIn: parent
                        text: parent.modelData.label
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
        event.accepted = true
        switch (event.key) {
        case Qt.Key_Up:
            if (zone === "paths" && row > 0)
                row--
            else if (zone === "side")
                sideAt = step(side, sideAt, -1)
            else if (zone === "name")
                zone = "paths"
            else if (zone === "footer")
                zone = "name"
            follow()
            break
        case Qt.Key_Down:
            if (zone === "paths" && row < paths.count - 1)
                row++
            else if (zone === "side" && step(side, sideAt, 1) !== sideAt)
                sideAt = step(side, sideAt, 1)
            else if (zone === "paths" || zone === "side")
                zone = "name"
            else if (zone === "name") {
                zone = "footer"
                footerAt = firstEnabled(footer)
            }
            follow()
            break
        case Qt.Key_Left:
        case Qt.Key_Right:
            if (zone === "paths") {
                zone = "side"
                sideAt = firstEnabled(side)
            } else if (zone === "side") {
                zone = "paths"
            } else if (zone === "footer") {
                footerAt = step(footer, footerAt, event.key === Qt.Key_Right ? 1 : -1)
            }
            follow()
            break
        case Qt.Key_Return:
        case Qt.Key_Enter:
            if (zone === "paths" && row < paths.count)
                paths.act(row, "select")
            else if (zone === "side" && side[sideAt].enabled)
                side[sideAt].act("select")
            else if (zone === "name")
                name.act("select")
            else if (zone === "footer" && footer[footerAt].enabled)
                footer[footerAt].act("select")
            break
        default:
            event.accepted = false
        }
    }
}

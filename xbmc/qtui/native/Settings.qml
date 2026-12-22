/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The settings menu: the skin's three panels of tiles, the tools (9000),
// the home theater pages when set up (9002) and the settings sections
// (9001), four to a row. Kodi keeps the focus: the arrows go to the
// focused panel, which moves within itself or on to the next panel by the
// skin's own navigation, and the lit tile follows Kodi's.
FocusScope {
    id: win

    property bool open

    width: 1920
    height: 1080
    focus: true

    readonly property int columns: 4
    readonly property var panels: [tools, homeTheater, sections]
    readonly property var focusedPanel: panels.find(p => p.container.focused) || null

    Keys.onPressed: event => {
        if (!open) {
            event.accepted = event.key !== Qt.Key_Back
            return
        }
        const panel = focusedPanel
        event.accepted = true
        switch (event.key) {
        case Qt.Key_Up: if (panel) panel.control.act("up"); break
        case Qt.Key_Down: if (panel) panel.control.act("down"); break
        case Qt.Key_Left: if (panel) panel.control.act("left"); break
        case Qt.Key_Right: if (panel) panel.control.act("right"); break
        case Qt.Key_Return: case Qt.Key_Enter:
            if (panel && panel.current >= 0)
                panel.items.act(panel.current, "select")
            break
        default: event.accepted = false
        }
    }

    TvBackdrop {
        anchors.fill: parent
    }

    Text {
        x: 80
        y: 22
        text: Kodi.localize(5)
        font.family: Style.font
        font.pixelSize: 40
        color: Style.text
    }
    Text {
        anchors.right: parent.right
        anchors.rightMargin: 80
        y: 6
        text: visible ? Style.clockOf(Kodi.clock.now.getTime()) : ""
        font.family: Style.thinFont
        font.pixelSize: 64
        color: Style.text
    }

    component Panel: Grid {
        id: grid

        property int controlId
        readonly property alias items: model
        readonly property alias container: containerState
        readonly property alias control: controlState
        readonly property int current: containerState.focused
                                       ? containerState.offset * win.columns + containerState.cursor : -1

        WindowItems {
            id: model
            control: grid.controlId
        }
        ContainerState {
            id: containerState
            controlId: grid.controlId
        }
        ControlState {
            id: controlState
            controlId: grid.controlId
        }

        visible: controlState.visible && model.count > 0
        columns: win.columns
        spacing: 24

        Repeater {
            model: model

            delegate: Rectangle {
                id: tile

                required property int index
                required property string label
                required property var art
                readonly property bool lit: index === grid.current

                width: 300
                height: 190
                color: lit ? Style.accent : Style.card

                Image {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 26
                    width: 150
                    height: 100
                    sourceSize: Qt.size(150, 100)
                    fillMode: Image.PreserveAspectFit
                    source: Kodi.image(tile.art.icon || "")
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 136
                    width: parent.width - 24
                    horizontalAlignment: Text.AlignHCenter
                    text: tile.label
                    elide: Text.ElideRight
                    font.family: Style.font
                    font.pixelSize: 26
                    color: Style.text
                }
            }
        }
    }

    Column {
        x: (win.width - (300 * win.columns + 24 * (win.columns - 1))) / 2
        y: 150
        spacing: 56

        Panel { id: tools; controlId: 9000 }
        Panel { id: homeTheater; controlId: 9002 }
        Panel { id: sections; controlId: 9001 }
    }
}

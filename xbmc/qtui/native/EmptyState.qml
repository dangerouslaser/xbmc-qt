/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// What a section shows without content: a message and what to do about it.
FocusScope {
    id: empty

    // { text: string id, label: info label, buttons: [[string id, built-in], ...] }
    property var spec
    property real enter: 1

    readonly property bool focusable: buttons.count > 0

    InfoLabel {
        id: label
        text: empty.spec && empty.spec.label ? empty.spec.label : ""
    }

    Column {
        y: 120
        width: Math.min(1000, empty.width - 120)
        spacing: 44
        opacity: empty.enter
        transform: Translate { x: (1 - empty.enter) * 60 }

        Text {
            width: parent.width
            text: empty.spec ? (empty.spec.text ? Kodi.localize(empty.spec.text) : label.value) : ""
            font.family: Style.font
            font.pixelSize: 33
            lineHeight: 1.2
            color: Style.text
            wrapMode: Text.WordWrap
        }

        Row {
            spacing: 24

            Repeater {
                id: buttons
                model: empty.spec ? empty.spec.buttons : []

                delegate: FocusScope {
                    id: button

                    required property var modelData
                    required property int index

                    width: Math.max(300, caption.implicitWidth + 80)
                    height: 96
                    focus: index === 0

                    Artwork {
                        anchors.fill: parent
                        fill: button.activeFocus ? Style.accent : "#26ffffff"
                        shadow: button.activeFocus ? Style.focusShadow : Style.shadow
                        Behavior on fill { ColorAnimation { duration: Style.quick } }
                    }
                    Text {
                        id: caption
                        anchors.centerIn: parent
                        text: Kodi.localize(button.modelData[0])
                        font.family: Style.font
                        font.pixelSize: 28
                        color: Style.text
                    }

                    scale: activeFocus ? 1.05 : 1
                    Behavior on scale { SpringAnimation { spring: 4.5; damping: 0.32; epsilon: 0.002 } }

                    Keys.onReturnPressed: Kodi.execute(modelData[1])
                    Keys.onEnterPressed: Kodi.execute(modelData[1])
                    Keys.onLeftPressed: event => {
                        if (index > 0)
                            buttons.itemAt(index - 1).forceActiveFocus()
                        else
                            event.accepted = false
                    }
                    Keys.onRightPressed: event => {
                        if (index < buttons.count - 1)
                            buttons.itemAt(index + 1).forceActiveFocus()
                        else
                            event.accepted = false
                    }
                }
            }
        }
    }
}

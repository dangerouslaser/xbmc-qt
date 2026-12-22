/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// Exercises the Kodi QML types with the fixture next to this file.
Item {
    id: root
    property bool open: false
    property int skinWidth: 1920
    property int skinHeight: 1080

    opacity: open ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 200 } }

    Rectangle { anchors.fill: parent; color: Kodi.color("dialog_tint") }

    Texture {
        x: 100; y: 100; width: 800; height: 400
        source: "dialogs/dialog-bg.png"
        borderLeft: 21; borderTop: 21; borderRight: 21; borderBottom: 21
        diffuse: Kodi.color("button_focus")
    }

    InfoLabel { id: greeting; text: "$VAR[Greeting] - $LOCALIZE[31000]" }
    Text {
        x: 140; y: 140
        text: greeting.value
        color: "white"
        font.family: Kodi.fontFamily("NotoSans-Regular.ttf")
        font.pixelSize: 48
    }

    ControlState { id: c9000; controlId: 9000 }
    InfoBool { id: video; expression: "Player.HasVideo | !Window.IsVisible(home)" }
    Text {
        x: 140; y: 220
        text: "9000 focused: " + c9000.focused + ", label " + c9000.label + ", video: " + video.value
        color: "#c0ffffff"
        font.family: Kodi.fontFamily("NotoSans-Regular.ttf")
        font.pixelSize: 32
    }

    ContainerState { id: list; controlId: 300 }
    Row {
        x: 100; y: 600; spacing: 40
        Repeater {
            model: list.itemCount
            Item {
                id: cell
                required property int index
                width: 300; height: 300
                InfoLabel { id: label; text: "$INFO[ListItem.Label]"; containerId: 300; itemIndex: cell.index }
                InfoLabel { id: icon; text: "$INFO[ListItem.Icon]"; containerId: 300; itemIndex: cell.index }
                InfoBool { id: playing; expression: "ListItem.IsPlaying"; containerId: 300; itemIndex: cell.index }
                Texture {
                    anchors.fill: parent
                    source: "colors/white.png"
                    diffuse: cell.index === list.cursor ? Kodi.color("button_focus") : "#40ffffff"
                }
                Texture {
                    x: 50; y: 30; width: 200; height: 200
                    source: icon.value
                    aspect: Texture.Keep
                    diffuse: playing.value ? "#ffff8000" : "white"
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter; y: 240
                    text: label.value; color: "white"; font.pixelSize: 36
                    font.family: Kodi.fontFamily("NotoSans-Regular.ttf")
                }
            }
        }
    }
}

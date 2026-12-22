/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// A player button with one of the skin's OSD icons
// (media/osd/fullscreen/buttons): focused, the accent frame and a slight
// growth, as cards have.
Item {
    id: button

    property string icon
    property string label
    property bool lit: activeFocus
    // On (subtitles shown, recording): the accent dot under it.
    property bool on: false
    property bool enabled: true

    signal clicked()

    width: 84
    height: 84
    opacity: enabled ? 1 : 0.35
    scale: lit ? 1.06 : 1
    Behavior on scale { NumberAnimation { duration: Style.quick; easing.type: Easing.OutCubic } }

    Keys.onReturnPressed: if (enabled) clicked()
    Keys.onEnterPressed: if (enabled) clicked()

    Rectangle {
        anchors.fill: parent
        color: button.lit ? "#33ffffff" : "#14ffffff"
        border.color: Style.accent
        border.width: button.lit ? 4 : 0
    }

    Image {
        anchors.centerIn: parent
        width: 56
        height: 56
        sourceSize: Qt.size(56, 56)
        visible: button.icon !== "audio"
        source: button.visible && visible && button.icon
                ? Kodi.image("osd/fullscreen/buttons/" + button.icon + ".png") : ""
        fillMode: Image.PreserveAspectFit
        smooth: true
    }
    // The skin has no audio icon among these: a speaker, drawn in their style.
    Loader {
        anchors.centerIn: parent
        active: button.icon === "audio"
        sourceComponent: SpeakerIcon { size: 56 }
    }

    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 8
        width: 18
        height: 4
        color: Style.accent
        visible: button.on
    }
}

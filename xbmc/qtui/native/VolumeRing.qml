/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// A volume shown for a moment at the top in the middle, where the skin
// shows it: a ring of the level on a small square card with the number in
// it, or a crossed speaker when muted. open brings it in and takes it away;
// busy holds Kodi's close until it has gone. Kodi keeps it up for as long
// as it is muted or at no volume: then, after a moment, the ring gives way
// to a small mark in the top right corner, beside where windows have their
// clock, which covers none of a window's own content.
Item {
    id: ring

    property bool open
    property bool busy
    // 0..1
    property real level
    property string number
    property bool muted

    width: 1920
    height: 1080

    readonly property bool silent: muted || level <= 0
    property bool settled: false
    Timer {
        id: settling
        interval: 1500
        onTriggered: ring.settled = ring.silent
    }
    function wake() {
        settled = false
        settling.restart()
    }
    onMutedChanged: wake()
    onLevelChanged: wake()
    onNumberChanged: wake()
    property real rest: settled ? 1 : 0
    Behavior on rest {
        NumberAnimation { duration: Style.move; easing.type: Easing.InOutCubic }
    }

    property real appear: 0
    onOpenChanged: {
        busy = true
        if (open) {
            wake()
            leaving.stop()
            arrival.restart()
        } else {
            arrival.stop()
            leaving.restart()
        }
    }
    NumberAnimation {
        id: arrival
        target: ring
        property: "appear"
        to: 1
        duration: Style.quick
        easing.type: Easing.OutCubic
        onFinished: ring.busy = false
    }
    NumberAnimation {
        id: leaving
        target: ring
        property: "appear"
        to: 0
        duration: Style.move
        easing.type: Easing.InCubic
        onFinished: ring.busy = false
    }

    Rectangle {
        x: (ring.width - width) / 2
        y: 24 - 16 * (1 - ring.appear)
        width: 128
        height: 128
        visible: ring.appear > 0 && ring.rest < 1
        opacity: ring.appear * (1 - ring.rest)
        color: Style.dialog

        ProgressRing {
            anchors.centerIn: parent
            size: 96
            thickness: 8
            value: ring.level
            opacity: ring.muted ? 0.3 : 1
            Behavior on value {
                NumberAnimation { duration: Style.quick; easing.type: Easing.OutCubic }
            }
        }
        Text {
            anchors.centerIn: parent
            width: 68
            visible: !ring.muted
            text: ring.number
            horizontalAlignment: Text.AlignHCenter
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: 18
            font.family: Style.boldFont
            font.pixelSize: 28
            color: Style.text
        }
        SpeakerIcon {
            anchors.centerIn: parent
            size: 56
            visible: ring.muted

            Rectangle {
                anchors.centerIn: parent
                width: 4
                height: 52
                rotation: -45
                color: Style.text
            }
        }
    }

    Rectangle {
        x: ring.width - 12 - width
        y: 26
        width: 40
        height: 40
        visible: ring.appear > 0 && ring.rest > 0
        opacity: ring.appear * ring.rest
        color: Style.dialog

        SpeakerIcon {
            anchors.centerIn: parent
            size: 30

            Rectangle {
                anchors.centerIn: parent
                width: 2.5
                height: 28
                rotation: -45
                color: Style.text
            }
        }
    }
}

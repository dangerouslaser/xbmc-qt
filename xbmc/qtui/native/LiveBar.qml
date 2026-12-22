/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// Live TV's bar, in the seek bar's look: the programme from its start to
// its end, played up to the picture (from where the buffer begins, if it
// began later); while timeshifting the buffer is a
// lighter span up to the live edge, which a tick marks, and a mark at the
// left says the buffer goes back before the programme began. Times are on
// the wall clock (epoch ms). Without a programme the bar is the buffer.
Item {
    id: bar

    property real start
    property real end
    property real bufferFrom
    property real edge
    property real picture
    // Where a seek will land, or -1.
    property real target: -1
    property bool lit: false

    readonly property real from: end > start ? start : bufferFrom
    readonly property real to: end > start ? end : edge
    readonly property bool behind: edge - picture >= 10000

    function xOf(t) {
        const f = to > from ? Math.min(Math.max((t - from) / (to - from), 0), 1) : 1
        return Math.round(f * width * 2) / 2
    }

    height: 48

    Item {
        id: track
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width
        height: 8

        Rectangle {
            anchors.fill: parent
            color: "#33ffffff"
        }
        Rectangle {
            x: bar.xOf(bar.bufferFrom)
            width: bar.xOf(bar.edge) - x
            height: parent.height
            color: "#4dffffff"
        }
        Rectangle {
            x: bar.bufferFrom < bar.picture ? bar.xOf(bar.bufferFrom) : 0
            width: bar.xOf(bar.picture) - x
            height: parent.height
            color: Style.accent
        }
    }
    Text {
        visible: bar.bufferFrom < bar.from - 1000
        x: -width - 10
        anchors.verticalCenter: track.verticalCenter
        text: "\u2039"
        font.pixelSize: 34
        color: Style.dimText
    }
    // The live edge, while behind it.
    Rectangle {
        visible: bar.behind
        x: bar.xOf(bar.edge) - 1
        anchors.verticalCenter: parent.verticalCenter
        width: 2
        height: 22
        color: Style.dimText
    }
    // The playhead.
    Rectangle {
        x: bar.xOf(bar.picture) - width / 2
        anchors.verticalCenter: parent.verticalCenter
        width: bar.lit ? 6 : 4
        height: bar.lit ? 36 : 22
        color: Style.text
        antialiasing: true
    }
    // Where the seek lands: its time of day and how far behind live.
    Item {
        id: ghost
        visible: bar.target >= 0
        x: bar.xOf(bar.target)
        height: parent.height
        Rectangle {
            x: -width / 2
            anchors.verticalCenter: parent.verticalCenter
            width: 6
            height: 36
            color: Style.accent
            antialiasing: true
        }
        Rectangle {
            x: Math.min(Math.max(-width / 2, -ghost.x), bar.width - ghost.x - width)
            y: -height - 4
            width: line.width + 40
            height: 56
            color: Style.dialog
            border.color: Style.accent
            border.width: 2
            Row {
                id: line
                x: 20
                anchors.verticalCenter: parent.verticalCenter
                spacing: 16
                Text {
                    id: timeText
                    text: Style.clockOf(bar.target)
                    font.family: Style.boldFont
                    font.bold: true
                    font.pixelSize: 30
                    color: Style.text
                }
                Text {
                    anchors.baseline: timeText.baseline
                    text: bar.edge - bar.target < 10000 ? Kodi.localize(31081)
                                                         : "\u2212" + (bar.edge - bar.target < 60000 ? Style.playTime(bar.edge - bar.target, 0)
                                                                         : Style.minutes(bar.edge - bar.target))
                    font.family: Style.font
                    font.pixelSize: 24
                    color: Style.dimText
                }
            }
        }
    }
}

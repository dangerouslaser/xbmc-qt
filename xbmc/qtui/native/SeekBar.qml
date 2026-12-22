/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick

// The player's progress bar: what has played, what is buffered, the
// chapters, and while seeking the time it will land on, with how far that
// is and the chapter there. Times are in ms; the owner passes them only
// while it is shown, so a hidden bar follows nothing.
Item {
    id: bar

    property real position
    property real duration
    property real cached
    // Kodi.player.chapters: [{ name, start, end }].
    property var chapters: []
    // Where a seek will land, or -1.
    property real target: -1
    // The callout names the chapter the seek lands in.
    property bool namesChapter: true
    // Focused for scrubbing: a taller playhead.
    property bool lit: false

    readonly property real trackHeight: 8
    readonly property int targetChapter: chapterAt(target)

    function fraction(ms) {
        return duration > 0 ? Math.min(Math.max(ms / duration, 0), 1) : 0
    }
    // Snapped to half a pixel (a device pixel at 4K), so that the scene
    // changes only when the drawing would.
    function xOf(ms) {
        return Math.round(fraction(ms) * width * 2) / 2
    }
    function chapterAt(ms) {
        let found = -1
        for (let i = 0; i < chapters.length && chapters[i].start <= ms; ++i)
            found = i
        return found
    }

    height: 48

    Item {
        id: track
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width
        height: bar.trackHeight

        Rectangle {
            anchors.fill: parent
            color: "#33ffffff"
        }
        Rectangle {
            width: bar.xOf(bar.cached)
            height: parent.height
            color: "#4dffffff"
        }
        Rectangle {
            width: bar.xOf(bar.position)
            height: parent.height
            color: Style.accent
        }
        // Chapter starts: a cut through the track.
        Repeater {
            model: bar.duration > 0 ? bar.chapters : []

            Rectangle {
                required property var modelData
                visible: modelData.start > 0
                x: Math.round(bar.fraction(modelData.start) * bar.width) - 1.5
                width: 3
                height: track.height
                color: "#e6101418"
            }
        }
    }

    // The playhead.
    Rectangle {
        x: bar.xOf(bar.position) - width / 2
        anchors.verticalCenter: parent.verticalCenter
        width: bar.lit ? 6 : 4
        height: bar.lit ? 36 : 22
        color: Style.text
        antialiasing: true
    }

    // Where the seek lands, and what is there.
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

        // One line: the time, how far, and the chapter there.
        Rectangle {
            id: callout
            readonly property string chapter: bar.namesChapter && bar.targetChapter >= 0
                                              ? bar.chapters[bar.targetChapter].name : ""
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
                    text: Style.playTime(bar.target, bar.duration)
                    font.family: Style.boldFont
                    font.bold: true
                    font.pixelSize: 30
                    color: Style.text
                }
                Text {
                    anchors.baseline: timeText.baseline
                    text: (bar.target >= bar.position ? "+" : "\u2212")
                          + Style.playTime(Math.abs(bar.target - bar.position), 0)
                    font.family: Style.font
                    font.pixelSize: 24
                    color: Style.dimText
                }
                Text {
                    anchors.baseline: timeText.baseline
                    visible: callout.chapter !== ""
                    width: Math.min(implicitWidth, 480)
                    text: callout.chapter
                    elide: Text.ElideRight
                    font.family: Style.font
                    font.pixelSize: 24
                    color: Style.accent
                }
            }
        }
    }
}

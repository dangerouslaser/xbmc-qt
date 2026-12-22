/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// One channel's guide over live TV (CGUIDialogPVRChannelGuide): its
// programmes in a panel at the left, the picture going on beside it, and
// the selected one's image and plot under them. Kodi's dialog keeps the
// list (11): the moving keys move it, and every other key is left to the
// dialog, which opens the programme's information on Select and its menu
// on Menu.
Item {
    id: dialog

    property bool open
    property bool busy

    width: 1920
    height: 1080
    focus: true

    Keys.onPressed: event => { event.accepted = open && list.move(event.key) }

    WindowItems {
        id: programmes
        control: 11
    }
    ContainerState {
        id: fixedList
        controlId: 11
    }

    readonly property int count: programmes.count
    // The time as it is made and while shown; hidden, it does not follow the clock.
    property real now
    Binding on now { when: dialog.visible; value: dialog.visible ? Kodi.clock.now.getTime() : dialog.now; restoreMode: Binding.RestoreNone }
    Component.onCompleted: now = Kodi.clock.now.getTime()
    readonly property var item: list.currentItem

    function info(row, label) {
        return programmes.infoRevision >= 0 ? programmes.infoLater(row, label) : ""
    }
    // "Today", "Tomorrow", "Yesterday" or the date
    function dayOf(ms) {
        const day = new Date(ms), today = new Date(now)
        day.setHours(0, 0, 0, 0)
        today.setHours(0, 0, 0, 0)
        const n = Math.round((day - today) / 86400000)
        if (n === 0) return Kodi.localize(33006)
        if (n === 1) return Kodi.localize(33007)
        if (n === -1) return Kodi.localize(35346)
        return Style.dateOf(ms, false)
    }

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
        target: dialog
        property: "appear"
        to: 1
        duration: Style.move
        easing.type: Easing.OutCubic
        onFinished: dialog.busy = false
    }
    NumberAnimation {
        id: leaving
        target: dialog
        property: "appear"
        to: 0
        duration: Style.quick
        easing.type: Easing.InCubic
        onFinished: dialog.busy = false
    }

    TvOsdPanel {
        id: panel
        appear: dialog.appear
        // the channel alone: Kodi's header adds the date, which the line under it has
        heading: dialog.item && dialog.item.channelName ? dialog.item.channelName : Kodi.localize(19069)
        subheading: dialog.item ? dialog.dayOf(dialog.item.start) : ""

        FixedListMirror {
            id: list
            x: 40
            y: 150
            width: 720
            height: 6 * stride - spacing
            model: programmes
            kodiList: fixedList
            shown: dialog.open

            delegate: Item {
                id: programme
                required property int index
                required property string label
                required property string episodeName
                required property string channelName
                required property real startTime
                required property real endTime
                required property string timerState
                required property bool isNew
                required property var art

                readonly property real start: startTime
                readonly property bool lit: ListView.isCurrentItem
                readonly property bool airing: startTime <= dialog.now && dialog.now < endTime
                readonly property bool past: endTime <= dialog.now
                readonly property string image: art.thumb || ""

                width: list.width
                height: 88

                Rectangle {
                    anchors.fill: parent
                    color: programme.lit ? Style.accent : "#b0182226"
                }
                Text {
                    x: 24
                    y: 14
                    width: 140
                    text: Style.clockOf(programme.startTime)
                    font.family: Style.boldFont
                    font.bold: true
                    font.pixelSize: 24
                    color: programme.lit ? Style.text : programme.airing ? Style.accent : Style.dimText
                }
                Text {
                    x: 24
                    y: 50
                    visible: programme.airing
                    text: Kodi.localize(19030)
                    font.family: Style.boldFont
                    font.bold: true
                    font.pixelSize: 15
                    font.letterSpacing: 1.5
                    font.capitalization: Font.AllUppercase
                    color: programme.lit ? Style.text : Style.accent
                }
                Text {
                    x: 170
                    y: 12
                    width: marks.x - x - 12
                    text: programme.label
                    font.family: Style.font
                    font.pixelSize: 28
                    elide: Text.ElideRight
                    color: programme.past && !programme.lit ? Style.dimText : Style.text
                }
                Text {
                    x: 170
                    y: 50
                    width: parent.width - x - 20
                    text: programme.episodeName
                    font.family: Style.font
                    font.pixelSize: 22
                    elide: Text.ElideRight
                    color: programme.lit ? Style.text : "#c8f0f0f0"
                }
                // a timer or a recording, and what is new
                Row {
                    id: marks
                    anchors.right: parent.right
                    anchors.rightMargin: 20
                    y: 18
                    spacing: 10
                    Text {
                        visible: programme.isNew
                        text: Kodi.localize(842)
                        font.family: Style.boldFont
                        font.bold: true
                        font.pixelSize: 15
                        font.letterSpacing: 1.5
                        font.capitalization: Font.AllUppercase
                        color: programme.lit ? Style.text : Style.accent
                    }
                    Text {
                        visible: programme.timerState !== ""
                        text: programme.timerState === "recording" ? "REC" : "TIMER"
                        font.family: Style.boldFont
                        font.bold: true
                        font.pixelSize: 15
                        font.letterSpacing: 1.5
                        color: programme.lit ? Style.text
                                             : programme.timerState === "recording" || programme.timerState === "conflict"
                                               ? "#ff4040" : Style.dimText
                    }
                }
                // how far the one on now is
                Rectangle {
                    visible: programme.airing
                    x: 170
                    y: parent.height - 5
                    width: parent.width - x - 20
                    height: 3
                    color: programme.lit ? "#50ffffff" : "#26ffffff"
                    Rectangle {
                        width: parent.width * Math.min(Math.max((dialog.now - programme.startTime)
                                                                / Math.max(programme.endTime - programme.startTime, 1), 0), 1)
                        height: parent.height
                        color: programme.lit ? Style.text : Style.accent
                    }
                }
            }
        }

        // The selected programme: its image, its times and its plot.
        Item {
            x: 40
            y: list.y + list.height + 32
            width: list.width
            height: 1080 - 48 - y
            visible: dialog.item !== null

            Image {
                id: still
                width: 256
                height: 144
                visible: status === Image.Ready
                fillMode: Image.PreserveAspectCrop
                sourceSize: Qt.size(width, height)
                source: dialog.item && dialog.item.image ? Kodi.image(dialog.item.image) : ""
            }
            Column {
                x: still.visible ? still.width + 28 : 0
                width: parent.width - x
                spacing: 8
                Text {
                    text: dialog.item ? Style.clockOf(dialog.item.startTime) + " \u2013 " + Style.clockOf(dialog.item.endTime)
                                        + "   " + Math.round((dialog.item.endTime - dialog.item.startTime) / 60000) + " min" : ""
                    font.family: Style.font
                    font.pixelSize: 22
                    color: Style.dimText
                }
                Text {
                    width: parent.width
                    text: dialog.item ? dialog.info(dialog.item.index, "ListItem.Plot") : ""
                    font.family: Style.font
                    font.pixelSize: 23
                    lineHeight: 1.15
                    wrapMode: Text.WordWrap
                    maximumLineCount: 6
                    elide: Text.ElideRight
                    color: "#d8f0f0f0"
                }
            }
        }
    }
}

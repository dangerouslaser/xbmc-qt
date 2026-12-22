/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The channels over live TV (CGUIDialogPVRChannelsOSD): the playing
// group's channels in a panel at the left, the picture going on beside it.
// Kodi's dialog keeps the list (11): the moving keys and typed letters move
// it, and every other key is left to the dialog, which switches channel on
// Select, changes group on Left and Right and takes typed channel numbers.
Item {
    id: dialog

    property bool open
    property bool busy

    width: 1920
    height: 1080
    focus: true

    Keys.onPressed: event => { event.accepted = open && list.move(event.key) }
    Connections {
        target: Kodi
        enabled: dialog.open && dialog.count > 0
        function onActionTriggered(action) {
            if (action.id === 0xFFFE) {
                listControl.act(action.id, action.text)
                action.accepted = true
            }
        }
    }

    WindowItems {
        id: channels
        control: 11
    }
    ContainerState {
        id: fixedList
        controlId: 11
    }
    ControlState { id: headerLabel; controlId: 2 }
    ControlState { id: listControl; controlId: 11 }
    InfoLabel {
        id: typed
        text: "$INFO[PVR.ChannelNumberInput]"
    }

    readonly property int count: channels.count
    readonly property string playing: Kodi.player.live.channelPath || ""

    function info(row, label) {
        return channels.infoRevision >= 0 ? channels.infoLater(row, label) : ""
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
        heading: headerLabel.label
        subheading: dialog.count > 0 ? (list.selected + 1) + " of " + dialog.count : ""

        FixedListMirror {
            id: list
            x: 40
            y: 150
            width: 720
            height: 9 * stride - spacing
            model: channels
            kodiList: fixedList
            shown: dialog.open

            delegate: Item {
                id: channel
                required property int index
                required property string label
                required property string path
                required property var art

                readonly property bool lit: ListView.isCurrentItem
                readonly property bool current: path !== "" && path === dialog.playing
                readonly property string number: dialog.info(index, "ListItem.ChannelNumberLabel")
                readonly property string title: dialog.info(index, "ListItem.EpgEventTitle")
                readonly property real progress: Number(dialog.info(index, "ListItem.Progress")) || 0
                readonly property string next: dialog.info(index, "ListItem.NextTitle")
                readonly property string nextStart: dialog.info(index, "ListItem.NextStartTime")
                readonly property bool recording: dialog.info(index, "ListItem.IsRecording") === "true"

                width: list.width
                height: 88

                Rectangle {
                    anchors.fill: parent
                    color: channel.lit ? Style.accent : "#b0182226"
                }
                // the channel that plays
                Rectangle {
                    width: 6
                    height: parent.height
                    visible: channel.current
                    color: channel.lit ? Style.text : Style.accent
                }
                TvLogo {
                    x: 18
                    y: 8
                    width: 120
                    height: 72
                    source: channel.art.icon || channel.art.thumb || ""
                    name: channel.label
                    initialsSize: 26
                }
                Text {
                    x: 156
                    y: 14
                    width: 72
                    text: channel.number
                    font.family: Style.boldFont
                    font.bold: true
                    font.pixelSize: 26
                    color: channel.lit ? Style.text : Style.accent
                }
                Text {
                    x: 230
                    y: 12
                    width: nowRight.x - x - 16
                    text: channel.label
                    font.family: Style.font
                    font.pixelSize: 28
                    elide: Text.ElideRight
                    color: Style.text
                }
                Text {
                    id: nowRight
                    anchors.right: parent.right
                    anchors.rightMargin: 20
                    y: 18
                    visible: channel.recording
                    text: "REC"
                    font.family: Style.boldFont
                    font.bold: true
                    font.pixelSize: 15
                    font.letterSpacing: 1.5
                    color: channel.lit ? Style.text : "#ff4040"
                }
                // what is on; the selected row says what comes next
                Text {
                    x: 230
                    y: 48
                    width: parent.width - x - 20
                    text: channel.lit && channel.next !== ""
                          ? channel.title + "   \u00b7   " + channel.nextStart + "  " + channel.next
                          : channel.title
                    font.family: Style.font
                    font.pixelSize: 23
                    elide: Text.ElideRight
                    color: channel.lit ? Style.text : "#c8f0f0f0"
                }
                Rectangle {
                    visible: channel.title !== ""
                    x: 230
                    y: parent.height - 5
                    width: parent.width - x - 20
                    height: 3
                    color: channel.lit ? "#50ffffff" : "#26ffffff"
                    Rectangle {
                        width: parent.width * Math.min(Math.max(channel.progress / 100, 0), 1)
                        height: parent.height
                        color: channel.lit ? Style.text : Style.accent
                    }
                }
            }
        }

        // Where the list is.
        Rectangle {
            x: list.x + list.width + 16
            y: list.y
            width: 4
            height: list.height
            visible: dialog.count > 9
            color: "#20ffffff"
            Rectangle {
                width: parent.width
                height: Math.max(40, parent.height * 9 / Math.max(dialog.count, 1))
                y: (parent.height - height) * list.selected / Math.max(dialog.count - 1, 1)
                color: Style.dimText
            }
        }
    }

    // A channel number being typed.
    Rectangle {
        visible: typed.value !== ""
        x: panel.x + list.x
        y: list.y + list.height + 12
        width: digitsRow.width + 32
        height: 52
        opacity: dialog.appear
        color: Style.dialog
        border.color: Style.text
        border.width: 2
        Row {
            id: digitsRow
            anchors.centerIn: parent
            spacing: 14
            Text {
                anchors.baseline: digitsText.baseline
                text: Kodi.localize(19029)
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 20
                font.letterSpacing: 2
                font.capitalization: Font.AllUppercase
                color: Style.dimText
            }
            Text {
                id: digitsText
                text: typed.value + "_"
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 30
                color: Style.text
            }
        }
    }
}

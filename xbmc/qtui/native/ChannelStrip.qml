/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The channels of the group the playing one plays from, as a row of cards:
// the logo on a square card (the initials without one), the number and
// name, what is on now with how far through it is, and next. The rows come
// from the group's directory; now and next are asked with infoLater() for
// the cards made, so a card shows its logo, number and name at once and its
// programme lines from the next rendezvous. Cards are pooled: a long list
// costs the cards on screen. A held key moves at the wall's pace without
// the slide, and logos wait until it rests.
Item {
    id: strip

    // The group's directory, and the playing channel's path in it.
    property string path
    property string playing
    property int focused: 0
    // How far the row runs past the strip on either side: to the screen's edges.
    property real bleed: 0
    property bool open: false
    // A held key is moving the focus.
    property bool fast: false

    readonly property alias channels: channels
    readonly property int playingRow: channels.count > 0 ? channels.indexOf(playing) : -1
    readonly property real tileWidth: 288
    readonly property real cardHeight: 120
    // Where the names start, from the strip's top.
    readonly property real labelsTop: cardHeight + 20

    height: labelsTop + 98

    DirectoryModel {
        id: channels
        path: strip.path
        active: strip.open && strip.path !== ""
    }

    function info(row, label) {
        return channels.infoRevision >= 0 ? channels.infoLater(row, label) : ""
    }
    function initials(name) {
        return name.split(/\s+/).filter(w => w).slice(0, 2).map(w => w[0].toUpperCase()).join("")
    }

    ListView {
        id: list
        x: -strip.bleed
        width: strip.width + 2 * strip.bleed
        height: parent.height
        leftMargin: strip.bleed
        rightMargin: strip.bleed
        orientation: ListView.Horizontal
        spacing: 18
        interactive: false
        reuseItems: true
        cacheBuffer: strip.tileWidth + spacing
        model: channels
        // The focused card second from the left, as the chapters have it.
        // Set, not bound: the view moves itself when its model arrives.
        readonly property real place: Math.max(-leftMargin,
                                               Math.min((strip.focused - 1) * (strip.tileWidth + spacing) - leftMargin,
                                                        count * (strip.tileWidth + spacing) - spacing
                                                        + rightMargin - width))
        onPlaceChanged: {
            if (strip.fast) {
                slide.stop()
                contentX = place
            } else {
                slide.to = place
                slide.restart()
            }
        }
        onCountChanged: { slide.stop(); contentX = place }
        Component.onCompleted: contentX = place
        NumberAnimation {
            id: slide
            target: list
            property: "contentX"
            duration: Style.move
            easing.type: Easing.OutCubic
        }

        delegate: Item {
            id: tile
            required property int index
            required property string label
            required property string path
            required property var art
            readonly property bool lit: index === strip.focused
            readonly property bool current: path === strip.playing
            readonly property string number: strip.info(index, "ListItem.ChannelNumberLabel")
            readonly property string now: strip.info(index, "ListItem.EpgEventTitle")
            readonly property real progress: Number(strip.info(index, "ListItem.Progress")) || 0
            readonly property string next: strip.info(index, "ListItem.NextTitle")
            readonly property string nextStart: strip.info(index, "ListItem.NextStartTime")
            readonly property string logo: art.icon || art.thumb || ""

            width: strip.tileWidth
            height: strip.height
            scale: lit ? 1.04 : 1
            transformOrigin: Item.Bottom
            Behavior on scale {
                enabled: !strip.fast
                NumberAnimation { duration: Style.quick; easing.type: Easing.OutCubic }
            }

            Rectangle {
                id: card
                width: parent.width
                height: strip.cardHeight
                color: tile.lit ? "#33ffffff" : "#14ffffff"
                border.color: Style.accent
                border.width: tile.lit ? 4 : 0

                // The logo as it is, inside a square.
                Image {
                    id: logo
                    anchors.centerIn: parent
                    width: 88
                    height: 88
                    fillMode: Image.PreserveAspectFit
                    sourceSize: Qt.size(88, 88)
                    asynchronous: true
                    source: tile.logo !== "" && !strip.fast ? Kodi.image(tile.logo) : ""
                    opacity: status === Image.Ready ? 1 : 0
                    Behavior on opacity { NumberAnimation { duration: Style.quick } }
                }
                Rectangle {
                    anchors.centerIn: parent
                    width: 88
                    height: 88
                    visible: tile.logo === "" || logo.status === Image.Error
                    color: "#26ffffff"
                    Text {
                        anchors.centerIn: parent
                        text: strip.initials(tile.label)
                        font.family: Style.boldFont
                        font.bold: true
                        font.pixelSize: 36
                        color: Style.text
                    }
                }
            }
            // How far through what is on now.
            Rectangle {
                y: strip.cardHeight + 6
                width: parent.width
                height: 4
                visible: tile.now !== ""
                color: "#33ffffff"
                Rectangle {
                    width: parent.width * Math.min(Math.max(tile.progress / 100, 0), 1)
                    height: parent.height
                    color: tile.lit ? Style.accent : Style.text
                }
            }
            Column {
                y: strip.labelsTop
                width: parent.width
                spacing: 2
                Row {
                    spacing: 10
                    // The one playing.
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: tile.current
                        width: 10
                        height: 10
                        color: Style.accent
                    }
                    Text {
                        text: (tile.number + "  " + tile.label).trim()
                        width: Math.min(implicitWidth, strip.tileWidth - (tile.current ? 20 : 0))
                        elide: Text.ElideRight
                        font.family: Style.font
                        font.pixelSize: 21
                        color: Style.dimText
                    }
                }
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: tile.now
                    font.family: Style.boldFont
                    font.bold: true
                    font.pixelSize: 25
                    color: tile.lit || tile.current ? Style.text : Style.dimText
                }
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: tile.next !== "" ? (tile.nextStart + "  " + tile.next).trim() : ""
                    font.family: Style.font
                    font.pixelSize: 21
                    color: Style.dimText
                }
            }
        }
    }
}

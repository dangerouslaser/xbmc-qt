/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The chapters of what plays as a row of tiles: the picture at the
// chapter's start (when Kodi extracts them: myvideos.extractchapterthumbs),
// its name and its time. The one playing is marked and shows how far it has
// played; the focused one has the accent frame. Pictures are extracted as
// they are first shown, one at a time: the focused tile's first, then the
// others on screen outward from it, none while the strip is closed. Until
// its picture has come, a tile is the flat card of the strip without
// pictures, and the picture fades in over it.
Item {
    id: strip

    // Kodi.player.chapters: [{ name, start, end, thumb }].
    property var chapters: []
    property int current: -1
    property int focused: 0
    property real position: 0
    property real duration: 0
    // How far the row runs past the strip on either side: to the screen's edges.
    property real bleed: 0
    property bool open: false

    readonly property bool pictures: chapters.length > 0 && chapters[0].thumb !== ""
    readonly property real tileWidth: 288
    readonly property real imageHeight: 162
    // The picture, or without pictures the card with the name and time.
    readonly property real cardHeight: pictures ? imageHeight : 96

    height: cardHeight + (pictures ? 86 : 10)
    // Where the names start, from the strip's top.
    readonly property real labelsTop: pictures ? imageHeight + 20 : 14

    // The tiles whose picture has been asked for, and the one being loaded.
    property var asked: ({})
    property int loading: -1
    function askNext() {
        if (!open || !pictures || loading >= 0)
            return
        const step = tileWidth + list.spacing
        let best = -1
        for (let i = 0; i < chapters.length; ++i) {
            const x = i * step - list.place
            if (asked[i] || x + tileWidth <= 0 || x >= list.width)
                continue
            if (best < 0 || Math.abs(i - focused) < Math.abs(best - focused))
                best = i
        }
        if (best < 0)
            return
        const next = Object.assign({}, asked)
        next[best] = true
        asked = next
        loading = best
    }
    function loaded(index) {
        if (loading === index) {
            loading = -1
            Qt.callLater(askNext)
        }
    }
    onOpenChanged: Qt.callLater(askNext)
    onFocusedChanged: Qt.callLater(askNext)
    readonly property string thumbs: chapters.map(c => c.thumb).join("\n")
    onThumbsChanged: { asked = {}; loading = -1; Qt.callLater(askNext) }

    function label(index) {
        const name = chapters[index].name
        return name && !/^\d+$/.test(name) ? name : Kodi.localize(25010).replace("{0:d}", index + 1)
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
        // every tile kept, so none drops a picture it is loading
        cacheBuffer: 20000
        model: strip.chapters
        // The focused tile second from the left, the row on the strip's
        // grid, until the last tile reaches the strip's end. Set, not bound:
        // the view moves itself when its model arrives.
        readonly property real place: Math.max(-leftMargin,
                                               Math.min((strip.focused - 1) * (strip.tileWidth + spacing) - leftMargin,
                                                        count * (strip.tileWidth + spacing) - spacing
                                                        + rightMargin - width))
        onPlaceChanged: { slide.to = place; slide.restart(); Qt.callLater(strip.askNext) }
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
            required property var modelData
            required property int index
            readonly property bool lit: index === strip.focused
            readonly property bool playing: index === strip.current

            width: strip.tileWidth
            height: strip.height
            scale: lit ? 1.04 : 1
            transformOrigin: Item.Bottom
            Behavior on scale { NumberAnimation { duration: Style.quick; easing.type: Easing.OutCubic } }

            Artwork {
                id: picture
                visible: strip.pictures
                width: parent.width
                height: strip.imageHeight
                source: strip.pictures && strip.asked[tile.index] ? tile.modelData.thumb : ""
                fill: tile.lit ? "#33ffffff" : "#14ffffff"
                lit: tile.lit ? 1 : 0
                readonly property int status: image.status
                onStatusChanged: if (status === Image.Ready || status === Image.Error) strip.loaded(tile.index)
            }
            Component.onDestruction: strip.loaded(index)
            // How far the one playing has played.
            Rectangle {
                y: strip.cardHeight + 6
                width: parent.width
                height: 4
                visible: tile.playing
                color: "#40ffffff"
                Rectangle {
                    width: parent.width * Math.min(Math.max((strip.position - tile.modelData.start)
                                                            / Math.max(tile.modelData.end - tile.modelData.start, 1), 0), 1)
                    height: parent.height
                    color: Style.accent
                }
            }
            // Without pictures, the name and time on a flat card.
            Rectangle {
                visible: !strip.pictures
                width: parent.width
                height: strip.cardHeight
                color: tile.lit ? "#33ffffff" : "#14ffffff"
            }
            Rectangle {
                visible: !strip.pictures
                width: parent.width
                height: strip.cardHeight
                color: "transparent"
                border.color: Style.accent
                border.width: tile.lit ? 4 : 0
            }

            Text {
                id: name
                x: strip.pictures ? 0 : 20
                y: strip.pictures ? strip.imageHeight + 20 : 14
                width: parent.width - 2 * x
                text: strip.label(tile.index)
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 25
                color: tile.lit || tile.playing ? Style.text : Style.dimText
            }
            Row {
                x: name.x
                y: name.y + 36
                spacing: 10
                // The one playing.
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 10
                    height: 10
                    radius: 5
                    visible: tile.playing
                    color: Style.accent
                }
                Text {
                    text: Style.playTime(tile.modelData.start, strip.duration)
                    font.family: Style.font
                    font.pixelSize: 21
                    color: Style.dimText
                }
            }
        }
    }
}

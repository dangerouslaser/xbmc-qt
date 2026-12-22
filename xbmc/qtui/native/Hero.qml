/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The focused item, large, above the rows: its logo or title, what it is
// and its plot. A new item slides in from the side focus moved to while the
// old one leaves the other way; under key repeat it only fades in. The
// block grows upwards from the bottom edge, so the rows never move.
Item {
    id: hero

    // A WidgetRow's describe(): the item's roles and what else it shows.
    property var item: null
    // Where focus moved to: x -1 left, 1 right; y -1 up, 1 down.
    property point direction: Qt.point(1, 0)
    // A key is held.
    property bool repeating: false
    // The item is shown at once, with nothing on its way in or out.
    property bool instant: false
    // It holds no image: its logo, icon and watermark are let go of.
    property bool bare: false

    readonly property string key: item ? item.key : ""
    property int front: 0
    // The extent of the title and text shown, from the bottom left.
    readonly property real textWidth: Math.max(a.textWidth, b.textWidth)
    readonly property real textHeight: Math.max(a.textHeight, b.textHeight)

    // At once, the first frame has the item: an instant change has nothing to wait for.
    onKeyChanged: if (instant) update(); else Qt.callLater(hero.update)
    onInstantChanged: if (instant) update()
    onItemChanged: if (item && item.key === shown) (front === 0 ? a : b).item = item

    // The key of the item on the front page.
    property string shown

    function update() {
        if (instant) {
            shown = key
            const page = front === 0 ? a : b
            const other = front === 0 ? b : a
            other.rest(1)
            page.item = item
            page.rest(0)
            return
        }
        if (key === shown)
            return
        shown = key
        const out = front === 0 ? a : b
        const into = front === 0 ? b : a
        front = 1 - front
        into.item = item
        out.leave(direction, repeating)
        into.arrive(direction, repeating)
    }

    // One of a Page's facts, with a dot before it when another one is shown
    // before it.
    component Fact: Row {
        property var parts
        property int index
        readonly property string text: parts[index]

        visible: text !== ""
        spacing: 16
        height: 34

        Rectangle {
            visible: parent.parts.slice(0, parent.index).some(part => part)
            anchors.verticalCenter: parent.verticalCenter
            width: 5
            height: 5
            radius: 2.5
            color: Style.dimText
        }
        Star {
            visible: parent.index === 2
            anchors.verticalCenter: parent.verticalCenter
            size: 24
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: parent.text
            font.family: Style.font
            font.pixelSize: 27
            color: parent.index === 0 ? Style.text : "#d8f0f0f0"
        }
    }

    component Page: Item {
        id: page

        property var item: null
        // 0 shown; > 0 on its way in, < 0 on its way out.
        property real phase: 1
        property point direction: Qt.point(1, 0)

        readonly property bool hasLogo: item !== null && !!item.art && !!item.art.clearlogo
        readonly property bool hasFanart: item !== null && !!item.art
                                          && !!(item.art.fanart || item.art.landscape)
        // Folders, categories and add-ons without fanart show their icon.
        readonly property string icon: item === null || hasFanart || item.kind === "poster"
                                       || item.kind === "episode" ? ""
                                       : (item.art.icon || item.art.thumb || "")
        // Without fanart, a category's glyph or the kind of a media item,
        // large and faint in the light that stands in for it.
        readonly property string watermark: item === null || hasFanart ? ""
                                            : item.kind === "category" ? page.icon
                                            : item.kind === "poster" || item.kind === "episode"
                                              ? Style.typeIcon(item.mediaType, item.art) : ""
        readonly property real minutes: item ? Math.round(item.duration / 60) : 0
        // While the page is shown.
        readonly property real textWidth: Math.max(
            titleText.visible ? titleText.x + titleText.contentWidth : logoEffect.visible ? logoEffect.width : 0,
            facts.visible ? facts.width : 0, badgeRow.visible ? badgeRow.width : 0,
            resume.visible ? resume.width : 0,
            plot.visible ? plot.contentWidth : 0)
        readonly property real textHeight: visible ? column.height : 0

        // The new page comes in once the old one is mostly gone, so that the
        // two do not read as one.
        function arrive(towards, quick) {
            arrival.stop()
            departure.stop()
            direction = towards
            phase = quick ? 0.2 : 1
            arrival.wait = quick ? 0 : 90
            arrival.duration = quick ? 140 : 400
            arrival.start()
        }

        function rest(at) {
            arrival.stop()
            departure.stop()
            phase = at
        }

        function leave(towards, quick) {
            arrival.stop()
            departure.stop()
            direction = towards
            if (quick)
                phase = -1
            else
                departure.start()
        }

        SequentialAnimation {
            id: arrival

            property int wait
            property int duration

            PauseAnimation { duration: arrival.wait }
            NumberAnimation {
                target: page
                property: "phase"
                to: 0
                duration: arrival.duration
                easing.type: Easing.OutCubic
            }
        }

        NumberAnimation {
            id: departure
            target: page
            property: "phase"
            to: -1
            duration: 150
            easing.type: Easing.OutQuad
        }

        anchors.fill: parent
        visible: item !== null && phase > -1 && phase < 1
        opacity: 1 - Math.abs(phase)
        transform: Translate {
            x: page.phase * page.direction.x * 72
            y: page.phase * page.direction.y * 40
        }

        Image {
            x: hero.width + 40
            y: 40
            width: 440
            height: 440
            visible: page.watermark !== ""
            opacity: 0.07
            fillMode: Image.PreserveAspectFit
            sourceSize: Qt.size(width, height)
            source: visible && !hero.bare ? Kodi.image(page.watermark) : ""
        }

        Column {
            id: column
            anchors.bottom: parent.bottom
            width: parent.width
            spacing: 14

            // The logo or title gets what room the rest leaves, up to 150.
            Item {
                id: title

                width: parent.width
                height: Math.max(0, Math.min(150, page.height - [facts, badgeRow, resume, plot].reduce(
                                     (sum, part) => part.visible ? sum + part.height + parent.spacing : sum, 0)))

                Image {
                    id: icon
                    anchors.bottom: parent.bottom
                    width: visible ? 128 : 0
                    height: 128
                    visible: page.icon !== ""
                    fillMode: Image.PreserveAspectFit
                    sourceSize: Qt.size(128, 128)
                    source: page.icon && !hero.bare ? Kodi.image(page.icon) : ""
                }

                Image {
                    id: logo
                    anchors.bottom: parent.bottom
                    width: Math.min(560, parent.width)
                    height: parent.height
                    fillMode: Image.PreserveAspectFit
                    horizontalAlignment: Image.AlignLeft
                    verticalAlignment: Image.AlignBottom
                    sourceSize: Qt.size(width, 150)
                    source: page.hasLogo && !hero.bare ? Kodi.image(page.item.art.clearlogo) : ""
                    // Drawn by the effect below, which reads its smallest mipmap.
                    visible: false
                    mipmap: true
                }

                ShaderEffect {
                    id: logoEffect
                    y: logo.height - height
                    width: logo.paintedWidth
                    height: logo.paintedHeight
                    visible: logo.status === Image.Ready
                    opacity: visible ? 1 : 0
                    Behavior on opacity {
                        enabled: !hero.instant
                        NumberAnimation { duration: Style.quick }
                    }

                    property var source: logo

                    fragmentShader: "shaders/logo.frag.qsb"
                }

                Text {
                    id: titleText
                    x: icon.width > 0 ? icon.width + 36 : 0
                    anchors.bottom: parent.bottom
                    width: parent.width - x
                    height: parent.height
                    visible: !page.hasLogo || logo.status === Image.Error
                    text: page.item ? (page.item.kind === "episode" && page.item.episode >= 0 && page.item.tvShowTitle
                                       ? page.item.tvShowTitle : page.item.title || page.item.label) : ""
                    font.family: Style.boldFont
                    font.bold: true
                    font.pixelSize: text.length > 30 ? 50 : text.length > 18 ? 58 : 66
                    fontSizeMode: Text.Fit
                    minimumPixelSize: 30
                    lineHeight: 0.92
                    wrapMode: Text.WordWrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    verticalAlignment: Text.AlignBottom
                    color: Style.text
                }
            }

            // What it is: for an episode its number and title, for a recording
            // its channel, for a channel the programme on now; then year,
            // rating, running time, genre, age rating. Fixed items, not a
            // Repeater: they change with every focus move.
            Row {
                id: facts

                readonly property var parts: {
                    const it = page.item
                    if (!it)
                        return ["", "", "", "", "", ""]
                    if (it.kind === "channel")
                        return [it.now, "", "", "", "", ""]
                    const lead = it.lead ? it.lead
                                 : it.kind === "episode" && it.episode >= 0
                                 ? "S" + it.season + " E" + it.episode + "  " + it.title
                                 : it.kind === "episode" ? it.tvShowTitle : ""
                    const minutes = page.minutes
                    const parts = [lead, it.year > 0 ? String(it.year) : "",
                                   it.rating > 0 ? it.rating.toFixed(1) : "",
                                   minutes >= 60 ? Math.floor(minutes / 60) + " h " + (minutes % 60) + " min"
                                                 : minutes > 0 ? minutes + " min" : "",
                                   it.genre || "", it.mpaa || ""]
                    if (parts.every(part => !part) && it.label2)
                        parts[0] = it.label2
                    return parts
                }

                height: 34
                spacing: 16
                visible: parts.some(part => part)

                Fact { parts: facts.parts; index: 0 }
                Fact { parts: facts.parts; index: 1 }
                Fact { parts: facts.parts; index: 2 }
                Fact { parts: facts.parts; index: 3 }
                Fact { parts: facts.parts; index: 4 }
                Fact { parts: facts.parts; index: 5 }
            }

            // What the item's streams are (4K, HDR, audio), for items that
            // bring them; they come later than the rest.
            Row {
                id: badgeRow

                readonly property var wanted: page.item && page.item.badges ? page.item.badges : []
                // The same badges again keep their delegates.
                property var badges: []
                onWantedChanged: if (JSON.stringify(wanted) !== JSON.stringify(badges)) badges = wanted
                Component.onCompleted: badges = wanted

                visible: badges.length > 0
                height: 32
                spacing: 10

                Repeater {
                    model: parent.badges

                    Rectangle {
                        required property string modelData

                        anchors.verticalCenter: parent.verticalCenter
                        width: badge.implicitWidth + 22
                        height: 30
                        radius: Style.radius / 2
                        color: "#1affffff"
                        border.color: "#59ffffff"
                        border.width: 1.5

                        Text {
                            id: badge
                            anchors.centerIn: parent
                            text: parent.modelData
                            font.family: Style.boldFont
                            font.bold: true
                            font.pixelSize: 19
                            color: "#e6f0f0f0"
                        }
                    }
                }
            }

            // Resume point, how far the programme on now is, or how much of a
            // show or season has been watched (item.watched: { share, text }).
            Row {
                id: resume

                readonly property real value: !page.item ? 0
                                              : page.item.kind === "channel" ? page.item.progress / 100
                                              : page.item.watched ? page.item.watched.share
                                              : page.item.resumePercent / 100

                visible: value > 0
                height: 26
                spacing: 18

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 320
                    height: 6
                    radius: Math.min(Style.radius, height / 2)
                    color: "#38ffffff"

                    Rectangle {
                        width: parent.width * Math.min(1, parent.parent.value)
                        height: parent.height
                        radius: parent.radius
                        color: Style.accent
                    }
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: {
                        const it = page.item
                        if (!it || it.kind === "channel")
                            return ""
                        if (it.watched)
                            return it.watched.text
                        const left = Math.round(page.minutes * (1 - parent.value))
                        return left > 0 ? left + " min left" : Math.round(parent.value * 100) + "%"
                    }
                    font.family: Style.font
                    font.pixelSize: 23
                    color: "#d8f0f0f0"
                }
            }

            Text {
                id: plot

                width: Math.min(parent.width, 880)
                visible: text !== ""
                text: page.item ? (page.item.kind === "channel" ? (page.item.next ? "Next: " + page.item.next : "")
                                                                 : page.item.plot) : ""
                font.family: Style.font
                font.pixelSize: 25
                lineHeight: 1.16
                wrapMode: Text.WordWrap
                maximumLineCount: 3
                elide: Text.ElideRight
                color: "#dcf0f0f0"
            }
        }
    }

    Page { id: a }
    Page { id: b }
}

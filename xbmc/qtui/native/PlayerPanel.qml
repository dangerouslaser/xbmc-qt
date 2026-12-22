/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// What is playing, over the bottom of the video: its logo or title, what
// it is, its stream badges, the clock, the times and the bar. The OSD and
// the seek bar dialog share it. It follows the player's time only while `following`,
// so a closed window costs nothing per frame. For live TV: the channel and
// what is on now, next, and the programme's bar with the timeshift buffer.
Item {
    id: panel

    property bool following
    // A seek the owner is choosing, in ms, or -1: shown in place of Kodi's.
    property real scrubTarget: -1
    property bool barLit: false
    // Something is open over the panel (a stream list): it steps back.
    property bool quiet: false
    // Something takes the place of what it shows above the times (the
    // chapters): it clears it.
    property bool cleared: false
    // The seek's callout names its chapter.
    property bool targetNamed: true
    // What the seek bar says of a step seek, ahead of pause and winding, and of
    // a tempo, after them; and a time being typed to jump to.
    property string seekNote: ""
    property string tempoNote: ""
    property string typedTime: ""
    readonly property alias bar: bar
    // The top of what it shows, from its own top: the kicker rises above it.
    readonly property real coverTop: kickerRow.visible ? kickerRow.y : 0

    readonly property var player: Kodi.player

    // What is playing, as the panel shows it: read while the panel is
    // visible and held while it is not, so that a start does not lay out a
    // hidden panel in the updates that start the video. Hidden, it catches
    // up a while after the player last changed, so that showing it has
    // nothing new to lay out either.
    property var item: ({})
    property var video: ({})
    property var channel: ({})
    property var chapters: []
    property bool isLive: false
    property string endTime: ""

    function read() {
        const it = player.item
        return {
            item: { title: it.title || "", label: it.label || "", tvShowTitle: it.tvShowTitle || "",
                    mediaType: it.mediaType || "", art: it.art || {}, season: it.season ?? -1,
                    episode: it.episode ?? -1, year: it.year || 0, genre: it.genre || "" },
            video: player.video, channel: player.live, chapters: player.chapters, isLive: player.isLive,
            endTime: player.endTime
        }
    }
    function hold(now) {
        for (const key of ["item", "video", "channel", "chapters"]) {
            if (JSON.stringify(panel[key]) !== JSON.stringify(now[key]))
                panel[key] = now[key]
        }
        isLive = now.isLive
        endTime = now.endTime
    }
    readonly property var now: visible ? read() : null
    onNowChanged: if (now) hold(now)
    Component.onCompleted: hold(read())
    Timer {
        id: catchUp
        interval: 1500
        onTriggered: panel.hold(panel.read())
    }
    Connections {
        target: panel.player
        enabled: !panel.visible
        function onActiveChanged() { catchUp.restart() }
        function onDetailsChanged() { catchUp.restart() }
        function onIsLiveChanged() { catchUp.restart() }
    }
    Connections {
        target: panel.player.item
        enabled: !panel.visible
        function onKeyChanged() { catchUp.restart() }
        function onTitleChanged() { catchUp.restart() }
        function onArtChanged() { catchUp.restart() }
    }

    readonly property var art: item.art || ({})
    readonly property bool episode: item.mediaType === "episode"
    readonly property string logo: art.clearlogo || art["tvshow.clearlogo"] || ""
    readonly property string title: episode && item.tvShowTitle ? item.tvShowTitle : item.title || item.label || ""

    readonly property real duration: following ? player.duration : 0
    readonly property real position: following ? player.position : 0
    readonly property real target: scrubTarget >= 0 ? scrubTarget : following ? player.seekTarget : -1
    readonly property int chapter: bar.chapterAt(position)
    readonly property bool paused: player.paused && !player.caching
    readonly property string kicker: player.caching ? Kodi.localize(15107) + "  " + player.cacheLevel + "%"
                                     : seekNote !== "" ? seekNote
                                     : paused ? Kodi.localize(112)
                                     : player.speed > 1 ? Kodi.localize(31039) + "  \u00d7" + player.speed
                                     : player.speed < 0 ? Kodi.localize(31038) + "  \u00d7" + (-player.speed)
                                     : tempoNote

    readonly property var badges: Style.streamBadges(video.width, video.height, video.hdrType,
                                                     video.audioCodec, video.audioChannels)
    readonly property string facts: {
        if (live)
            return ""
        const parts = []
        if (episode) {
            if (item.season >= 0 && item.episode >= 0)
                parts.push("S" + item.season + " E" + item.episode)
            if (item.title)
                parts.push(item.title)
        } else {
            if (item.year > 0)
                parts.push(item.year)
            if (item.genre)
                parts.push(item.genre.split(" / ").slice(0, 2).join(", "))
        }
        if (chapter >= 0 && chapters[chapter].name)
            parts.push(chapters[chapter].name)
        return parts.join("  \u00b7  ")
    }

    // Whole seconds, so that the times change together, once a second.
    readonly property real seconds: following ? player.seconds : 0

    // Live TV, on the wall clock (epoch ms). A stream without times of its
    // own (no timeshift) is at the live edge, now; no edge is later than now,
    // whatever a jump in the stream's timestamps makes of its duration.
    readonly property bool live: isLive && channel.channelName !== ""
    readonly property real origin: live && following ? player.liveOrigin : 0
    readonly property real wallNow: live && following ? (seconds, Date.now()) : 0
    readonly property real edge: origin > 0 ? Math.min(origin + duration, wallNow) : wallNow
    readonly property real picture: origin > 0 ? origin + position : wallNow
    readonly property real bufferFrom: origin > 0 ? origin + player.bufferStart : edge
    readonly property real behind: live && edge - picture >= 10000 ? edge - picture : 0

    height: 300

    // Buffering, paused, or winding and how fast.
    Row {
        id: kickerRow
        y: -height - 20
        spacing: 14
        visible: (panel.kicker !== "" || panel.live || panel.typedTime !== "") && !panel.cleared

        // The channel number or the time being typed.
        Rectangle {
            id: inputBox
            readonly property bool channel: panel.live && panel.player.channelInput !== ""
            anchors.verticalCenter: parent.verticalCenter
            visible: channel || panel.typedTime !== ""
            width: inputRow.width + 24
            height: 34
            color: Style.dialog
            border.color: Style.text
            border.width: 2
            Row {
                id: inputRow
                anchors.centerIn: parent
                spacing: 12
                Text {
                    anchors.baseline: inputText.baseline
                    text: Kodi.localize(inputBox.channel ? 19029 : 555)
                    font.capitalization: Font.AllUppercase
                    font.family: Style.boldFont
                    font.bold: true
                    font.pixelSize: 18
                    font.letterSpacing: 2
                    color: Style.dimText
                }
                Text {
                    id: inputText
                    text: inputBox.channel ? panel.player.channelInput + "_" : panel.typedTime
                    font.family: Style.boldFont
                    font.bold: true
                    font.pixelSize: 24
                    font.letterSpacing: 2
                    color: Style.text
                }
            }
        }
        // At the live edge, or how far behind it.
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            visible: panel.live
            width: liveText.width + 24
            height: 34
            color: panel.behind > 0 ? "transparent" : Style.accent
            border.color: Style.accent
            border.width: 2
            Text {
                id: liveText
                anchors.centerIn: parent
                text: panel.behind <= 0 ? Kodi.localize(31081)
                      : "\u2212" + (panel.behind < 60000 ? Style.playTime(panel.behind, 0) : Style.minutes(panel.behind))
                font.capitalization: Font.AllUppercase
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 21
                font.letterSpacing: 2
                color: Style.text
            }
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            visible: panel.live && panel.behind > 0
            text: Style.clockOf(panel.picture)
            font.family: Style.boldFont
            font.bold: true
            font.pixelSize: 26
            color: Style.text
        }
        Row {
            anchors.verticalCenter: parent.verticalCenter
            visible: panel.live && panel.channel.recording
            spacing: 10
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 16
                height: 16
                color: "#e53935"
            }
            Text {
                text: "REC"
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 22
                font.letterSpacing: 2
                color: Style.text
            }
        }

        Row {
            anchors.verticalCenter: parent.verticalCenter
            visible: panel.paused
            spacing: 6
            Rectangle { width: 7; height: 22; color: Style.accent }
            Rectangle { width: 7; height: 22; color: Style.accent }
        }
        Text {
            text: panel.kicker
            font.capitalization: Font.AllUppercase
            font.family: Style.boldFont
            font.bold: true
            font.pixelSize: 22
            font.letterSpacing: 2
            color: Style.accent
        }
    }

    // The title block: a clearlogo, or the title set large. Its size comes
    // from one measure at 64 (widths scale with the size): the largest of
    // 64, 48, 40 and 36 that fits a line, else two lines at 40 if it about
    // fits them, else 34; fitting a size instead would lay it out again and
    // again. One word too long for a line elides at 34.
    FontMetrics {
        id: titleMetrics
        font.family: Style.boldFont
        font.bold: true
        font.pixelSize: 64
    }
    Item {
        id: heading
        width: Math.min(720, parent.width)
        height: 130
        opacity: panel.cleared ? 0 : panel.quiet ? 0.4 : 1
        Behavior on opacity { NumberAnimation { duration: Style.quick } }

        // Live TV: the channel's logo on a square card (its initials
        // without one), its number and name, and what is on now.
        Item {
            visible: panel.live
            anchors.fill: parent
            Rectangle {
                id: channelCard
                width: 130
                height: 130
                color: Style.card
                Image {
                    id: channelLogo
                    anchors.centerIn: parent
                    width: 110
                    height: 110
                    fillMode: Image.PreserveAspectFit
                    sourceSize: Qt.size(110, 110)
                    source: panel.visible && panel.live && panel.channel.channelIcon
                            ? Kodi.image(panel.channel.channelIcon) : ""
                }
                Text {
                    anchors.centerIn: parent
                    visible: !panel.channel.channelIcon || channelLogo.status === Image.Error
                    text: panel.live ? panel.channel.channelName.split(/\s+/).filter(w => w).slice(0, 2)
                                       .map(w => w[0].toUpperCase()).join("") : ""
                    font.family: Style.boldFont
                    font.bold: true
                    font.pixelSize: 52
                    color: Style.text
                }
            }
            Text {
                x: channelCard.width + 30
                y: 8
                text: panel.live ? (panel.channel.channelNumber + "   " + panel.channel.channelName).trim() : ""
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 24
                font.letterSpacing: 1.5
                font.capitalization: Font.AllUppercase
                color: Style.dimText
            }
            Text {
                x: channelCard.width + 30
                anchors.bottom: parent.bottom
                width: parent.width - x
                height: titleMetrics.height
                text: panel.live ? panel.channel.title || panel.channel.channelName : ""
                elide: Text.ElideRight
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: titleMetrics.advanceWidth(text) <= width ? 64 : 40
                color: Style.text
            }
        }

        Image {
            id: logoImage
            anchors.bottom: parent.bottom
            width: 520
            height: parent.height
            fillMode: Image.PreserveAspectFit
            horizontalAlignment: Image.AlignLeft
            verticalAlignment: Image.AlignBottom
            sourceSize: Qt.size(520, 130)
            source: panel.visible && panel.logo && !panel.live ? Kodi.image(panel.logo) : ""
            visible: false
            mipmap: true
        }
        ShaderEffect {
            y: logoImage.height - height
            width: logoImage.paintedWidth
            height: logoImage.paintedHeight
            visible: logoImage.status === Image.Ready
            property var source: logoImage
            fragmentShader: "shaders/logo.frag.qsb"
        }
        Text {
            anchors.bottom: parent.bottom
            width: parent.width
            visible: !panel.live && (!panel.logo || logoImage.status === Image.Error)
            text: panel.title
            font.family: Style.boldFont
            font.bold: true
            readonly property real width64: titleMetrics.advanceWidth(text)
            readonly property int line: [64, 48, 40, 36].find(size => width64 * size / 64 <= width) ?? 0
            readonly property bool word: !/\s/.test(text.trim())
            font.pixelSize: line || (!word && width64 * 40 / 64 <= 1.8 * width ? 40 : 34)
            maximumLineCount: line || word ? 1 : 2
            wrapMode: line || word ? Text.NoWrap : Text.Wrap
            elide: Text.ElideRight
            lineHeight: 0.92
            color: Style.text
        }
    }

    // What it is, and its badges.
    Row {
        id: factRow
        y: heading.height + 18
        height: 32
        spacing: 22
        opacity: panel.quiet || panel.cleared ? 0 : 1
        Behavior on opacity { NumberAnimation { duration: Style.quick } }

        // Live TV: what is on next, and when.
        Row {
            anchors.verticalCenter: parent.verticalCenter
            visible: panel.live && panel.channel.nextTitle !== ""
            spacing: 14
            Text {
                text: Kodi.localize(19031) + (panel.channel.nextStart > 0
                                              ? "  " + Style.clockOf(panel.channel.nextStart) : "")
                font.family: Style.font
                font.pixelSize: 26
                color: Style.text
            }
            Text {
                text: panel.channel.nextTitle || ""
                width: Math.min(implicitWidth, 900)
                elide: Text.ElideRight
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 26
                color: Style.text
            }
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            visible: text !== ""
            text: panel.facts
            width: Math.min(implicitWidth, 1100)
            elide: Text.ElideRight
            font.family: Style.font
            font.pixelSize: 26
            color: Style.text
        }
        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10
            // as many as Style.streamBadges gives: a change sets their text
            Badge { visible: text !== ""; text: panel.badges[0] || "" }
            Badge { visible: text !== ""; text: panel.badges[1] || "" }
            Badge { visible: text !== ""; text: panel.badges[2] || "" }
            Badge { visible: text !== ""; text: panel.badges[3] || "" }
        }
    }

    Text {
        anchors.right: parent.right
        anchors.verticalCenter: factRow.verticalCenter
        opacity: factRow.opacity
        text: visible ? Kodi.clock.time : ""
        font.family: Style.font
        font.pixelSize: 30
        color: Style.text
    }

    // The times: where it is, and how long is left with when it ends. A seek
    // being chosen shows its own above the bar instead.
    Item {
        id: times
        anchors.bottom: bar.top
        anchors.bottomMargin: 2
        width: parent.width
        height: positionText.height
        visible: !panel.live
        opacity: panel.target >= 0 || panel.quiet ? 0 : 1
        Behavior on opacity { NumberAnimation { duration: Style.quick } }

        Text {
            id: positionText
            text: Style.playTime(panel.seconds * 1000, panel.duration)
            font.family: Style.boldFont
            font.bold: true
            font.pixelSize: 30
            color: Style.text
        }
        Text {
            anchors.left: positionText.right
            anchors.baseline: positionText.baseline
            text: "  /  " + Style.playTime(panel.duration, panel.duration)
            font.family: Style.font
            font.pixelSize: 24
            color: Style.dimText
        }
        Text {
            anchors.right: parent.right
            anchors.baseline: positionText.baseline
            text: (panel.following ? "\u2212" + Style.playTime(Math.max(panel.duration - panel.seconds * 1000, 0),
                                                                 panel.duration) : "")
                  + (panel.endTime ? "    " + Kodi.localize(31080) + " " + panel.endTime : "")
            font.family: Style.font
            font.pixelSize: 26
            color: Style.text
        }
    }

    // Live TV's times: the programme's start at the bar's left, its end at
    // the right with what is left of it.
    Item {
        anchors.bottom: bar.top
        anchors.bottomMargin: 2
        width: parent.width
        height: endText.height
        visible: panel.live
        opacity: panel.target >= 0 || panel.quiet ? 0 : 1
        Behavior on opacity { NumberAnimation { duration: Style.quick } }
        readonly property bool programme: panel.channel.end > panel.channel.start

        Text {
            anchors.baseline: endText.baseline
            visible: parent.programme
            text: Style.clockOf(panel.channel.start)
            font.family: Style.font
            font.pixelSize: 24
            color: Style.dimText
        }
        Text {
            id: endText
            anchors.right: parent.right
            visible: parent.programme
            readonly property real remaining: Math.max(panel.channel.end - panel.picture, 0)
            text: "\u2212" + (remaining < 60000 ? Style.playTime(remaining, 0) : Style.minutes(remaining)) + "    " + Kodi.localize(31080) + " "
                  + Style.clockOf(panel.channel.end)
            font.family: Style.font
            font.pixelSize: 26
            color: Style.text
        }
    }

    LiveBar {
        id: liveBar
        y: parent.height - height
        width: parent.width
        visible: panel.live
        start: panel.channel.start || 0
        end: panel.channel.end || 0
        bufferFrom: panel.bufferFrom
        edge: panel.edge
        picture: panel.picture
        target: panel.target >= 0 && panel.origin > 0 ? panel.origin + panel.target : -1
        lit: panel.barLit
    }

    SeekBar {
        id: bar
        visible: !panel.live
        y: parent.height - height
        width: parent.width
        position: panel.position
        duration: panel.duration
        cached: panel.following ? panel.player.cached : 0
        chapters: panel.chapters
        target: panel.target
        namesChapter: panel.targetNamed
        lit: panel.barLit
    }
}

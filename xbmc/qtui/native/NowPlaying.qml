/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// What is playing, as a frosted card: its artwork, title, how far it is
// and the time left, and whether it is paused. Select returns to it in
// full screen. It takes no room from anything else: it fades in and out
// where it stands. Time is read once a second while `following`, and the
// bar moves only when its end has gone half a pixel further.
FocusScope {
    id: card

    // The Backdrop the card is frosted over.
    property Item backdrop
    property bool following

    readonly property var player: Kodi.player

    // What is playing, as the card shows it: read while `following` and
    // held while not, so that a start does not reach the card of a hidden
    // Home. Not following, it catches up, without a fade, a while after the
    // player last changed or as it follows again. Following, it reads once
    // after the player's changes of the moment, which come a field at a time.
    property bool shown: false
    property var item: ({})
    property var channel: ({})
    property bool isLive: false

    function read() {
        const it = player.item
        return {
            shown: player.active && (player.hasVideo || player.hasAudio || player.hasGame),
            item: { title: it.title || "", label: it.label || "", tvShowTitle: it.tvShowTitle || "",
                    mediaType: it.mediaType || "", art: it.art || {}, season: it.season ?? -1,
                    episode: it.episode ?? -1, year: it.year || 0, artist: it.artist || "",
                    album: it.album || "" },
            channel: player.live, isLive: player.isLive
        }
    }
    function hold(now) {
        // Going, it keeps what it showed.
        if (now.shown) {
            for (const key of ["item", "channel"]) {
                if (JSON.stringify(card[key]) !== JSON.stringify(now[key]))
                    card[key] = now[key]
            }
            isLive = now.isLive
        }
        shown = now.shown
    }
    function follow() {
        if (following)
            hold(read())
    }
    function changed() {
        if (following)
            Qt.callLater(follow)
        else
            catchUp.restart()
    }
    // Fades only what changes while it is followed.
    property bool fades: false
    Component.onCompleted: {
        hold(read())
        fades = following
    }
    onFollowingChanged: {
        fades = false
        if (following) {
            hold(read())
            Qt.callLater(() => fades = following)
        }
    }
    Timer {
        id: catchUp
        interval: 3000
        onTriggered: card.hold(card.read())
    }
    Connections {
        target: card.player
        function onActiveChanged() { card.changed() }
        function onHasVideoChanged() { card.changed() }
        function onHasAudioChanged() { card.changed() }
        function onHasGameChanged() { card.changed() }
        function onDetailsChanged() { card.changed() }
        function onIsLiveChanged() { card.changed() }
    }
    Connections {
        target: card.player.item
        function onKeyChanged() { card.changed() }
        function onTitleChanged() { card.changed() }
        function onLabelChanged() { card.changed() }
        function onTvShowTitleChanged() { card.changed() }
        function onMediaTypeChanged() { card.changed() }
        function onArtChanged() { card.changed() }
        function onSeasonChanged() { card.changed() }
        function onEpisodeChanged() { card.changed() }
        function onYearChanged() { card.changed() }
        function onArtistChanged() { card.changed() }
        function onAlbumChanged() { card.changed() }
    }

    readonly property var art: item.art || ({})
    readonly property bool episode: item.mediaType === "episode"
    readonly property bool song: item.mediaType === "song"
    readonly property real total: following && !live ? player.duration / 1000 : 0
    readonly property real done: live ? (programme ? Math.min(Math.max((picture - channel.start) / (channel.end - channel.start), 0), 1) : 0)
                                 : total > 0 ? Math.min(1, player.seconds / total) : 0
    readonly property int minutesLeft: live ? (programme ? Math.ceil(Math.max(0, channel.end - picture) / 60000) : 0)
                                       : total > 0 ? Math.ceil(Math.max(0, total - player.seconds) / 60) : 0

    // Live TV: the programme on the wall clock, as the OSD has it.
    readonly property bool live: isLive && channel.channelName !== ""
    readonly property bool programme: live && channel.end > channel.start
    readonly property real origin: live && following ? player.liveOrigin : 0
    readonly property real wallNow: live && following ? (player.seconds, Date.now()) : 0
    readonly property real picture: origin > 0 ? origin + player.seconds * 1000 : wallNow
    readonly property real edge: origin > 0 ? Math.min(origin + player.duration, wallNow) : wallNow
    readonly property real behind: live && edge - picture >= 10000 ? edge - picture : 0

    property real presence: shown ? 1 : 0
    Behavior on presence {
        enabled: card.fades
        NumberAnimation { duration: Style.move; easing.type: Easing.OutCubic }
    }

    width: 560
    height: 112
    visible: presence > 0
    opacity: presence
    transform: Translate { y: (card.presence - 1) * 24 }

    function open() {
        Kodi.execute(player.hasVideo ? "ActivateWindow(fullscreenvideo)"
                     : player.hasGame ? "ActivateWindow(fullscreengame)"
                     : "ActivateWindow(visualisation)")
    }

    Keys.onReturnPressed: open()
    Keys.onEnterPressed: open()

    FrostedPanel {
        anchors.fill: parent
        backdrop: card.backdrop
        origin: Qt.point(card.x, card.y)
        tint: "#b80b1418"
        edge: 0
        radius: Style.radius
    }

    Rectangle {
        anchors.fill: parent
        anchors.margins: -4
        radius: Style.radius > 0 ? Style.radius + 4 : 0
        color: "transparent"
        border.color: Style.accent
        border.width: 3
        opacity: card.activeFocus ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Style.quick } }
    }

    Artwork {
        id: artwork

        x: 12
        y: 12
        width: 157
        height: 88
        shadow: 0
        source: card.episode ? card.art.thumb || card.art.landscape || card.art.fanart || ""
                             : card.art.landscape || card.art.fanart || card.art.thumb || card.art.poster || ""
        fallbackIcon: card.item ? Style.typeIcon(card.item.mediaType, card.art) : ""
        opacity: card.player.paused ? 0.6 : 1
        Behavior on opacity { NumberAnimation { duration: Style.quick } }
    }

    // Paused: two bars over the artwork.
    Row {
        anchors.centerIn: artwork
        spacing: 8
        opacity: card.player.paused ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Style.quick } }

        Rectangle { width: 9; height: 30; radius: Math.min(Style.radius, 2); color: Style.text }
        Rectangle { width: 9; height: 30; radius: Math.min(Style.radius, 2); color: Style.text }
    }

    Item {
        x: artwork.x + artwork.width + 18
        y: 12
        width: card.width - x - 18
        height: card.height - 24

        Text {
            id: kicker
            text: card.player.paused ? "PAUSED"
                  : !card.live ? "NOW PLAYING"
                  : card.behind <= 0 ? Kodi.localize(31081).toUpperCase()
                  : "\u2212" + (card.behind < 60000 ? Style.playTime(card.behind, 0) : Style.minutes(card.behind)).toUpperCase()
            font.family: Style.boldFont
            font.bold: true
            font.pixelSize: 16
            font.letterSpacing: 1.6
            color: card.player.paused ? Style.text : Style.accent
        }

        Text {
            anchors.right: parent.right
            anchors.baseline: kicker.baseline
            text: card.minutesLeft > 0 ? card.minutesLeft + " min left" : ""
            font.family: Style.font
            font.pixelSize: 19
            color: "#d8f0f0f0"
        }

        Text {
            y: 22
            width: parent.width
            text: card.live ? card.channel.title || card.channel.channelName
                  : !card.item ? ""
                  : card.episode && card.item.tvShowTitle ? card.item.tvShowTitle
                  : card.item.title || card.item.label || ""
            font.family: Style.font
            font.pixelSize: 26
            elide: Text.ElideRight
            color: Style.text
        }

        Text {
            y: 54
            width: parent.width
            text: {
                const it = card.item
                if (card.live)
                    return (card.channel.channelNumber + "  " + card.channel.channelName).trim()
                if (!it)
                    return ""
                if (card.episode)
                    return (it.season >= 0 && it.episode >= 0 ? "S" + it.season + " E" + it.episode + "  " : "") + it.title
                if (card.song)
                    return [it.artist, it.album].filter(part => part).join("  ·  ")
                return it.year > 0 ? String(it.year) : ""
            }
            font.family: Style.font
            font.pixelSize: 19
            elide: Text.ElideRight
            color: "#d8f0f0f0"
        }

        Rectangle {
            id: track
            anchors.bottom: parent.bottom
            width: parent.width
            height: 5
            radius: Math.min(Style.radius, height / 2)
            color: "#38ffffff"

            Rectangle {
                width: Math.round(track.width * card.done * 2) / 2
                height: parent.height
                radius: parent.radius
                color: card.player.paused ? Style.text : Style.accent
            }
        }
    }
}

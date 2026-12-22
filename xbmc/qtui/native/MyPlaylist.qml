/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The play queue (the video playlist and the music playlist): its items as
// rows on the left, the one playing marked, the focused one on the right
// with its plot. Kodi's window stays the controller: Enter plays the item,
// Delete and the context menu remove it, the context menu and the move keys
// move it, Play and Back are Kodi's. Left opens the options: the filter and
// the side menu's shuffle, repeat, save and clear.
FocusScope {
    id: win

    property bool open

    width: 1920
    height: 1080
    focus: true

    MediaWindow {
        id: media
    }

    InfoBool {
        id: music
        expression: "Window.IsActive(musicplaylist)"
    }

    readonly property int skip: media.count > 0 && media.get(0).isParentFolder ? 1 : 0
    readonly property int found: media.count - skip
    readonly property int current: Math.max(media.currentIndex, skip)

    property int totalSeconds: 0
    function addUp() {
        const level = media.level
        let total = 0
        for (let i = skip; level && i < media.count; ++i)
            total += level.get(i).duration
        totalSeconds = total
    }
    Component.onCompleted: addUp()
    Connections {
        target: media
        function onCountChanged() { win.addUp() }
        function onLevelChanged() { win.addUp() }
    }
    // a row's running time can arrive once it plays
    Connections {
        target: media.level
        function onDataChanged() { win.addUp() }
    }
    // as Kodi's Container.TotalTime
    function span(seconds) {
        const h = Math.floor(seconds / 3600)
        const m = Math.floor(seconds % 3600 / 60)
        const s = seconds % 60
        return h > 0 ? h + ":" + Style.pad(m, 2) + ":" + Style.pad(s, 2) : Style.pad(m, 2) + ":" + Style.pad(s, 2)
    }

    // a film's or a song's picture is its fanart, an episode's its still
    function wideArt(art, mediaType) {
        return mediaType === "episode" ? art.thumb || art.landscape || art.fanart || ""
                                       : art.landscape || art.fanart || art.thumb || ""
    }

    // Kodi's Play and move keys act only while its focus is on the
    // view: it goes back there from a side menu button once the options close.
    ControlState { id: view; controlId: media.view.id || 55 }
    readonly property bool astray: open && !options.open && found > 0 && !view.focused
    onAstrayChanged: if (astray) view.act("noop")

    ItemActions {
        media: media
        row: win.current
        enabled: win.activeFocus && !options.open && win.found > 0
        // delete
        clicks: [80]
    }

    ControlState { id: shuffle; controlId: 20 }
    ControlState { id: save; controlId: 21 }
    ControlState { id: clear; controlId: 22 }
    ControlState { id: repeat; controlId: 26 }

    readonly property var extraOptions: {
        const list = []
        if (shuffle.enabled)
            list.push({ label: Kodi.localize(191), value: Kodi.localize(shuffle.selected ? 107 : 106),
                        run: () => shuffle.act("select") })
        if (repeat.enabled)
            list.push({ label: Style.plainLabel(repeat.label), run: () => repeat.act("select") })
        if (save.enabled)
            list.push({ label: Kodi.localize(190), closes: true, run: () => save.act("select") })
        if (clear.enabled)
            list.push({ label: Kodi.localize(192), closes: true, run: () => clear.act("select") })
        return list
    }

    function move(to) {
        if (found > 0)
            media.currentIndex = Math.max(skip, Math.min(media.count - 1, to))
    }

    Keys.onPressed: event => {
        if (options.open) {
            event.accepted = false
            return
        }
        if (media.loading) {
            if (event.key === Qt.Key_Back)
                media.cancelLoad()
            event.accepted = [Qt.Key_Back, Qt.Key_Left, Qt.Key_Right, Qt.Key_Up, Qt.Key_Down,
                              Qt.Key_PageUp, Qt.Key_PageDown, Qt.Key_Home, Qt.Key_End,
                              Qt.Key_Return, Qt.Key_Enter, Qt.Key_Menu, Qt.Key_Info].includes(event.key)
            return
        }
        event.accepted = true
        switch (event.key) {
        case Qt.Key_Up: move(current - 1); break
        case Qt.Key_Down: move(current + 1); break
        case Qt.Key_PageUp: move(current - list.pageRows); break
        case Qt.Key_PageDown: move(current + list.pageRows); break
        case Qt.Key_Home: move(skip); break
        case Qt.Key_End: move(media.count - 1); break
        case Qt.Key_Left:
            if (!event.isAutoRepeat)
                options.open = true
            break
        case Qt.Key_Return:
        case Qt.Key_Enter:
            event.accepted = found > 0 && media.activate(current)
            break
        case Qt.Key_Menu:
            event.accepted = found > 0 && media.contextMenu(current)
            break
        case Qt.Key_Info:
            event.accepted = found > 0 && media.showInfo(current)
            break
        default:
            event.accepted = false
        }
    }

    TvBackdrop {
        anchors.fill: parent
    }

    Text {
        x: 80
        y: 22
        width: 1300
        elide: Text.ElideRight
        text: [Kodi.localize(music.value ? 2 : 3), Kodi.localize(13350),
               win.found > 0 ? String(win.found) : "", win.totalSeconds > 0 ? win.span(win.totalSeconds) : ""]
              .filter(s => s !== "").join("  ·  ")
        font.family: Style.font
        font.pixelSize: 26
        color: "#d8f0f0f0"
    }

    Text {
        anchors.right: parent.right
        anchors.rightMargin: 80
        y: 6
        text: visible ? Style.clockOf(Kodi.clock.now.getTime()) : ""
        font.family: Style.thinFont
        font.pixelSize: 64
        color: Style.text
    }

    ListView {
        id: list

        readonly property real rowHeight: 146
        readonly property int pageRows: Math.max(1, Math.floor(height / rowHeight) - 1)

        x: 80
        y: 120
        width: 1040
        height: rowHeight * 6
        clip: true
        interactive: false
        keyNavigationEnabled: false
        model: media.level
        currentIndex: media.currentIndex
        highlightRangeMode: ListView.ApplyRange
        preferredHighlightBegin: rowHeight
        preferredHighlightEnd: height - rowHeight
        highlightMoveDuration: Style.move

        delegate: Item {
            id: slot

            required property int index
            required property var model

            readonly property bool shown: index >= win.skip

            width: list.width
            height: shown ? list.rowHeight : 0
            visible: shown

            EpisodeRow {
                width: parent.width
                height: parent.height - 12
                index: slot.index
                label: slot.model.label
                title: slot.model.title
                tvShowTitle: slot.model.tvShowTitle
                art: ({ thumb: win.wideArt(slot.model.art, slot.model.mediaType) })
                season: slot.model.season
                episode: slot.model.episode
                duration: slot.model.duration
                rating: 0
                playCount: slot.model.playCount
                resumePercent: slot.model.resumePercent
                lit: slot.index === win.current && win.activeFocus && !options.open
                nextUp: slot.model.isPlaying
                mark: "PLAYING"
                seasonShown: true
                showShown: slot.model.tvShowTitle !== ""
                detail: slot.model.mediaType === "movie" && slot.model.year > 0 ? String(slot.model.year) : ""
                icon: Style.typeIcon(slot.model.mediaType || "video", slot.model.art)
            }
        }
    }

    Item {
        id: detail

        readonly property var item: media.current
        readonly property bool episode: item.mediaType === "episode"

        x: 1200
        y: 120
        width: 640
        height: 880
        visible: win.found > 0

        Artwork {
            id: picture
            width: 640
            height: 360
            source: detail.item.art ? win.wideArt(detail.item.art, detail.item.mediaType) : ""
            fallbackIcon: Style.typeIcon(detail.item.mediaType || "video", detail.item.art)
            progress: detail.item.resumePercent > 0 ? detail.item.resumePercent / 100 : -1
        }

        Column {
            y: picture.height + 32
            width: parent.width
            spacing: 10

            Text {
                width: parent.width
                text: Style.plainLabel(detail.item.title || detail.item.label || "")
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 40
                color: Style.text
            }
            Text {
                width: parent.width
                visible: text !== ""
                text: {
                    const it = detail.item
                    const running = it.duration > 0 ? Style.minutes(it.duration * 1000) : ""
                    if (detail.episode)
                        return [it.tvShowTitle, it.season >= 0 && it.episode >= 0 ? "S" + it.season + " E" + it.episode : "",
                                running].filter(s => s).join("  ·  ")
                    return [it.year > 0 ? String(it.year) : "", running].filter(s => s).join("  ·  ")
                }
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 24
                color: Style.dimText
            }
            Item { width: 1; height: 6 }
            Text {
                width: parent.width
                visible: text !== ""
                text: detail.item.plot || ""
                wrapMode: Text.WordWrap
                maximumLineCount: 9
                elide: Text.ElideRight
                lineHeight: 1.15
                font.family: Style.font
                font.pixelSize: 24
                color: Style.dimText
            }
        }
    }

    Text {
        visible: win.found === 0 && !media.loading
        x: 80
        y: 160
        width: 1000
        wrapMode: Text.WordWrap
        text: Kodi.localize(504)
        font.family: Style.font
        font.pixelSize: 33
        color: Style.text
    }

    MediaOptions {
        id: options

        anchors.fill: parent
        focus: open
        media: media
        searchable: false
        extra: win.extraOptions
    }
}

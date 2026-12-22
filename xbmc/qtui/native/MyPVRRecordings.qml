/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// Recordings, TV's and radio's: Kodi's folders by title and the recordings
// in them, the focused one on the right. Back goes up a folder, as in Kodi.
// Up from the first row goes to the header.
FocusScope {
    id: win

    property bool open

    readonly property bool radio: kodiWindowId === 10706
    readonly property bool inFolder: media.path.replace(/\?.*/, "").replace(/\/$/, "").split("/").length > 5
    readonly property int headerIndex: header.items.findIndex(item => item.id === "recordings")

    // nothing to list: the header has the focus
    property int headerFocus: -1
    // the header's tabs can come after the directory
    onHeaderIndexChanged: if (media.count === 0 && headerFocus < 0) headerFocus = headerIndex

    readonly property string counts: {
        let total = 0, watched = 0
        for (let i = 0; i < media.count; ++i) {
            const row = media.get(i)
            if (row.isFolder) {
                total += row.totalEpisodes
                watched += row.watchedEpisodes
            } else {
                ++total
                if (row.playCount > 0)
                    ++watched
            }
        }
        return total + (total === 1 ? " recording" : " recordings") +
               (total > 0 ? " · " + (total - watched) + " unwatched" : "")
    }

    MediaWindow {
        id: media
        onDirectoryChanged: win.headerFocus = media.count > 0 ? -1 : win.headerIndex
    }
    TvModel {
        id: tv
        radio: win.radio
    }

    ItemActions {
        media: media
        row: media.currentIndex
        enabled: win.activeFocus && win.headerFocus < 0 && media.count > 0
        // delete
        clicks: [80]
    }

    Keys.onPressed: event => {
        event.accepted = true
        if (headerFocus >= 0) {
            switch (event.key) {
            case Qt.Key_Left: headerFocus = Math.max(headerFocus - 1, 0); break
            case Qt.Key_Right: headerFocus = Math.min(headerFocus + 1, header.count - 1); break
            case Qt.Key_Down: if (media.count > 0) headerFocus = -1; break
            case Qt.Key_Back: if (media.count > 0) headerFocus = -1; else event.accepted = false; break
            case Qt.Key_Return: case Qt.Key_Enter: header.activate(headerFocus); break
            default: event.accepted = false
            }
            return
        }
        switch (event.key) {
        case Qt.Key_Up:
            if (media.currentIndex <= 0 && !event.isAutoRepeat)
                headerFocus = headerIndex
            else
                list.step(-1)
            break
        case Qt.Key_Down: list.step(1); break
        case Qt.Key_PageUp: list.step(-7); break
        case Qt.Key_PageDown: list.step(7); break
        case Qt.Key_Home: list.step(-media.count); break
        case Qt.Key_End: list.step(media.count); break
        case Qt.Key_Return: case Qt.Key_Enter: media.activate(media.currentIndex); break
        case Qt.Key_Info: media.showInfo(media.currentIndex); break
        case Qt.Key_Menu: media.contextMenu(media.currentIndex); break
        case Qt.Key_MediaPlay: event.accepted = media.count > 0 && media.play(media.currentIndex); break
        default: event.accepted = false
        }
    }

    TvBackdrop {
        anchors.fill: parent
    }

    TvHeader {
        id: header
        x: 80
        y: 14
        current: "recordings"
        radio: win.radio
        recordings: tv.recordings
        timers: tv.timers
        focused: win.headerFocus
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

    // What the list holds; in a folder, the folder's name
    Text {
        visible: media.count > 0
        x: 80
        y: 112
        text: (win.inFolder ? media.label + " · " : "") + win.counts
        font.family: Style.font
        font.pixelSize: 26
        color: Style.dimText
    }

    PvrList {
        id: list
        x: 80
        y: 184
        media: media
        focused: win.headerFocus < 0
    }

    Text {
        visible: media.count === 0 && !media.loading
        x: 80
        y: 240
        width: 1000
        wrapMode: Text.WordWrap
        lineHeight: 1.2
        text: "No recordings yet. Record a programme from the guide, or set a timer rule to record a series."
        font.family: Style.font
        font.pixelSize: 33
        color: Style.text
    }
}

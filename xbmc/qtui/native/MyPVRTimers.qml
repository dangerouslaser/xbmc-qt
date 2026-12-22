/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// Timers and timer rules, TV's and radio's: Kodi's timers window draws both.
// Timers come under a heading for each day; a rule is a folder of the timers
// it scheduled, Enter opens it. Kodi's "Add timer..." row is a button on the
// line under the header. Up from the first row goes to the line, and from
// there to the header.
FocusScope {
    id: win

    property bool open

    readonly property bool rules: kodiWindowId === 10710 || kodiWindowId === 10711
    readonly property bool radio: kodiWindowId === 10708 || kodiWindowId === 10711
    readonly property string addPath: "pvr://timers/addtimer/"
    // a rule's timers, not the window's root
    readonly property bool inRule: /\/rules\/[^?]/.test(media.path)

    // Kodi's "Add timer..." comes first (it sorts to the top)
    readonly property int skip: media.count > 0 && media.get(0).path === addPath ? 1 : 0
    readonly property int found: media.count - skip

    // the line under the header has the focus; else the list or the header
    property bool lineFocus: found === 0
    property int headerFocus: -1

    readonly property string counts: {
        let n = 0, recording = 0, conflict = 0, off = 0
        for (let i = skip; i < media.count; ++i) {
            const row = media.get(i)
            ++n
            if (row.timerState === "recording") ++recording
            else if (row.timerState === "conflict") ++conflict
            else if (row.timerState === "disabled") ++off
        }
        return [n + (rules && !inRule ? (n === 1 ? " rule" : " rules") : (n === 1 ? " timer" : " timers")),
                recording ? recording + " recording now" : "",
                conflict ? conflict + (conflict === 1 ? " conflict" : " conflicts") : "",
                off ? off + " off" : ""].filter(s => s).join(" · ")
    }

    function offKodiRows() {
        if (found > 0 && media.currentIndex < skip)
            media.currentIndex = skip
    }

    MediaWindow {
        id: media
        // Kodi selects its own row too
        onCurrentIndexChanged: win.offKodiRows()
        onCountChanged: win.offKodiRows()
        onDirectoryChanged: {
            win.offKodiRows()
            if (win.headerFocus < 0)
                win.lineFocus = win.found === 0 && win.skip > 0
        }
    }
    TvModel {
        id: tv
        radio: win.radio
    }

    ItemActions {
        media: media
        row: media.currentIndex
        enabled: win.activeFocus && win.headerFocus < 0 && !win.lineFocus && win.found > 0
        // delete
        clicks: [80]
    }

    Keys.onPressed: event => {
        event.accepted = true
        if (headerFocus >= 0) {
            switch (event.key) {
            case Qt.Key_Left: headerFocus = Math.max(headerFocus - 1, 0); break
            case Qt.Key_Right: headerFocus = Math.min(headerFocus + 1, header.count - 1); break
            case Qt.Key_Down:
                if (skip > 0 || found > 0) {
                    headerFocus = -1
                    lineFocus = skip > 0
                }
                break
            case Qt.Key_Back: if (skip > 0 || found > 0) headerFocus = -1; else event.accepted = false; break
            case Qt.Key_Return: case Qt.Key_Enter: header.activate(headerFocus); break
            default: event.accepted = false
            }
            return
        }
        if (lineFocus) {
            switch (event.key) {
            case Qt.Key_Up: headerFocus = header.items.findIndex(item => item.id === (rules ? "rules" : "timers")); break
            case Qt.Key_Down: if (found > 0) lineFocus = false; break
            case Qt.Key_Return: case Qt.Key_Enter: media.activate(0); break
            default: event.accepted = false
            }
            return
        }
        switch (event.key) {
        case Qt.Key_Up:
            if (media.currentIndex <= skip && !event.isAutoRepeat) {
                if (skip > 0)
                    lineFocus = true
                else
                    headerFocus = header.items.findIndex(item => item.id === (rules ? "rules" : "timers"))
            } else {
                list.step(-1)
            }
            break
        case Qt.Key_Down: list.step(1); break
        case Qt.Key_PageUp: list.step(-6); break
        case Qt.Key_PageDown: list.step(6); break
        case Qt.Key_Home: list.step(-media.count); break
        case Qt.Key_End: list.step(media.count); break
        case Qt.Key_Return: case Qt.Key_Enter: media.activate(media.currentIndex); break
        case Qt.Key_Info: media.showInfo(media.currentIndex); break
        case Qt.Key_Menu: media.contextMenu(media.currentIndex); break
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
        current: win.rules ? "rules" : "timers"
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

    // Kodi's "Add timer...", and what the list holds; in a rule, the rule's name
    Row {
        x: 80
        y: 96
        height: 64
        spacing: 32
        Rectangle {
            id: add
            readonly property bool lit: win.lineFocus && win.headerFocus < 0
            visible: win.skip > 0
            width: addLabel.width + 40
            height: 52
            anchors.verticalCenter: parent.verticalCenter
            color: lit ? Style.accent : "transparent"
            border.width: lit ? 0 : 2
            border.color: "#40ffffff"
            Text {
                id: addLabel
                x: 20
                anchors.verticalCenter: parent.verticalCenter
                text: win.skip > 0 ? media.get(0).label : ""
                font.family: Style.font
                font.pixelSize: 24
                color: Style.text
            }
        }
        Text {
            visible: win.found > 0
            anchors.verticalCenter: parent.verticalCenter
            text: (win.inRule ? media.label + " · " : "") + win.counts
            font.family: Style.font
            font.pixelSize: 26
            color: Style.dimText
        }
    }

    PvrList {
        id: list
        x: 80
        y: 184
        media: media
        skip: win.skip
        dayHeadings: !win.rules || win.inRule
        focused: !win.lineFocus && win.headerFocus < 0
    }

    Text {
        visible: win.found === 0 && !media.loading
        x: 80
        y: 240
        width: 1000
        wrapMode: Text.WordWrap
        lineHeight: 1.2
        text: win.rules ? "No timer rules. A rule records a programme every time it is on, or only its new episodes."
                        : "Nothing is set to record. Timers are set from the guide, a channel's programme or a search."
        font.family: Style.font
        font.pixelSize: 33
        color: Style.text
    }
}

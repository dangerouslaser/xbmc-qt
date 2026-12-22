/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The guide search, TV's and radio's: the search's term and options on the
// line under the header, the programmes found, and the focused one. Kodi's
// own entries ("New search...", "Saved searches") are that line's buttons.
// Up from the first row goes to the line, and from there to the header.
FocusScope {
    id: win

    property bool open

    readonly property bool radio: kodiWindowId === 10709
    readonly property string dialogPath: "pvr://search/search_dialog"
    readonly property string savedPath: "pvr://search/" + (radio ? "radio" : "tv") + "/savedsearches/"
    readonly property bool inSaved: media.path.startsWith(savedPath)

    // Kodi's entries come first (they sort to the top)
    readonly property int skip: {
        let n = 0
        while (n < media.count && [dialogPath, savedPath].indexOf(media.get(n).path) >= 0)
            ++n
        return n
    }
    readonly property int found: media.count - skip

    readonly property bool searched: media.properties.searchterm !== undefined
    readonly property string term: media.properties.searchterm || ""
    // the options shown; before the first search, chosen here for it
    property int chosen: -1
    readonly property int options: chosen >= 0 ? chosen : Number(media.properties.searchoptions || 0)

    // -1 the list; else an index of line.items
    property int lineFocus: found > 0 ? -1 : 0
    property int headerFocus: -1

    function search(text, options) {
        chosen = searched ? -1 : options
        media.searchGuide(text, options)
    }
    function toggle(bit) {
        const options = win.options ^ bit
        if (searched)
            search(term, options)
        else
            chosen = options
    }
    function offKodiRows() {
        if (found > 0 && media.currentIndex < skip)
            media.currentIndex = skip
    }
    function kodiRow(path) {
        for (let i = 0; i < skip; ++i)
            if (media.get(i).path === path)
                return i
        return -1
    }
    function activateLine(index) {
        const item = line.items[index]
        if (item.bit)
            toggle(item.bit)
        else if (item.id === "term")
            search("", options)
        else if (item.id === "more" && kodiRow(dialogPath) >= 0)
            media.activate(kodiRow(dialogPath))
        else if (item.id === "saved" && kodiRow(savedPath) >= 0)
            media.activate(kodiRow(savedPath))
    }

    MediaWindow {
        id: media
        // Kodi selects its own rows too
        onCurrentIndexChanged: win.offKodiRows()
        onCountChanged: win.offKodiRows()
        onDirectoryChanged: {
            win.chosen = -1
            win.offKodiRows()
            // an option searched again keeps the focus
            if (win.headerFocus < 0 && !(win.lineFocus >= 0 && line.items[win.lineFocus].bit))
                win.lineFocus = win.found > 0 ? -1 : 0
        }
    }
    TvModel {
        id: tv
        radio: win.radio
    }

    ItemActions {
        media: media
        row: media.currentIndex
        enabled: win.activeFocus && win.headerFocus < 0 && win.lineFocus < 0 && win.found > 0
        // record
        clicks: [170]
    }

    Keys.onPressed: event => {
        event.accepted = true
        if (headerFocus >= 0) {
            switch (event.key) {
            case Qt.Key_Left: headerFocus = Math.max(headerFocus - 1, 0); break
            case Qt.Key_Right: headerFocus = Math.min(headerFocus + 1, header.count - 1); break
            case Qt.Key_Down: headerFocus = -1; lineFocus = 0; break
            case Qt.Key_Back: headerFocus = -1; break
            case Qt.Key_Return: case Qt.Key_Enter: header.activate(headerFocus); break
            default: event.accepted = false
            }
            return
        }
        if (lineFocus >= 0) {
            switch (event.key) {
            case Qt.Key_Left: lineFocus = Math.max(lineFocus - 1, 0); break
            case Qt.Key_Right: lineFocus = Math.min(lineFocus + 1, line.items.length - 1); break
            case Qt.Key_Up: headerFocus = header.items.findIndex(item => item.id === "search"); lineFocus = 0; break
            case Qt.Key_Down: if (found > 0) lineFocus = -1; break
            case Qt.Key_Return: case Qt.Key_Enter: activateLine(lineFocus); break
            default: event.accepted = false
            }
            return
        }
        switch (event.key) {
        case Qt.Key_Up:
            if (media.currentIndex <= skip && !event.isAutoRepeat)
                lineFocus = 0
            else
                results.step(-1)
            break
        case Qt.Key_Down: results.step(1); break
        case Qt.Key_PageUp: results.step(-7); break
        case Qt.Key_PageDown: results.step(7); break
        case Qt.Key_Home: results.step(-media.count); break
        case Qt.Key_End: results.step(media.count); break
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
        current: "search"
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

    // The search: its term, its options, and Kodi's full dialog and saved searches
    Row {
        id: line
        readonly property var items: [
            { id: "term" },
            { id: "description", label: Kodi.localize(19134), bit: MediaWindow.SearchDescription },
            { id: "finished", label: Kodi.localize(19339), bit: MediaWindow.SearchIgnoreFinished },
        ].concat(tv.recordings ? [{ id: "recordings", label: Kodi.localize(19125), bit: MediaWindow.SearchIgnoreRecordings }] : [])
         .concat([{ id: "more", label: Kodi.localize(22082) }, { id: "saved", label: Kodi.localize(19337) }])
        // the term takes what the chips leave of the line
        readonly property real fieldWidth: {
            let rest = 1760
            for (let i = 1; i < items.length; ++i)
                rest -= Math.ceil(chipFont.advanceWidth(items[i].label)) + 40 + spacing
            return Math.max(360, rest)
        }

        x: 80
        y: 96
        spacing: 16
        visible: !win.inSaved

        Repeater {
            model: line.items
            Rectangle {
                id: chip
                required property int index
                required property var modelData
                readonly property bool lit: win.lineFocus === index && win.headerFocus < 0
                readonly property bool on: modelData.bit ? (win.options & modelData.bit) !== 0 : false
                readonly property bool field: modelData.id === "term"
                width: field ? line.fieldWidth : label.width + 40
                height: field ? 64 : 52
                // not by parent: a chip still being made when the items change is let go of and has none
                y: (line.height - height) / 2
                // filled as the header's group, outlined when off
                color: lit ? Style.accent : field ? "#30ffffff" : on ? "#40ffffff" : "transparent"
                border.width: field || on || lit ? 0 : 2
                border.color: "#40ffffff"
                Rectangle {
                    visible: chip.field && !chip.lit
                    width: 4
                    height: parent.height
                    color: Style.accent
                }
                Text {
                    id: label
                    x: chip.field ? 28 : 20
                    width: chip.field ? parent.width - 56 : implicitWidth
                    anchors.verticalCenter: parent.verticalCenter
                    text: chip.field ? (win.term || Kodi.localize(19142)) : chip.modelData.label
                    elide: Text.ElideRight
                    font.family: Style.font
                    font.pixelSize: chip.field ? 30 : 24
                    color: chip.lit || chip.on || (chip.field && win.term) || !chip.modelData.bit && !chip.field
                           ? Style.text : Style.dimText
                }
            }
        }
    }

    FontMetrics {
        id: chipFont
        font.family: Style.font
        font.pixelSize: 24
    }

    PvrList {
        id: results
        x: 80
        y: 184
        media: media
        skip: win.skip
        focused: win.lineFocus < 0 && win.headerFocus < 0
    }

    // No results, or no search yet; no saved searches is an empty folder, as Kodi's
    Text {
        visible: win.found === 0 && !media.loading && !win.inSaved
        x: 80
        y: 240
        width: 1000
        wrapMode: Text.WordWrap
        lineHeight: 1.2
        text: win.searched ? Kodi.localize(284) : "Search the guide's programmes by title, or by title and plot."
        font.family: Style.font
        font.pixelSize: 33
        color: Style.text
    }
}

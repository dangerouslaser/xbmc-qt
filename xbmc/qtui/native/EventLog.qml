/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The event log: the events as rows on the left, newest first as Kodi sorts
// them, the focused one on the right with its whole description. Kodi's
// window stays the controller: Enter runs an event that can run, the
// context menu (Remove) is Kodi's. Left opens the options: the sort, the
// filter and the side menu's buttons (the level, whether higher levels show,
// clear, the logging settings).
FocusScope {
    id: win

    property bool open

    width: 1920
    height: 1080
    focus: true

    MediaWindow {
        id: media
    }

    readonly property int skip: media.count > 0 && media.get(0).isParentFolder ? 1 : 0
    readonly property int found: media.count - skip
    readonly property int current: Math.max(media.currentIndex, skip)
    readonly property var focusedRow: found > 0 ? media.get(current) : null

    function info(row, label) {
        const level = media.level
        return level && level.infoRevision >= 0 ? level.infoLater(row, label) : ""
    }

    function move(to) {
        if (found > 0)
            media.currentIndex = Math.max(skip, Math.min(media.count - 1, to))
    }

    // Event.Level, as Kodi writes it, to its name and colour
    function levelName(level) {
        return Kodi.localize({ basic: 14115, information: 14116, warning: 14117, error: 14118 }[level] || 14116)
    }
    function levelColor(level) {
        return level === "error" ? "#ec5f4f" : level === "warning" ? "#f0a83a" : Style.dimText
    }
    function levelIcon(level) {
        return level === "error" ? "DefaultIconError.png"
             : level === "warning" ? "DefaultIconWarning.png" : "DefaultIconInfo.png"
    }

    ControlState { id: clearButton; controlId: 20 }
    ControlState { id: levelButton; controlId: 21 }
    ControlState { id: higherLevels; controlId: 22 }
    ControlState { id: settingsButton; controlId: 501 }

    readonly property var extraOptions: {
        const list = [{ label: Style.plainLabel(levelButton.label), run: () => levelButton.act("select") }]
        if (higherLevels.enabled)
            list.push({ label: Kodi.localize(14120), value: Kodi.localize(higherLevels.selected ? 107 : 106),
                        run: () => higherLevels.act("select") })
        if (clearButton.enabled)
            list.push({ label: Kodi.localize(192), closes: true, run: () => clearButton.act("select") })
        list.push({ label: Kodi.localize(5), closes: true, run: () => settingsButton.act("select") })
        return list
    }

    // Kodi's focus goes back to its view from a side menu button once the options close
    ControlState { id: view; controlId: media.view.id || -1 }
    readonly property bool astray: open && !options.open && found > 0 && !view.focused
    onAstrayChanged: if (astray) view.act("noop")

    ItemActions {
        media: media
        row: win.current
        enabled: win.activeFocus && !options.open && win.found > 0
        // delete
        clicks: [80]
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
                              Qt.Key_Return, Qt.Key_Enter, Qt.Key_Menu].includes(event.key)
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
        text: [Kodi.localize(14111), Style.plainLabel(levelButton.label), win.found > 0 ? String(win.found) : ""]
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

        readonly property real rowHeight: 104
        readonly property int pageRows: Math.max(1, Math.floor(height / rowHeight) - 1)

        x: 80
        y: 120
        width: 1040
        height: rowHeight * 8
        clip: true
        interactive: false
        keyNavigationEnabled: false
        model: media.level
        currentIndex: media.currentIndex
        highlightFollowsCurrentItem: false
        onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)

        delegate: Item {
            id: row

            required property int index
            required property var model

            readonly property bool shown: index >= win.skip
            readonly property bool lit: index === win.current && win.activeFocus && !options.open
            readonly property string level: shown ? win.info(index, "ListItem.Property(Event.Level)") : ""
            readonly property string description: shown ? win.info(index, "ListItem.Property(Event.Description)") : ""

            width: list.width
            height: shown ? list.rowHeight : 0
            visible: shown

            Rectangle {
                anchors.fill: parent
                anchors.bottomMargin: 8
                color: row.lit ? Style.accent : "transparent"
            }
            // warnings and errors marked at the edge
            Rectangle {
                width: 6
                height: parent.height - 8
                visible: row.level === "warning" || row.level === "error"
                color: win.levelColor(row.level)
            }

            Artwork {
                x: 18
                y: 6
                width: 84
                height: 84
                source: row.model.art.icon || row.model.art.thumb || ""
                fallbackIcon: win.levelIcon(row.level)
                fill: row.lit ? "#26000000" : "#26ffffff"
            }

            Text {
                id: name
                x: 126
                y: row.description !== "" ? 10 : 27
                width: parent.width - x - when.implicitWidth - 48
                text: Style.plainLabel(row.model.label)
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 30
                color: Style.text
            }
            Text {
                x: 126
                y: 52
                width: parent.width - x - 24
                text: Style.plainLabel(row.description)
                elide: Text.ElideRight
                maximumLineCount: 1
                font.family: Style.font
                font.pixelSize: 22
                color: row.lit ? Style.text : Style.dimText
            }
            Text {
                id: when
                anchors.right: parent.right
                anchors.rightMargin: 24
                anchors.verticalCenter: name.verticalCenter
                text: row.model.label2
                font.family: Style.font
                font.pixelSize: 22
                color: row.lit ? Style.text : Style.dimText
            }
        }
    }

    Item {
        id: detail

        readonly property var row: win.focusedRow
        readonly property int at: win.current
        readonly property string level: row ? win.info(at, "ListItem.Property(Event.Level)") : ""
        readonly property string description: row ? win.info(at, "ListItem.Property(Event.Description)") : ""

        x: 1200
        y: 120
        width: 640
        height: 880
        visible: row !== null

        Artwork {
            id: picture
            width: 300
            height: 300
            source: detail.row ? detail.row.art.icon || detail.row.art.thumb || "" : ""
            fallbackIcon: win.levelIcon(detail.level)
        }

        Column {
            y: picture.height + 32
            width: parent.width
            spacing: 10

            Text {
                width: parent.width
                text: detail.row ? Style.plainLabel(detail.row.label) : ""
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
                text: detail.row ? detail.row.label2 : ""
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 24
                color: Style.dimText
            }
            Text {
                visible: detail.level !== ""
                text: win.levelName(detail.level)
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 20
                font.capitalization: Font.AllUppercase
                font.letterSpacing: 1.5
                color: detail.level === "warning" || detail.level === "error" ? win.levelColor(detail.level) : Style.text
            }
            Item { width: 1; height: 6 }
            Text {
                width: parent.width
                visible: text !== ""
                text: Style.plainLabel(detail.description)
                wrapMode: Text.WordWrap
                maximumLineCount: 12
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

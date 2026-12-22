/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The add-on browser: its categories and add-ons as rows on the left, the
// focused one on the right with its version, author, state and
// description. Kodi's window stays the controller: Enter opens a folder or
// an add-on's information, the context menu is Kodi's, Back goes up. Left
// from the list opens the options: the sort, the filter, and the side
// menu's own buttons (hide foreign and incompatible add-ons in a
// repository, check for updates, the add-on settings).
FocusScope {
    id: win

    property bool open

    width: 1920
    height: 1080
    focus: true

    MediaWindow {
        id: media
    }

    // Kodi's ".." row, when it lists one, is not shown: Back goes up.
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

    ControlState { id: settingsButton; controlId: 5 }
    ControlState { id: foreignFilter; controlId: 7 }
    ControlState { id: brokenFilter; controlId: 8 }
    ControlState { id: updatesButton; controlId: 9 }
    WindowProperty {
        id: updated
        window: "addonbrowser"
        name: "Updated"
    }

    function yesNo(on) {
        return Kodi.localize(on ? 107 : 106)
    }
    // The filters only count in a repository's lists, where Kodi enables them.
    readonly property var extraOptions: {
        const list = []
        if (foreignFilter.enabled)
            list.push({ label: Kodi.localize(25001), value: yesNo(foreignFilter.selected),
                        run: () => foreignFilter.act("select") })
        if (brokenFilter.enabled)
            list.push({ label: Kodi.localize(24999), value: yesNo(brokenFilter.selected),
                        run: () => brokenFilter.act("select") })
        list.push({ label: Kodi.localize(24034), closes: true, run: () => updatesButton.act("select") })
        list.push({ label: Kodi.localize(10004), closes: true, run: () => settingsButton.act("select") })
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
    }

    Keys.onPressed: event => {
        if (options.open) {
            event.accepted = false
            return
        }
        // While a folder loads, Back cancels it and the moves wait for it.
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
        text: Kodi.localize(24001)
              + (media.path !== "addons://" && media.label !== "" ? "  ·  " + Style.plainLabel(media.label) : "")
              + (win.found > 0 ? "  ·  " + win.found : "")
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
            readonly property bool addon: !model.isFolder
            readonly property string addonStatus: addon ? win.info(index, "ListItem.Property(Addon.Status)") : ""
            // enabled, as most are, goes without saying in the list
            readonly property string status: addonStatus !== Kodi.localize(305) ? addonStatus : ""
            readonly property string summary: addon ? win.info(index, "ListItem.AddonSummary") : model.label2

            width: list.width
            height: shown ? list.rowHeight : 0
            visible: shown

            Rectangle {
                anchors.fill: parent
                anchors.bottomMargin: 8
                color: row.lit ? Style.accent : "transparent"
            }

            Artwork {
                x: 12
                y: 6
                width: 84
                height: 84
                source: row.model.art.thumb || row.model.art.icon || ""
                fallbackIcon: "DefaultAddon.png"
                fill: row.lit ? "#26000000" : "#26ffffff"
            }

            Text {
                id: name
                x: 120
                // alone, in the middle of the row
                y: row.summary !== "" ? 10 : 27
                width: parent.width - x - (statusText.visible ? statusText.implicitWidth + 40 : 24)
                text: Style.plainLabel(row.model.label)
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 30
                color: Style.text
            }
            Text {
                x: 120
                y: 52
                width: parent.width - x - 24
                text: Style.plainLabel(row.summary)
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 22
                color: row.lit ? Style.text : Style.dimText
            }
            Text {
                id: statusText
                anchors.right: parent.right
                anchors.rightMargin: 24
                anchors.verticalCenter: name.verticalCenter
                visible: text !== ""
                text: row.status
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 20
                font.capitalization: Font.AllUppercase
                font.letterSpacing: 1.5
                color: row.lit ? Style.text
                       : row.status === Kodi.localize(24068) ? Style.accent
                       : row.status === Kodi.localize(24023) ? Style.dimText
                       : "#f0a83a"
            }
        }
    }

    // The focused row: an add-on's details, or a category's picture.
    Item {
        id: detail

        readonly property var row: win.focusedRow
        readonly property bool addon: row !== null && !row.isFolder
        readonly property int at: win.current
        readonly property string version: addon ? win.info(at, "ListItem.AddonVersion") : ""
        readonly property string creator: addon ? win.info(at, "ListItem.AddonCreator") : ""
        readonly property string status: addon ? win.info(at, "ListItem.Property(Addon.Status)") : ""
        readonly property string lifecycle: addon ? win.info(at, "ListItem.AddonLifecycleDesc") : ""
        readonly property string summary: addon ? win.info(at, "ListItem.AddonSummary") : ""
        readonly property string description: addon ? win.info(at, "ListItem.AddonDescription") : ""

        x: 1200
        y: 120
        width: 640
        height: 880
        visible: row !== null

        Artwork {
            id: picture
            width: 300
            height: 300
            source: detail.row ? detail.row.art.thumb || detail.row.art.icon || "" : ""
            fallbackIcon: "DefaultAddon.png"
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
                text: [detail.version, detail.creator].filter(s => s !== "").join("  ·  ")
                      || (detail.addon ? "" : Style.plainLabel(detail.row ? detail.row.label2 : ""))
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 24
                color: Style.dimText
            }
            Text {
                visible: text !== ""
                text: detail.status
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 20
                font.capitalization: Font.AllUppercase
                font.letterSpacing: 1.5
                color: detail.status === Kodi.localize(24068) ? Style.accent : Style.text
            }
            // deprecated or broken, in the add-on's words
            Text {
                width: parent.width
                visible: text !== ""
                text: Style.plainLabel(detail.lifecycle)
                wrapMode: Text.WordWrap
                maximumLineCount: 3
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 24
                color: "#f0a83a"
            }
            Item { width: 1; height: 6 }
            Text {
                width: parent.width
                visible: text !== ""
                text: Style.plainLabel(detail.summary)
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                elide: Text.ElideRight
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 26
                color: Style.text
            }
            Text {
                width: parent.width
                visible: text !== ""
                text: Style.plainLabel(detail.description)
                wrapMode: Text.WordWrap
                maximumLineCount: 7
                elide: Text.ElideRight
                lineHeight: 1.15
                font.family: Style.font
                font.pixelSize: 24
                color: Style.dimText
            }
        }
    }

    Text {
        x: 80
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 28
        visible: updated.value !== ""
        text: Kodi.localize(31069) + "  " + updated.value
        font.family: Style.font
        font.pixelSize: 22
        color: Style.dimText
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

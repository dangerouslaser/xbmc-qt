/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// A media window's options in a blade from the left, as Estuary's side menu
// has them: the view, the sort and its order, the watched mode, search and
// filter. The wall stays in sight to its right and rearranges as they change.
FocusScope {
    id: blade

    property MediaWindow media
    property Item backdrop
    // [{ name, id }]: the views to switch between, id the skin view each sets
    property var views: []
    property string viewName
    // Search is the side menu's button 8, which the add-on browser uses for a filter of its own.
    property bool searchable: true
    // [{ label, value, run, closes }]: the window's own options, after these
    property var extra: []
    property bool open: false

    readonly property real panelWidth: 520
    property real shown: open ? 1 : 0
    Behavior on shown { NumberAnimation { duration: Style.move; easing.type: Easing.OutCubic } }

    visible: shown > 0
    enabled: open

    property bool sorting: false
    property int current: 0
    onOpenChanged: {
        sorting = false
        current = 0
    }

    readonly property var rows: {
        const list = []
        if (views.length > 1)
            list.push({ kind: "view", label: Kodi.localize(629), value: viewName })
        if (media.sorts.length > 1) {
            list.push({ kind: "sort", label: Kodi.localize(31022), value: media.sorts[media.sort] || "" })
            if (sorting) {
                for (let i = 0; i < media.sorts.length; ++i)
                    list.push({ kind: "sortBy", label: media.sorts[i], value: "", index: i })
            }
        }
        if (media.order !== "")
            list.push({ kind: "order", label: Kodi.localize(31032),
                        value: Kodi.localize(media.order === "ascending" ? 584 : 585) })
        if (media.watched !== "")
            list.push({ kind: "watched", label: media.watched, value: String(media.count) })
        if (searchable)
            list.push({ kind: "search", label: Kodi.localize(137), value: "" })
        list.push({ kind: "filter", label: Kodi.localize(587), value: media.filter })
        for (let i = 0; i < extra.length; ++i)
            list.push({ kind: "extra", label: extra[i].label, value: extra[i].value || "", index: i })
        return list
    }

    function activate(row) {
        switch (row.kind) {
        case "view": {
            const at = views.findIndex(v => v.name === viewName)
            media.setView(views[(at + 1) % views.length].id)
            break
        }
        case "sort":
            sorting = !sorting
            if (sorting)
                current += 1 + Math.max(0, media.sort)
            break
        case "sortBy":
            media.setSort(row.index)
            sorting = false
            current = rows.findIndex(r => r.kind === "sort")
            break
        case "order":
            media.toggleOrder()
            break
        case "watched":
            media.nextWatched()
            break
        case "search":
            open = false
            media.search()
            break
        case "filter":
            open = false
            media.openFilter()
            break
        case "extra":
            if (extra[row.index].closes)
                open = false
            extra[row.index].run()
            break
        }
    }

    Keys.onPressed: event => {
        event.accepted = true
        const row = rows[current]
        switch (event.key) {
        case Qt.Key_Up:
            current = Math.max(0, current - 1)
            break
        case Qt.Key_Down:
            current = Math.min(rows.length - 1, current + 1)
            break
        case Qt.Key_Home:
        case Qt.Key_PageUp:
            current = 0
            break
        case Qt.Key_End:
        case Qt.Key_PageDown:
            current = rows.length - 1
            break
        // the wall's, which it does not take while the blade is open
        case Qt.Key_Info:
        case Qt.Key_MediaPlay:
            break
        case Qt.Key_Return:
        case Qt.Key_Enter:
            if (row)
                activate(row)
            break
        case Qt.Key_Right:
            if (row && row.kind !== "search" && row.kind !== "filter" && !(row.kind === "sort" && sorting)
                    && !(row.kind === "extra" && extra[row.index].closes)) {
                // a call into Kodi waits outside a rendezvous: Kodi delivers the key again
                if (Kodi.answeringEarly && row.kind !== "sort") {
                    event.accepted = false
                    break
                }
                activate(row)
            }
            break
        case Qt.Key_Left:
        case Qt.Key_Back:
        case Qt.Key_Escape:
        case Qt.Key_Menu:
            if (sorting) {
                sorting = false
                current = rows.findIndex(r => r.kind === "sort")
            } else {
                open = false
            }
            break
        default:
            event.accepted = false
        }
    }

    Item {
        id: panel

        x: -blade.panelWidth * (1 - blade.shown)
        width: blade.panelWidth
        height: blade.height

        FrostedPanel {
            anchors.fill: parent
            visible: blade.backdrop !== null
            // shaded again only while it slides
            layer.enabled: true
            backdrop: blade.backdrop
            origin: Qt.point(panel.x, panel.y)
        }

        Rectangle {
            anchors.fill: parent
            visible: blade.backdrop === null
            color: Style.dialog
        }

        Text {
            x: 48
            y: 48
            text: Kodi.localize(33063)
            font.family: Style.font
            font.pixelSize: 40
            color: Style.text
        }

        Text {
            x: 48
            y: 104
            width: blade.panelWidth - 96
            text: Style.plainLabel(blade.media.label)
            elide: Text.ElideRight
            font.family: Style.font
            font.pixelSize: 24
            color: Style.dimText
        }

        Item {
            id: list

            readonly property real rowHeight: 68

            y: 176
            width: blade.panelWidth
            height: blade.rows.length * rowHeight

            Rectangle {
                y: blade.current * list.rowHeight
                width: list.width
                height: list.rowHeight
                color: Style.accent
                Behavior on y { NumberAnimation { duration: Style.quick; easing.type: Easing.OutCubic } }
            }

            Repeater {
                // by count: rows that change in place keep their delegates
                model: blade.rows.length
                delegate: Item {
                    id: entry

                    required property int index
                    readonly property var modelData: blade.rows[index] || { kind: "", label: "", value: "" }
                    readonly property bool choice: modelData.kind === "sortBy"
                    readonly property bool focused: index === blade.current

                    y: index * list.rowHeight
                    width: list.width
                    height: list.rowHeight

                    // the sort in use, among the choices
                    Rectangle {
                        x: 52
                        anchors.verticalCenter: parent.verticalCenter
                        width: 10
                        height: 10
                        visible: entry.choice && entry.modelData.index === blade.media.sort
                        color: entry.focused ? Style.text : Style.accent
                    }

                    Text {
                        x: entry.choice ? 84 : 48
                        width: parent.width - x - (value.visible ? value.implicitWidth + 64 : 48)
                        anchors.verticalCenter: parent.verticalCenter
                        text: entry.modelData.label
                        elide: Text.ElideRight
                        font.family: Style.font
                        font.pixelSize: entry.choice ? 24 : 27
                        color: entry.focused || !entry.choice ? Style.text : Style.dimText
                    }

                    Text {
                        id: value

                        anchors.right: parent.right
                        anchors.rightMargin: 48
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, 220)
                        visible: text !== ""
                        text: entry.modelData.value
                        elide: Text.ElideRight
                        horizontalAlignment: Text.AlignRight
                        font.family: Style.boldFont
                        font.pixelSize: 24
                        color: entry.focused ? Style.text : Style.dimText
                    }
                }
            }
        }
    }
}

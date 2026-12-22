/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The row above the TV windows: the TV section's windows (those an enabled
// client has), and in the channels and the guide the channel group with its
// count. Up from a window's first row focuses it.
Row {
    id: header

    property string current // channels, guide, recordings, timers, rules or search
    property bool radio
    property bool recordings // an enabled client has them
    property bool timers
    property string groupName // none if empty
    property int groupCount
    property string position
    property int focused: -1 // an index of items

    readonly property var items: [
        { id: "channels", label: Kodi.localize(19019), window: "Channels" },
        { id: "guide", label: Kodi.localize(19069), window: "Guide" },
        { id: "recordings", label: Kodi.localize(19017), window: "Recordings" },
        { id: "timers", label: Kodi.localize(19040), window: "Timers" },
        { id: "rules", label: Kodi.localize(19138), window: "TimerRules" },
        { id: "search", label: Kodi.localize(137), window: "Search" },
        { id: "group", label: groupName, window: "" },
    ].filter(item => item.id === "recordings" ? recordings
                     : item.id === "timers" || item.id === "rules" ? timers
                     : item.id === "group" ? groupName !== "" : true)
    readonly property int count: items.length
    readonly property int groupIndex: groupName !== "" ? count - 1 : -1

    // Enter on items[index]: opens its window; true if it is the group.
    function activate(index) {
        const item = items[index]
        if (!item)
            return false
        if (item.id === "group")
            return true
        if (item.id !== current)
            Kodi.execute("ActivateWindow(" + (radio ? "Radio" : "TV") + item.window + ")")
        return false
    }

    spacing: 8

    Repeater {
        model: header.items
        Rectangle {
            id: item
            required property int index
            required property var modelData
            readonly property bool lit: header.focused === index
            readonly property bool current: modelData.id === header.current
            readonly property bool group: modelData.id === "group"
            width: label.width + (group ? count.width + 18 : 0) + 48
            height: 60
            color: lit ? Style.accent : group ? "#40ffffff" : "transparent"
            Text {
                id: label
                x: 24
                anchors.verticalCenter: parent.verticalCenter
                text: item.modelData.label
                font.family: item.current || item.group ? Style.boldFont : Style.font
                font.bold: item.current || item.group
                font.pixelSize: 26
                color: item.lit || item.current || item.group ? Style.text : Style.dimText
            }
            Text {
                id: count
                visible: item.group
                anchors.left: label.right
                anchors.leftMargin: 18
                anchors.verticalCenter: parent.verticalCenter
                text: header.groupCount
                font.family: Style.font
                font.pixelSize: 24
                color: item.lit ? Style.text : Style.dimText
            }
            Rectangle {
                visible: item.current && !item.lit
                anchors.bottom: parent.bottom
                width: parent.width
                height: 4
                color: Style.accent
            }
        }
    }
    Text {
        anchors.verticalCenter: parent.verticalCenter
        leftPadding: 16
        text: header.position
        font.family: Style.font
        font.pixelSize: 24
        color: Style.dimText
    }
}

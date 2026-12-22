/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The subtitle search (CGUIDialogSubtitles). Kodi keeps the services (list
// 150, the one in use selected), the results (120), the status (140), the
// service's name (100) and logo (110), and whether the video has subtitles
// of its own (130); this shows them and gives Kodi the presses: Select on a
// service searches it, on a result downloads it, on the button asks for a
// search string (160); the context menu on a service opens its settings.
FocusScope {
    id: dialog

    property bool open
    property bool busy
    property bool keepAlive: true

    width: 1920
    height: 1080
    focus: true

    WindowItems {
        id: window
        active: false
    }
    WindowItems {
        id: services
        control: 150
    }
    WindowItems {
        id: results
        control: 120
    }
    ContainerState { id: kodiServices; controlId: 150 }
    ContainerState { id: kodiResults; controlId: 120 }
    ControlState { id: heading; controlId: 100 }
    ControlState { id: logo; controlId: 110 }
    ControlState { id: ownSubtitles; controlId: 130 }
    ControlState { id: statusLabel; controlId: 140 }
    ControlState { id: manualSearch; controlId: 160 }
    InfoLabel { id: fileName; text: "$INFO[Player.Filename]" }

    // "services", "results" or "search"; Left and Right go round them as the
    // skin's controls do, past an empty list
    property string zone: "search"
    // the place Kodi's focus gives, until a key moves it
    property bool moved: false
    readonly property var zones: ["services", "results", "search"].filter(
        z => z === "search" || (z === "services" ? services.count : results.count) > 0)

    function place() {
        if (!open || moved)
            return
        zone = kodiResults.focused && results.count > 0 ? "results"
             : kodiServices.focused && services.count > 0 ? "services"
             : results.count > 0 ? "results"
             : services.count > 0 ? "services" : "search"
        serviceList.currentIndex = Math.min(Math.max(kodiServices.offset + kodiServices.cursor, 0),
                                            services.count - 1)
        resultList.currentIndex = Math.min(Math.max(kodiResults.offset + kodiResults.cursor, 0),
                                           results.count - 1)
    }
    Connections {
        target: kodiServices
        function onFocusedChanged() { dialog.place() }
    }
    Connections {
        target: kodiResults
        function onFocusedChanged() { dialog.place() }
    }
    Connections {
        target: services
        function onCountChanged() { dialog.place() }
    }
    // results arriving take the focus, as Kodi gives it to them
    Connections {
        target: results
        function onCountChanged() {
            if (results.count > 0)
                dialog.moved = false
            dialog.place()
        }
    }

    property real appear: 0
    onOpenChanged: {
        busy = true
        if (open) {
            moved = false
            place()
            leaving.stop()
            arrival.restart()
        } else {
            arrival.stop()
            leaving.restart()
        }
    }
    NumberAnimation {
        id: arrival
        target: dialog
        property: "appear"
        to: 1
        duration: Style.quick
        easing.type: Easing.OutCubic
        onFinished: dialog.busy = false
    }
    NumberAnimation {
        id: leaving
        target: dialog
        property: "appear"
        to: 0
        duration: 120
        easing.type: Easing.InCubic
        onFinished: dialog.busy = false
    }

    Rectangle {
        anchors.fill: parent
        color: "#99000000"
        opacity: dialog.appear
    }

    Rectangle {
        id: panel

        readonly property real headerHeight: 104
        readonly property real bodyHeight: 640

        anchors.centerIn: parent
        width: 1560
        height: headerHeight + bodyHeight
        color: Style.dialog
        opacity: dialog.appear
        scale: 0.96 + 0.04 * dialog.appear

        Rectangle {
            width: parent.width
            height: panel.headerHeight
            color: "#e6101418"

            Column {
                anchors.verticalCenter: parent.verticalCenter
                x: 36
                width: parent.width - 72
                spacing: 2
                Text {
                    width: parent.width
                    text: heading.label !== "" ? heading.label : Kodi.localize(24012)
                    elide: Text.ElideRight
                    font.family: Style.font
                    font.pixelSize: 34
                    color: Style.text
                }
                Text {
                    width: parent.width
                    visible: text !== ""
                    text: fileName.value
                    elide: Text.ElideMiddle
                    font.family: Style.font
                    font.pixelSize: 22
                    color: Style.dimText
                }
            }
        }

        // services
        Item {
            id: serviceColumn
            x: 24
            y: panel.headerHeight + 24
            width: 340
            height: panel.bodyHeight - 48

            Text {
                id: servicesTitle
                x: 12
                visible: services.count > 0
                text: Kodi.localize(24018)
                font.family: Style.boldFont
                font.pixelSize: 17
                font.letterSpacing: 1.5
                font.capitalization: Font.AllUppercase
                color: Style.accent
            }
            ListView {
                id: serviceList
                y: servicesTitle.height + 12
                width: parent.width
                height: Math.min(count * 64, parent.height - y - (logoImage.visible ? 104 : 0))
                clip: true
                interactive: false
                model: services
                delegate: Rectangle {
                    required property int index
                    required property string label
                    required property bool isSelected
                    readonly property bool lit: dialog.zone === "services" && index === serviceList.currentIndex

                    width: serviceList.width
                    height: 64
                    color: lit ? Style.accent : "transparent"

                    // the service in use
                    Rectangle {
                        visible: isSelected
                        width: 4
                        height: parent.height
                        color: parent.lit ? Style.text : Style.accent
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        x: 20
                        width: parent.width - 40
                        text: label
                        elide: Text.ElideRight
                        font.family: Style.font
                        font.pixelSize: 26
                        color: Style.text
                    }
                }
            }
            Image {
                id: logoImage
                anchors.bottom: parent.bottom
                width: parent.width
                height: 80
                visible: services.count > 0 && logo.texture !== "" && status !== Image.Error
                fillMode: Image.PreserveAspectFit
                sourceSize: Qt.size(width, height)
                source: services.count > 0 && logo.texture !== "" ? Kodi.image(logo.texture) : ""
            }
        }

        // results
        Rectangle {
            id: resultArea
            x: serviceColumn.x + serviceColumn.width + 24
            y: panel.headerHeight + 24
            width: 860
            height: panel.bodyHeight - 48
            color: "#33000000"

            Text {
                anchors.centerIn: parent
                width: parent.width - 80
                visible: results.count === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: statusLabel.label
                font.family: Style.font
                font.pixelSize: 28
                color: Style.dimText
            }

            ListView {
                id: resultList
                anchors.fill: parent
                clip: true
                interactive: false
                highlightFollowsCurrentItem: false
                model: results
                onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
                delegate: Rectangle {
                    id: result

                    required property int index
                    required property string label
                    required property string label2
                    required property var art
                    readonly property bool lit: dialog.zone === "results" && index === resultList.currentIndex
                    function item(info) {
                        return results.infoRevision >= 0 ? results.infoLater(index, info) : ""
                    }
                    readonly property string rating: item("$INFO[ListItem.ActualIcon]")

                    width: resultList.width
                    height: 92
                    color: lit ? Style.accent : "transparent"

                    Image {
                        id: flag
                        x: 24
                        anchors.verticalCenter: parent.verticalCenter
                        width: 48
                        height: 32
                        fillMode: Image.PreserveAspectFit
                        sourceSize: Qt.size(width, height)
                        source: result.art.thumb ? Kodi.image("windows/subtitles/flags/" + result.art.thumb + ".png") : ""
                    }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        x: 96
                        width: badges.x - x - 16
                        spacing: 2
                        Text {
                            width: parent.width
                            text: result.label
                            elide: Text.ElideRight
                            font.family: Style.font
                            font.pixelSize: 26
                            color: Style.text
                        }
                        Text {
                            width: parent.width
                            text: result.label2
                            elide: Text.ElideMiddle
                            font.family: Style.font
                            font.pixelSize: 21
                            color: result.lit ? Style.text : Style.dimText
                        }
                    }
                    Row {
                        id: badges
                        anchors.right: parent.right
                        anchors.rightMargin: 24
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 12
                        Image {
                            visible: result.item("$INFO[ListItem.Property(hearing_imp)]") === "true"
                            width: 32
                            height: 32
                            sourceSize: Qt.size(width, height)
                            source: visible ? Kodi.image("windows/subtitles/icon_close_caption.png") : ""
                        }
                        Image {
                            visible: result.item("$INFO[ListItem.Property(sync)]") === "true"
                            width: 32
                            height: 32
                            sourceSize: Qt.size(width, height)
                            source: visible ? Kodi.image("windows/subtitles/icon_sync.png") : ""
                        }
                        Image {
                            width: 110
                            height: 24
                            anchors.verticalCenter: parent.verticalCenter
                            fillMode: Image.PreserveAspectFit
                            sourceSize: Qt.size(width, height)
                            source: Kodi.image("flags/starrating/rating" + (result.rating !== "" ? result.rating : "0") + ".png")
                        }
                    }
                }
            }
        }

        // the search string, the status, and the video's own subtitles
        Column {
            x: resultArea.x + resultArea.width + 24
            y: panel.headerHeight + 24
            width: panel.width - x - 24
            spacing: 24

            Rectangle {
                width: parent.width
                height: 120
                color: dialog.zone === "search" ? Style.accent : "#1fffffff"
                Text {
                    anchors.centerIn: parent
                    width: parent.width - 40
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    text: manualSearch.label !== "" ? manualSearch.label : Kodi.localize(24120)
                    font.family: Style.font
                    font.pixelSize: 26
                    color: Style.text
                }
            }
            Text {
                width: parent.width
                visible: results.count > 0 && text !== ""
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: statusLabel.label
                font.family: Style.font
                font.pixelSize: 22
                color: Style.dimText
            }
            Column {
                width: parent.width
                visible: ownSubtitles.visible
                spacing: 10
                Image {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 44
                    height: 44
                    sourceSize: Qt.size(width, height)
                    source: parent.visible ? Kodi.image("DefaultIconInfo.png") : ""
                }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: Kodi.localize(31096)
                    font.family: Style.font
                    font.pixelSize: 22
                    color: Style.text
                }
            }
        }
    }

    function moveIn(list, count, step) {
        if (count > 0)
            list.currentIndex = (list.currentIndex + step + count) % count
    }

    Keys.onPressed: event => {
        if (!open) {
            event.accepted = event.key !== Qt.Key_Back
            return
        }
        const list = zone === "services" ? serviceList : zone === "results" ? resultList : null
        const rows = zone === "services" ? services : results
        switch (event.key) {
        case Qt.Key_Up:
        case Qt.Key_Down:
            moved = true
            if (list)
                moveIn(list, rows.count, event.key === Qt.Key_Down ? 1 : -1)
            event.accepted = true
            break
        case Qt.Key_PageUp:
        case Qt.Key_PageDown:
            moved = true
            if (list && rows.count > 0)
                list.currentIndex = Math.min(Math.max(list.currentIndex + (event.key === Qt.Key_PageDown ? 6 : -6), 0),
                                             rows.count - 1)
            event.accepted = true
            break
        case Qt.Key_Left:
        case Qt.Key_Right: {
            moved = true
            const at = Math.max(zones.indexOf(zone), 0)
            zone = zones[(at + (event.key === Qt.Key_Right ? 1 : -1) + zones.length) % zones.length]
            event.accepted = true
            break
        }
        case Qt.Key_Return:
        case Qt.Key_Enter:
            moved = true
            if (list && rows.count > 0)
                rows.act(list.currentIndex, "select")
            else if (zone === "search")
                window.click(160)
            event.accepted = true
            break
        case Qt.Key_Menu:
            if (zone === "services" && services.count > 0) {
                services.act(serviceList.currentIndex, "contextmenu")
                event.accepted = true
            } else {
                event.accepted = false
            }
            break
        default:
            event.accepted = false
        }
    }
}

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The list of the PVR windows (search, recordings, timers): a media window's
// rows on the left, the focused one on the right. Rows of programmes show
// their image, or else their channel's logo on a plate. A folder of
// recordings shows how many it has; a timer rule its days and times.
Item {
    id: list

    required property MediaWindow media
    // rows at the top that are Kodi's own entries, not shown
    property int skip: 0
    // the focused row is lit
    property bool focused
    // a heading over the first row of each day
    property bool dayHeadings
    // The time as it is made and while shown; hidden, it does not follow the clock.
    property real now
    Binding on now { when: list.visible; value: list.visible ? Kodi.clock.now.getTime() : list.now; restoreMode: Binding.RestoreNone }
    Component.onCompleted: now = Kodi.clock.now.getTime()
    readonly property int count: Math.max(media.count - skip, 0)
    readonly property var item: media.current

    width: 1760
    height: 856

    function step(steps) {
        if (count > 0)
            media.currentIndex = Math.min(Math.max(media.currentIndex + steps, skip), media.count - 1)
    }

    // "Tonight 21:00", "Tomorrow 12:00", "Fri 18 Dec 20:00"
    function dayOf(ms) {
        const day = new Date(ms), today = new Date(now)
        day.setHours(0, 0, 0, 0)
        today.setHours(0, 0, 0, 0)
        const n = Math.round((day - today) / 86400000)
        if (n === 0) return Kodi.localize(33006)
        if (n === 1) return Kodi.localize(33007)
        if (n === -1) return Kodi.localize(35346)
        return Style.dateOf(ms, false)
    }
    function whenOf(row) {
        return dayHeadings ? Style.clockOf(row.startTime) + " – " + Style.clockOf(row.endTime)
                           : dayOf(row.startTime) + " " + Style.clockOf(row.startTime)
    }
    // "Today, 12/20", "Tue, 12/22"
    function headingOf(ms) {
        const day = dayOf(ms)
        return (day === Style.dateOf(ms, false) ? Qt.formatDate(new Date(ms), "ddd") : day) + ", " +
               Style.dateOf(ms, false)
    }
    // a folder's line: a recordings folder's count; a saved search's, Kodi's own second label
    function countOf(row) {
        if (!row.path.startsWith("pvr://recordings/"))
            return row.label2
        const unwatched = row.totalEpisodes - row.watchedEpisodes
        return row.totalEpisodes + " recordings · " + (unwatched > 0 ? unwatched + " unwatched" : "all watched")
    }
    // what is not plain about a row: recorded, or a timer that will not record
    function dimmed(row) {
        return row.playCount > 0 || row.timerState === "disabled"
    }
    // the row's or its timer's state in Kodi's words, and its colour
    function stateOf(row) {
        if (row.timerState === "recording")
            return [(row.status || Kodi.localize(19162)) + " · " + Style.minutes(row.endTime - now), "#ff6a5c"]
        if (row.timerState === "conflict")
            return [row.status || Kodi.localize(19276), "#f0a83a"]
        if (row.timerState === "error")
            return [row.status || Kodi.localize(257), "#f0a83a"]
        if (row.timerState === "scheduled")
            return [row.status || Kodi.localize(305), Style.text]
        if (row.timerState === "disabled")
            return [row.status || Kodi.localize(13106), Style.dimText]
        if (row.playCount > 0)
            return [Kodi.localize(16102), Style.dimText]
        return ["", Style.text]
    }
    // a row's state as Estuary's icon for it, or ""
    function iconOf(row) {
        if (row.timerState === "recording") return "windows/pvr/record.png"
        if (row.timerState !== "") return "windows/pvr/timer.png"
        if (row.isPlayable && row.endTime < now) return "windows/pvr/archive.png"
        return ""
    }

    ListView {
        id: view
        width: 1040
        height: parent.height
        clip: true
        model: list.media.level
        currentIndex: list.media.currentIndex
        highlightFollowsCurrentItem: false
        onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
        boundsBehavior: Flickable.StopAtBounds

        delegate: Item {
            id: row
            required property int index
            required property var model
            readonly property bool shown: index >= list.skip
            readonly property bool lit: ListView.isCurrentItem && list.focused
            readonly property string picture: model.art.thumb || ""
            readonly property string icon: list.iconOf(model)
            readonly property bool folder: model.isFolder && !model.isRule
            readonly property bool dim: list.dimmed(model)
            readonly property bool heading: list.dayHeadings && shown && model.startTime > 0 &&
                (index === list.skip || list.dayOf(list.media.get(index - 1).startTime) !== list.dayOf(model.startTime))
            width: view.width
            height: shown ? 112 + (heading ? 64 : 0) : 0
            visible: shown

            Text {
                visible: row.heading
                y: 18
                text: row.heading ? list.headingOf(row.model.startTime) : ""
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 24
                color: Style.dimText
            }
            Item {
                y: row.heading ? 64 : 0
                width: parent.width
                height: 112

                Rectangle {
                    width: parent.width
                    height: 108
                    color: row.lit ? Style.accent : "#b0182226"
                }
                Item {
                    x: 12
                    y: 10
                    width: 156
                    height: 88
                    opacity: row.dim && !row.lit ? 0.45 : 1
                    // a folder as a stack
                    Rectangle {
                        visible: row.folder
                        x: 10
                        y: -6
                        width: parent.width - 20
                        height: parent.height
                        color: "#50ffffff"
                    }
                    Rectangle {
                        visible: row.folder && row.picture === ""
                        anchors.fill: parent
                        color: "#3a4a52"
                    }
                    Image {
                        anchors.fill: parent
                        visible: row.picture !== ""
                        source: row.picture ? Kodi.image(row.picture) : ""
                        sourceSize: Qt.size(156, 88)
                        fillMode: Image.PreserveAspectCrop
                    }
                    // none for a row of no programme, such as a saved search, nor for a rule on any channel
                    TvLogo {
                        anchors.fill: parent
                        visible: row.picture === "" && row.model.channelName !== "" &&
                                 (!row.model.isRule || !!row.model.art.channellogo)
                        source: row.model.art.channellogo || ""
                        name: row.model.channelName
                    }
                    Rectangle {
                        visible: row.model.resumePercent > 0
                        anchors.bottom: parent.bottom
                        width: parent.width * row.model.resumePercent / 100
                        height: 5
                        color: row.lit ? Style.text : Style.accent
                    }
                }
                Column {
                    x: 196
                    y: 54 - height / 2
                    width: 560
                    spacing: 4
                    Row {
                        spacing: 14
                        Text {
                            width: Math.min(implicitWidth, 560 - (row.icon ? 46 : 0) - (row.model.isNew ? newBox.width + 14 : 0))
                            text: row.model.title || row.model.label
                            elide: Text.ElideRight
                            font.family: Style.font
                            font.pixelSize: 32
                            color: row.dim && !row.lit ? Style.dimText : Style.text
                        }
                        Image {
                            visible: row.icon !== ""
                            anchors.verticalCenter: parent.verticalCenter
                            width: 32
                            height: 32
                            source: row.icon ? Kodi.image(row.icon) : ""
                            sourceSize: Qt.size(32, 32)
                            // a timer that will not record
                            opacity: row.model.timerState === "disabled" ? 0.4 : 1
                        }
                        Rectangle {
                            id: newBox
                            visible: row.model.isNew
                            anchors.verticalCenter: parent.verticalCenter
                            width: newText.width + 16
                            height: 30
                            color: "#2a9d5a"
                            Text {
                                id: newText
                                anchors.centerIn: parent
                                text: Kodi.localize(842).toUpperCase()
                                font.family: Style.boldFont
                                font.bold: true
                                font.pixelSize: 18
                                color: "white"
                            }
                        }
                    }
                    Text {
                        width: 560
                        elide: Text.ElideRight
                        text: row.folder ? list.countOf(row.model)
                              : row.model.isRule ? [row.model.summary, row.model.channelName].filter(s => s).join(" · ")
                              : [row.model.episodeName, row.model.channelName].filter(s => s).join(" · ")
                        font.family: Style.font
                        font.pixelSize: 24
                        color: row.lit ? Style.text : Style.dimText
                    }
                }
                Column {
                    visible: row.model.startTime > 0 || row.model.isRule
                    anchors.right: parent.right
                    anchors.rightMargin: 24
                    y: 54 - height / 2
                    spacing: 4
                    Text {
                        anchors.right: parent.right
                        text: row.model.isRule ? row.model.status
                              : row.model.startTime > 0 ? list.whenOf(row.model) : ""
                        font.family: Style.font
                        font.pixelSize: 26
                        color: row.dim && !row.lit ? Style.dimText : Style.text
                    }
                    Text {
                        visible: !row.model.isRule
                        anchors.right: parent.right
                        // a timer that is not simply set says what it is instead
                        text: row.model.timerState !== "" && row.model.timerState !== "scheduled" && list.dayHeadings
                              ? list.stateOf(row.model)[0]
                              : Style.minutes(row.model.endTime - row.model.startTime)
                        font.family: Style.font
                        font.pixelSize: 22
                        color: row.lit ? Style.text : Style.dimText
                    }
                }
            }
        }
    }

    // The focused row
    Column {
        id: pane
        readonly property var item: list.item
        readonly property string picture: item && item.art ? item.art.thumb || "" : ""
        visible: list.count > 0 && list.media.currentIndex >= list.skip
        x: 1120
        width: 640
        spacing: 20

        // without an image, the logo plate of the channels window's pane; the text moves up
        TvLogo {
            visible: pane.picture === "" && pane.item !== null && pane.item.channelName !== "" &&
                     (!pane.item.isRule || !!pane.item.art.channellogo)
            width: 256
            height: 160
            source: pane.item && pane.item.art ? pane.item.art.channellogo || "" : ""
            name: pane.item ? pane.item.channelName : ""
        }
        Image {
            visible: pane.picture !== ""
            width: 640
            height: 360
            source: pane.picture ? Kodi.image(pane.picture) : ""
            sourceSize: Qt.size(640, 360)
            fillMode: Image.PreserveAspectCrop
            Rectangle {
                visible: pane.item !== null && pane.item.resumePercent > 0
                anchors.bottom: parent.bottom
                width: 640
                height: 8
                color: "#80000000"
                Rectangle {
                    width: pane.item ? 640 * pane.item.resumePercent / 100 : 0
                    height: 8
                    color: Style.accent
                }
            }
        }
        Text {
            width: 640
            text: pane.item ? pane.item.title || pane.item.label : ""
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            elide: Text.ElideRight
            font.family: Style.font
            font.pixelSize: 42
            color: Style.text
        }
        Text {
            width: 640
            visible: text !== ""
            text: pane.item ? pane.item.episodeName : ""
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            elide: Text.ElideRight
            font.family: Style.font
            font.pixelSize: 30
            color: Style.text
        }
        Text {
            visible: pane.item !== null && pane.item.isFolder && !pane.item.isRule && text !== ""
            text: pane.item !== null && pane.item.isFolder ? list.countOf(pane.item) : ""
            font.family: Style.font
            font.pixelSize: 26
            color: Style.text
        }
        Column {
            visible: pane.item !== null && (pane.item.startTime > 0 || pane.item.isRule)
            Text {
                text: pane.item ? pane.item.channelName : ""
                width: 640
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 26
                color: Style.text
            }
            Text {
                text: pane.item && pane.item.isRule ? pane.item.summary
                      : pane.item && pane.item.startTime > 0
                      ? list.dayOf(pane.item.startTime) + ", " + Style.clockOf(pane.item.startTime) + " – " +
                        Style.clockOf(pane.item.endTime) + " · " + Style.minutes(pane.item.endTime - pane.item.startTime)
                      : ""
                font.family: Style.font
                font.pixelSize: 24
                color: Style.dimText
            }
        }
        // its timer's state in Kodi's words
        Text {
            readonly property var spec: pane.item ? list.stateOf(pane.item) : ["", Style.text]
            visible: spec[0] !== ""
            width: 640
            wrapMode: Text.WordWrap
            text: spec[0]
            font.family: Style.font
            font.pixelSize: 26
            color: spec[1]
        }
        Text {
            visible: text !== ""
            width: 640
            text: pane.item && pane.item.timerType ? Kodi.localize(803) + ": " + pane.item.timerType : ""
            elide: Text.ElideRight
            font.family: Style.font
            font.pixelSize: 24
            color: Style.dimText
        }
        Text {
            width: 640
            visible: text !== ""
            text: pane.item ? pane.item.plot : ""
            wrapMode: Text.WordWrap
            maximumLineCount: 6
            elide: Text.ElideRight
            lineHeight: 1.15
            font.family: Style.font
            font.pixelSize: 26
            color: Style.dimText
        }
    }
}

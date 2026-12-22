/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// A guide programme's information (PVRGuideInfo) or a recording's
// (PVRRecordingInfo), from the TV windows: its image, or its channel's logo
// when it has none, what it is and when, its plot and credits, and what can
// be done with it. Kodi's dialog stays the controller: the item is its own,
// and the buttons are its buttons by id, shown while it shows them, with its
// labels (Record, Stop recording, Delete timer), clicked as Estuary would.
FocusScope {
    id: dialog

    property bool open
    property bool busy
    // Hidden, not destroyed, when the window closes.
    property bool keepAlive: true
    readonly property bool earlyKeys: true

    width: 1920
    height: 1080
    focus: true

    WindowItems {
        id: shown
        active: dialog.open || dialog.started
    }
    readonly property var item: shown.item
    readonly property bool ready: shown.count > 0
    readonly property var art: item.art || ({})
    readonly property string image: art.thumb || art.icon || ""
    readonly property string channelLogo: art.channellogo || ""
    readonly property string fanart: art.fanart || ""
    readonly property bool hasImage: image !== "" && image !== channelLogo && still.status !== Image.Error

    InfoBool {
        id: guide
        expression: "Window.IsActive(PVRGuideInfo)"
    }

    // The time as it is made and while shown; hidden, it does not follow the clock.
    property real now
    Binding on now { when: dialog.visible; value: dialog.visible ? Kodi.clock.now.getTime() : dialog.now; restoreMode: Binding.RestoreNone }
    Component.onCompleted: now = Kodi.clock.now.getTime()
    readonly property bool airing: guide.value && item.startTime <= now && now < item.endTime
    readonly property real progress: airing ? (now - item.startTime) / (item.endTime - item.startTime) : 0

    // Where the image rests, and the text column beside it.
    readonly property rect box: Qt.rect(96, 160, 640, 360)
    readonly property real textX: box.x + box.width + 56
    readonly property real textRight: 1824
    readonly property real actionsY: 800

    property real appear: 0
    property bool started: false
    // What has focus: "plot" or "actions"; an open panel: "plot" or "fanart".
    property string section: "actions"
    property string panel: ""

    onOpenChanged: open ? begin() : end()
    onReadyChanged: if (ready && open && !started) begin()
    readonly property string itemKey: item.key || ""
    onItemKeyChanged: if (started) home()

    function begin() {
        if (!ready)
            return
        started = true
        busy = true
        leaving.stop()
        home()
        arrival.restart()
    }
    function end() {
        arrival.stop()
        if (!started) {
            busy = false
            return
        }
        busy = true
        leaving.restart()
    }
    function home() {
        section = "actions"
        panel = ""
        actions.currentIndex = 0
    }

    NumberAnimation {
        id: arrival
        target: dialog
        property: "appear"
        to: 1
        duration: Style.move
        easing.type: Easing.OutCubic
        onFinished: dialog.busy = false
    }
    NumberAnimation {
        id: leaving
        target: dialog
        property: "appear"
        to: 0
        duration: 220
        easing.type: Easing.InCubic
        onFinished: {
            dialog.started = false
            dialog.busy = false
        }
    }

    // The TV windows' ground: the playing video, dimmed, or their gradient.
    TvBackdrop {
        anchors.fill: parent
        over: true
        visible: dialog.started
        opacity: dialog.appear
    }

    // "Show fanart": the fanart alone, the whole screen.
    Image {
        anchors.fill: parent
        opacity: dialog.panel === "fanart" ? 1 : 0
        visible: opacity > 0
        fillMode: Image.PreserveAspectCrop
        sourceSize.height: height
        source: visible && dialog.fanart ? Kodi.image(dialog.fanart) : ""
        Behavior on opacity { NumberAnimation { duration: Style.move; easing.type: Easing.InOutSine } }
    }

    Item {
        id: content
        anchors.fill: parent
        visible: dialog.started
        opacity: dialog.panel === "fanart" ? 0 : 1
        Behavior on opacity { NumberAnimation { duration: Style.move; easing.type: Easing.InOutSine } }

        // The programme's image; without one, its channel's logo.
        Item {
            id: picture
            x: dialog.box.x - 60 * (1 - dialog.appear)
            y: dialog.box.y
            width: dialog.box.width
            height: dialog.box.height
            opacity: dialog.appear

            TvLogo {
                anchors.fill: parent
                visible: !dialog.hasImage
                inset: 0.24
                chip: true
                initialsSize: 120
                source: visible ? dialog.channelLogo : ""
                name: dialog.item.channelName || dialog.item.title || ""
            }
            Rectangle {
                anchors.fill: parent
                visible: dialog.hasImage
                color: "#26ffffff"
            }
            Image {
                id: still
                anchors.fill: parent
                fillMode: Image.PreserveAspectCrop
                sourceSize: Qt.size(width, height)
                source: dialog.image && dialog.image !== dialog.channelLogo ? Kodi.image(dialog.image) : ""
                opacity: status === Image.Ready ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: Style.quick } }
            }
            // how far through the programme on now is
            Rectangle {
                anchors.bottom: parent.bottom
                height: 6
                width: parent.width * dialog.progress
                visible: dialog.airing
                color: Style.accent
            }
        }

        // The channel, under the image: its logo too when the image is the programme's.
        Row {
            x: picture.x
            y: dialog.box.y + dialog.box.height + 24
            height: 54
            spacing: 18
            opacity: dialog.appear
            visible: channelText.text !== ""

            TvLogo {
                width: 96
                height: 54
                visible: dialog.hasImage
                initialsSize: 22
                source: visible ? dialog.channelLogo : ""
                name: dialog.item.channelName || ""
            }
            Text {
                id: channelText
                anchors.verticalCenter: parent.verticalCenter
                width: dialog.box.width - (dialog.hasImage ? 114 : 0)
                text: [dialog.item.channelNumber || "", dialog.item.channelName || ""].filter(s => s).join("   ")
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 30
                color: Style.text
            }
        }

        // When, what, its state, its plot and credits.
        Column {
            id: textColumn

            x: dialog.textX
            y: dialog.box.y
            width: dialog.textRight - dialog.textX
            spacing: 12
            opacity: dialog.appear * (dialog.panel === "" ? 1 : 0)
            transform: Translate { y: 24 * (1 - dialog.appear) }
            Behavior on opacity { enabled: dialog.appear === 1; NumberAnimation { duration: Style.quick } }

            Text {
                id: whenText
                width: parent.width
                visible: text !== ""
                text: dialog.when
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 28
                color: dialog.airing ? Style.accent : Style.dimText
            }

            Text {
                id: title
                width: parent.width
                text: dialog.item.title || dialog.item.label || ""
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                elide: Text.ElideRight
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 58
                lineHeight: 0.92
                color: Style.text
            }

            Text {
                id: episodeText
                width: parent.width
                visible: text !== ""
                text: dialog.episodeLine
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 30
                color: "#d8f0f0f0"
            }

            // the facts, and after them the programme's state
            Flow {
                id: factsRow
                width: parent.width
                spacing: 16
                visible: dialog.facts.length > 0 || dialog.badges.length > 0

                Repeater {
                    model: dialog.facts
                    Row {
                        required property var modelData
                        required property int index
                        height: 40
                        spacing: 16
                        Rectangle {
                            visible: index > 0
                            anchors.verticalCenter: parent.verticalCenter
                            width: 5
                            height: 5
                            radius: 2.5
                            color: Style.dimText
                        }
                        Star {
                            visible: modelData.star === true
                            anchors.verticalCenter: parent.verticalCenter
                            size: 24
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.text
                            font.family: Style.font
                            font.pixelSize: 28
                            color: "#d8f0f0f0"
                        }
                    }
                }
                Repeater {
                    model: dialog.badges
                    Rectangle {
                        required property var modelData
                        height: 40
                        width: badgeText.implicitWidth + 28
                        color: modelData.fill
                        Text {
                            id: badgeText
                            anchors.centerIn: parent
                            text: modelData.text
                            font.family: Style.boldFont
                            font.bold: true
                            font.pixelSize: 22
                            font.capitalization: Font.AllUppercase
                            font.letterSpacing: 1
                            color: Style.text
                        }
                    }
                }
            }

            Text {
                id: genreText
                width: parent.width
                visible: text !== ""
                text: dialog.item.genre || ""
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 26
                color: Style.dimText
            }

            // Up from the actions; select shows all of it.
            Item {
                width: parent.width
                height: plot.height
                visible: plot.text !== ""

                Rectangle {
                    x: -14
                    y: -10
                    width: parent.width + 28
                    height: parent.height + 20
                    color: "transparent"
                    border.width: 3
                    border.color: Style.accent
                    visible: dialog.section === "plot"
                }
                Text {
                    id: plot
                    width: parent.width
                    text: dialog.item.plot || dialog.item.plotOutline || ""
                    wrapMode: Text.WordWrap
                    maximumLineCount: dialog.plotLines
                    elide: Text.ElideRight
                    font.family: Style.font
                    font.pixelSize: 28
                    lineHeight: 1.12
                    color: Style.text
                }
            }

            Grid {
                id: creditsGrid
                columns: 2
                columnSpacing: 20
                rowSpacing: 6
                visible: dialog.credits.length > 0
                Repeater {
                    model: dialog.credits.length * 2
                    Text {
                        required property int index
                        readonly property var credit: dialog.credits[Math.floor(index / 2)]
                        width: index % 2 === 0 ? implicitWidth : textColumn.width - 200
                        text: index % 2 === 0 ? credit.label : credit.value
                        elide: Text.ElideRight
                        font.family: Style.font
                        font.pixelSize: 25
                        color: index % 2 === 0 ? Style.dimText : "#d8f0f0f0"
                    }
                }
            }
        }

        // The whole plot, in the text column's place.
        Item {
            x: dialog.textX
            y: dialog.box.y
            width: dialog.textRight - dialog.textX
            height: dialog.actionsY - 40 - y
            opacity: dialog.panel === "plot" ? dialog.appear : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Style.quick } }

            Text {
                id: panelTitle
                text: Kodi.localize(207)
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 40
                color: Style.text
            }
            Flickable {
                id: fullPlot
                y: panelTitle.height + 20
                width: parent.width
                height: parent.height - y
                clip: true
                contentHeight: fullPlotText.height
                interactive: false
                Behavior on contentY { NumberAnimation { duration: Style.quick; easing.type: Easing.OutCubic } }

                Text {
                    id: fullPlotText
                    width: parent.width
                    text: dialog.panel === "plot" ? plot.text : ""
                    wrapMode: Text.WordWrap
                    font.family: Style.font
                    font.pixelSize: 28
                    lineHeight: 1.12
                    color: Style.text
                }
            }
        }

        // What can be done with it: Kodi's buttons.
        ListView {
            id: actions

            x: 96
            y: dialog.actionsY
            width: dialog.width - 192
            height: 76
            clip: true
            orientation: ListView.Horizontal
            spacing: 12
            interactive: false
            highlightFollowsCurrentItem: false
            opacity: dialog.appear
            transform: Translate { y: 30 * (1 - dialog.appear) }
            model: dialog.actionList
            onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
            onCountChanged: if (currentIndex >= count) currentIndex = Math.max(0, count - 1)

            delegate: Rectangle {
                id: button
                required property var modelData
                required property int index
                readonly property bool lit: dialog.section === "actions" && index === actions.currentIndex

                width: buttonRow.implicitWidth + 52
                height: 76
                color: lit ? Style.accent : "#cc101a1e"

                Row {
                    id: buttonRow
                    anchors.centerIn: parent
                    spacing: 14
                    Image {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 34
                        height: 34
                        fillMode: Image.PreserveAspectFit
                        sourceSize: Qt.size(34, 34)
                        source: Kodi.image(button.modelData.icon)
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: button.modelData.label
                        font.family: Style.font
                        font.pixelSize: 27
                        color: Style.text
                    }
                }
            }
        }
    }

    // As many lines of the plot as there is room for above the actions.
    FontMetrics {
        id: plotMetrics
        font: plot.font
    }
    readonly property int plotLines: {
        const parts = [whenText, title, episodeText, factsRow, genreText, creditsGrid].filter(p => p.visible)
        const used = parts.reduce((sum, p) => sum + p.height, 0) + (parts.length + 1) * textColumn.spacing
        const room = actionsY - 40 - textColumn.y - used
        return Math.max(2, Math.min(9, Math.floor(room / (plotMetrics.height * plot.lineHeight))))
    }

    // "Today, 21:00 – 22:00"; a recording's: when it was recorded.
    function dayOf(ms) {
        const day = new Date(ms), today = new Date(now)
        day.setHours(0, 0, 0, 0)
        today.setHours(0, 0, 0, 0)
        const n = Math.round((day - today) / 86400000)
        if (n === 0) return Kodi.localize(33006)
        if (n === 1) return Kodi.localize(33007)
        if (n === -1) return Kodi.localize(35346)
        return Qt.formatDate(new Date(ms), "ddd") + ", " + Style.dateOf(ms, false)
    }
    readonly property string when: {
        const it = item
        if (!(it.startTime > 0))
            return ""
        const span = it.endTime > it.startTime ? Style.clockOf(it.startTime) + " – " + Style.clockOf(it.endTime)
                                               : Style.clockOf(it.startTime)
        if (airing)
            return Kodi.localize(19030) + ", " + span
        return dayOf(it.startTime) + ", " + span
    }
    readonly property string episodeLine: {
        const it = item
        const number = it.season > 0 && it.episode > 0 ? "S" + it.season + " · E" + it.episode : ""
        return [number, it.episodeName || ""].filter(s => s).join("   ")
    }

    // The facts line: { text, star }.
    readonly property var facts: {
        const it = item
        const out = []
        const add = (text, star) => { if (text) out.push({ text: String(text), star: !!star }) }
        const length = it.endTime > it.startTime ? it.endTime - it.startTime : it.duration * 1000
        if (airing)
            add(Math.ceil(Math.max(it.endTime - now, 0) / 60000) + " min left")
        else if (length > 0)
            add(Style.minutes(length))
        add(it.year > 0 ? it.year : "")
        add(it.rating > 0 ? Number(it.rating).toFixed(1) : "", true)
        it.key
        add(shown.infoRevision >= 0 ? shown.infoLater(0, "ListItem.ParentalRatingCode") : "")
        return out
    }

    // What the programme is to Kodi now: { text, fill }.
    readonly property var badges: {
        const it = item
        const out = []
        switch (it.timerState) {
        case "recording": out.push({ text: Kodi.localize(19043), fill: "#d0443a" }); break
        case "scheduled": out.push({ text: "Scheduled", fill: "#33ffffff" }); break
        case "conflict": out.push({ text: Kodi.localize(19276), fill: "#b87a1c" }); break
        case "disabled": out.push({ text: Kodi.localize(13106), fill: "#22ffffff" }); break
        case "error": out.push({ text: Kodi.localize(257), fill: "#b87a1c" }); break
        }
        if (it.hasRecording && it.timerState !== "recording")
            out.push({ text: "Recorded", fill: "#33ffffff" })
        if (it.isNew)
            out.push({ text: Kodi.localize(842), fill: Style.accent })
        return out
    }

    // The credits under the plot: { label, value }.
    readonly property var credits: {
        const it = item
        const out = []
        const add = (id, value) => { if (value) out.push({ label: Kodi.localize(id), value: value }) }
        add(20339, it.director)
        add(20417, it.writer)
        it.key
        const cast = shown.infoRevision >= 0 ? shown.infoLater(0, "ListItem.Cast") : ""
        add(206, cast.split("\n").filter(s => s).slice(0, 4).join(", "))
        return out
    }

    // Kodi's buttons, in Estuary's order, while Kodi shows them.
    ControlState { id: switchButton; controlId: 5 }
    ControlState { id: playProgramme; controlId: 10 }
    ControlState { id: playRecording; controlId: 8 }
    ControlState { id: record; controlId: 6 }
    ControlState { id: addTimer; controlId: 9 }
    ControlState { id: reminder; controlId: 11 }
    ControlState { id: similar; controlId: 4 }
    ControlState { id: fanartButton; controlId: 102 }

    readonly property var actionList: {
        const out = []
        const add = (control, icon, run) => {
            if (control.exists && control.visible)
                out.push({ label: control.label, icon: icon, run: run || (() => shown.click(control.controlId)) })
        }
        add(switchButton, "icons/infodialogs/launch.png")
        add(playProgramme, "icons/infodialogs/cinema.png")
        add(playRecording, "icons/infodialogs/play_record.png")
        add(record, "icons/infodialogs/record.png")
        add(addTimer, "icons/infodialogs/timer.png")
        add(reminder, "icons/infodialogs/bell.png")
        add(similar, "icons/infodialogs/similar.png")
        if (fanart)
            add(fanartButton, "icons/infodialogs/image.png", () => dialog.panel = "fanart")
        return out
    }

    function step(by) {
        actions.currentIndex = Math.max(0, Math.min(actions.count - 1, actions.currentIndex + by))
    }

    Keys.onPressed: event => {
        if (!started || leaving.running) {
            event.accepted = event.key !== Qt.Key_Back
            return
        }
        if (panel !== "") {
            // Back and select close a panel; up and down scroll the plot
            switch (event.key) {
            case Qt.Key_Back:
            case Qt.Key_Return:
            case Qt.Key_Enter:
                panel = ""
                event.accepted = true
                return
            case Qt.Key_Up:
            case Qt.Key_Down:
                if (panel === "plot") {
                    const max = Math.max(0, fullPlot.contentHeight - fullPlot.height)
                    fullPlot.contentY = Math.max(0, Math.min(max, fullPlot.contentY + (event.key === Qt.Key_Down ? 140 : -140)))
                }
                event.accepted = true
                return
            default:
                event.accepted = [Qt.Key_Left, Qt.Key_Right].includes(event.key)
                return
            }
        }
        switch (event.key) {
        case Qt.Key_Left:
        case Qt.Key_Right:
            event.accepted = true
            if (section === "actions")
                step(event.key === Qt.Key_Left ? -1 : 1)
            break
        case Qt.Key_Up:
            event.accepted = true
            if (section === "actions" && plot.text !== "")
                section = "plot"
            break
        case Qt.Key_Down:
            event.accepted = true
            if (section === "plot")
                section = "actions"
            break
        case Qt.Key_Return:
        case Qt.Key_Enter:
            event.accepted = true
            if (section === "plot") {
                fullPlot.contentY = 0
                panel = "plot"
            } else if (section === "actions" && actions.currentIndex >= 0 && actions.currentIndex < actionList.length) {
                actionList[actions.currentIndex].run()
            }
            break
        default:
            // Back, info and the rest are the dialog's
            event.accepted = false
        }
    }
}

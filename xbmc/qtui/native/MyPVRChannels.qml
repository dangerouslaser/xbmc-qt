/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// TV channels (and radio's): the group's channels with what is on, the focused
// one's programme and what comes after it. Left opens the groups; Up from the
// first channel the header, which also goes to the guide.
FocusScope {
    id: win

    property bool open
    // Opened, or shown again: on the channel playing.
    onOpenChanged: if (open && tv.count > 0) list.currentIndex = Math.max(tv.playing, 0)

    readonly property bool radio: kodiWindowId === 10705
    // The time as it is made and while shown; hidden, it does not follow the clock.
    property real now
    Binding on now { when: win.visible; value: win.visible ? Kodi.clock.now.getTime() : win.now; restoreMode: Binding.RestoreNone }
    Component.onCompleted: now = Kodi.clock.now.getTime()

    // What the focused row shows, from its delegate.
    readonly property Item row: list.currentItem
    readonly property int rowRev: row ? row.rev : 0
    readonly property int nowIndex: row ? row.nowIndex : -1
    readonly property var current: row ? row.current : null

    property int headerFocus: -1
    property string digits: ""

    // The row's programme on at time; -1 if none
    function programmeAt(row, time) {
        const i = tv.programmeAt(row, time)
        return i < tv.programmeCount(row) && tv.programmeStart(row, i) <= time ? i : -1
    }
    function progress(p) {
        return p ? Math.min(Math.max((now - p.start) / (p.end - p.start), 0), 1) : 0
    }
    function minutesLeft(p) {
        return Math.ceil(Math.max(p.end - now, 0) / 60000) + " min left"
    }

    // The programmes of the rows on screen and a page around them, from now
    // on: asked for once the list rests.
    property real wantedFrom: 0
    function wantGuide() {
        const first = Math.floor(list.contentY / list.stride)
        const rows = Math.ceil(list.height / list.stride)
        wantedFrom = now
        tv.want(first - rows, first + 2 * rows, now, now + 8 * 3600000)
    }
    Delay { id: wantLater; interval: 120; onTriggered: win.wantGuide() }

    // Rows whose guide changed read it while the frame stays under
    // frameTarget ms (the rest of the frame after the reads as the last
    // frames took it), one row at least, the focused row first and then
    // outward. While keys come, under keyTarget: what a key starts runs in
    // the next frames unseen by it.
    property real frameTarget: 8
    property real keyTarget: 4
    property real keyAt: 0
    property real frameTail: 4
    property real readEnd: 0
    Connections {
        target: win.Window.window
        function onAfterFrameEnd() {
            const tail = Date.now() - win.readEnd
            // a frame drawn in the same tick as the reader's last run
            if (win.readEnd > 0 && tail < 50)
                win.frameTail += (tail - win.frameTail) / 4
            win.readEnd = 0
        }
    }
    property var stale: []
    function read(row) {
        if (stale.indexOf(row) < 0)
            stale.push(row)
        reader.running = true
    }
    FrameAnimation {
        id: reader
        onTriggered: {
            const start = Date.now()
            const target = start - win.keyAt < 200 ? win.keyTarget : win.frameTarget
            const until = start + target - win.frameTail
            const at = list.currentIndex
            const rows = win.stale.filter(r => r && r.stale)
            rows.sort((a, b) => Math.abs(a.index - at) - Math.abs(b.index - at))
            let i = 0
            while (i < rows.length && (i === 0 || Date.now() < until))
                rows[i++].fetch()
            win.stale = rows.slice(i)
            running = win.stale.length > 0
            win.readEnd = Date.now()
        }
    }
    onNowChanged: if (now - wantedFrom > 30 * 60000) wantGuide()

    TvModel {
        id: tv
        radio: win.radio
        onChannelsReset: {
            list.currentIndex = -1
            list.contentY = 0
            list.currentIndex = Math.max(tv.playing, 0)
            win.wantGuide()
        }
    }

    // Held Up/Down as the library's lists: from 10 rows a second to 30, or the
    // list in 7 seconds, over 3 seconds held.
    property bool fast: false
    property int lastHold: 0
    property real heldRows: 0
    function stepsHeld(event) {
        const hold = Kodi.holdTime
        if (!event.isAutoRepeat || hold <= 100) {
            lastHold = hold
            heldRows = 0
            return 1
        }
        fast = true
        fastEnd.restart()
        const speed = Math.min(1, (hold - 100) / 2900)
        const duration = Math.min(Math.max(0, hold - lastHold), 50)
        lastHold = hold
        const most = Math.max(duration * 0.03, duration * 0.001 * tv.count / 7)
        heldRows += Math.max(duration * 0.01, speed * most)
        const steps = Math.floor(heldRows)
        heldRows -= steps
        return steps
    }
    Delay { id: fastEnd; interval: 250; onTriggered: { win.fast = false; win.wantGuide() } }

    // A channel number typed: that channel, once the digits rest.
    Delay {
        id: digitsDone
        interval: 1500
        onTriggered: {
            const i = tv.indexOfNumber(win.digits)
            if (i >= 0)
                list.currentIndex = i
            win.digits = ""
        }
    }
    Connections {
        target: Kodi
        function onActionTriggered(action) {
            if (!win.activeFocus || groups.open)
                return
            const id = action.id
            // REMOTE_0..9; next and previous channel group
            if (id >= 58 && id <= 67) {
                win.digits = (win.digits + (id - 58)).slice(-5)
                digitsDone.restart()
                action.accepted = true
            } else if (id === 186 || id === 187) {
                const i = tv.groups.findIndex(g => g.id === tv.group)
                const n = tv.groups.length
                if (n > 0)
                    tv.group = tv.groups[(i + (id === 186 ? 1 : n - 1)) % n].id
                action.accepted = true
            } else if (id === 80 && win.headerFocus < 0 && tv.count > 0) {
                // Delete hides the channel, as Kodi's channel list does
                tv.act(list.currentIndex, 0, "hide")
                action.accepted = true
            }
        }
    }

    Keys.onPressed: event => {
        keyAt = Date.now()
        if (groups.open) {
            groups.key(event)
            event.accepted = true
            return
        }
        if (headerFocus >= 0) {
            event.accepted = true
            switch (event.key) {
            case Qt.Key_Left: headerFocus = Math.max(headerFocus - 1, 0); break
            case Qt.Key_Right: headerFocus = Math.min(headerFocus + 1, header.count - 1); break
            case Qt.Key_Down: case Qt.Key_Back: headerFocus = -1; break
            case Qt.Key_Return: case Qt.Key_Enter:
                if (header.activate(headerFocus))
                    groups.show()
                break
            default: event.accepted = false
            }
            return
        }
        event.accepted = true
        switch (event.key) {
        case Qt.Key_Up:
            if (list.currentIndex <= 0 && !event.isAutoRepeat) {
                headerFocus = header.groupIndex
                break
            }
            // fall through
        case Qt.Key_Down: {
            const steps = stepsHeld(event) * (event.key === Qt.Key_Down ? 1 : -1)
            list.currentIndex = Math.min(Math.max(list.currentIndex + steps, 0), tv.count - 1)
            break
        }
        case Qt.Key_PageUp:
        case Qt.Key_PageDown: {
            const page = Math.floor(list.height / list.stride)
            list.currentIndex = Math.min(Math.max(list.currentIndex + (event.key === Qt.Key_PageDown ? page : -page), 0), tv.count - 1)
            break
        }
        case Qt.Key_Home: list.currentIndex = 0; break
        case Qt.Key_End: list.currentIndex = tv.count - 1; break
        case Qt.Key_Left: groups.show(); break
        case Qt.Key_Return: case Qt.Key_Enter: tv.act(list.currentIndex, 0, "select"); break
        case Qt.Key_Info: tv.act(list.currentIndex, 0, "info"); break
        case Qt.Key_Menu: tv.act(list.currentIndex, 0, "menu"); break
        case Qt.Key_MediaPlay: tv.act(list.currentIndex, 0, "switch"); break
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
        visible: !groups.open
        current: "channels"
        radio: win.radio
        recordings: tv.recordings
        timers: tv.timers
        groupName: tv.groupName
        groupCount: tv.count
        position: tv.count > 0 ? (list.currentIndex + 1) + " of " + tv.count : ""
        focused: win.headerFocus
    }
    Text {
        anchors.right: parent.right
        anchors.rightMargin: 80
        y: 6
        text: Style.clockOf(win.now)
        font.family: Style.thinFont
        font.pixelSize: 64
        color: Style.text
    }

    // The focused channel: what is on, how far, and what comes after.
    Item {
        id: details
        x: 80
        y: 150
        width: 540
        height: 890
        visible: win.row !== null
        opacity: win.fast ? 0.15 : 1
        Behavior on opacity { NumberAnimation { duration: Style.quick } }

        TvLogo {
            width: 256
            height: 160
            source: win.row ? win.row.icon : ""
            name: win.row ? win.row.name : ""
        }
        Row {
            y: 188
            spacing: 14
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: win.row ? win.row.number + "   " + win.row.name : ""
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 22
                font.letterSpacing: 2
                font.capitalization: Font.AllUppercase
                color: Style.dimText
            }
            Badge {
                anchors.verticalCenter: parent.verticalCenter
                visible: list.currentIndex === tv.playing
                text: "PLAYING"
            }
        }
        Text {
            id: title
            y: 226
            width: parent.width
            text: win.current ? win.current.title : win.row ? win.row.name : ""
            font.family: Style.boldFont
            font.bold: true
            font.pixelSize: 46
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            elide: Text.ElideRight
            color: Style.text
        }
        Column {
            id: facts
            anchors.top: title.bottom
            anchors.topMargin: 12
            width: parent.width
            spacing: 12
            Row {
                spacing: 18
                Text {
                    text: win.current ? Style.clockOf(win.current.start) + " \u2013 " + Style.clockOf(win.current.end) : ""
                    font.family: Style.font
                    font.pixelSize: 24
                    color: Style.text
                }
                Text {
                    text: win.current ? win.minutesLeft(win.current) : ""
                    font.family: Style.font
                    font.pixelSize: 24
                    color: Style.accent
                }
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: win.row !== null && win.row.archive
                    width: catchupText.width + 20
                    height: 28
                    color: "transparent"
                    border.color: Style.dimText
                    border.width: 2
                    Text {
                        id: catchupText
                        anchors.centerIn: parent
                        text: "CATCHUP"
                        font.family: Style.boldFont
                        font.bold: true
                        font.pixelSize: 15
                        font.letterSpacing: 1.5
                        color: Style.dimText
                    }
                }
            }
            Rectangle {
                visible: win.current !== null
                width: 360
                height: 5
                color: "#38ffffff"
                Rectangle {
                    width: parent.width * win.progress(win.current)
                    height: parent.height
                    color: Style.accent
                }
            }
            Text {
                width: parent.width
                text: win.current ? win.current.plot : ""
                font.family: Style.font
                font.pixelSize: 24
                lineHeight: 1.15
                wrapMode: Text.WordWrap
                maximumLineCount: 4
                elide: Text.ElideRight
                color: "#d8f0f0f0"
            }
        }
        Column {
            anchors.top: facts.bottom
            anchors.topMargin: 34
            width: parent.width
            spacing: 10
            visible: next.count > 0
            Text {
                text: Kodi.localize(19031)
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 20
                font.letterSpacing: 2
                font.capitalization: Font.AllUppercase
                color: Style.dimText
            }
            Repeater {
                id: next
                model: win.nowIndex >= 0 ? Math.min(4, tv.programmeCount(win.row.index) - win.nowIndex - 1) : 0
                Row {
                    required property int index
                    readonly property int at: win.nowIndex + 1 + index
                    Text {
                        width: 150
                        text: { win.rowRev; return Style.clockOf(tv.programmeStart(win.row.index, parent.at)) }
                        font.family: Style.font
                        font.pixelSize: 24
                        color: Style.dimText
                    }
                    Text {
                        width: 390
                        text: { win.rowRev; return tv.programmeTitle(win.row.index, parent.at) }
                        font.family: Style.font
                        font.pixelSize: 24
                        elide: Text.ElideRight
                        color: Style.text
                    }
                }
            }
        }
    }

    // The group's channels.
    ListView {
        id: list
        x: 700
        y: 150
        width: 1140
        height: 890
        clip: true
        spacing: 8
        model: tv
        highlightRangeMode: ListView.NoHighlightRange
        highlightFollowsCurrentItem: false
        boundsBehavior: Flickable.StopAtBounds
        cacheBuffer: 200
        interactive: false

        // The focused row stays two rows from the top and three from the
        // bottom; scrolled there at once while a key is held or a page away.
        readonly property real stride: 96
        onCurrentIndexChanged: {
            if (currentIndex < 0)
                return
            const top = currentIndex * stride
            let to = contentY
            if (top < contentY + 2 * stride)
                to = top - 2 * stride
            else if (top + stride > contentY + height - 3 * stride)
                to = top + stride - height + 3 * stride
            to = Math.max(0, Math.min(to, count * stride - spacing - height))
            scroll.stop()
            if (win.fast || Math.abs(to - contentY) > height) {
                contentY = to
            } else if (to !== contentY) {
                scroll.to = to
                scroll.start()
            }
            if (!win.fast)
                wantLater.restart()
        }
        NumberAnimation { id: scroll; target: list; property: "contentY"; duration: 160; easing.type: Easing.OutCubic }

        delegate: Item {
            id: channel
            required property int index
            required property string number
            required property string name
            required property string icon
            required property bool archive
            required property bool recording
            required property int guide
            // Its programmes are read from tv by index (rev changes when the
            // row takes them up): on creation; after a guide answer, by the
            // window's reader.
            property int rev: 0
            property bool stale: false
            function fetch() {
                stale = false
                ++rev
            }
            onGuideChanged: {
                stale = true
                win.read(channel)
            }
            Component.onCompleted: fetch()
            readonly property bool lit: ListView.isCurrentItem && !groups.open && win.headerFocus < 0
            readonly property int nowIndex: { rev; return win.programmeAt(index, win.now) }
            readonly property var current: {
                rev
                const i = nowIndex
                return i < 0 ? null : { start: tv.programmeStart(index, i), end: tv.programmeEnd(index, i),
                                        title: tv.programmeTitle(index, i), plot: tv.programmePlot(index, i) }
            }
            width: list.width
            height: 88

            Rectangle {
                anchors.fill: parent
                color: channel.lit ? Style.accent : "#b0182226"
            }
            // the channel that plays
            Rectangle {
                width: 6
                height: parent.height
                visible: channel.index === tv.playing
                color: channel.lit ? Style.text : Style.accent
            }
            TvLogo {
                x: 18
                y: 8
                width: 120
                height: 72
                source: channel.icon
                name: channel.name
                initialsSize: 26
            }
            Text {
                x: 156
                y: 14
                width: 80
                text: channel.number
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 26
                color: channel.lit ? Style.text : Style.accent
            }
            Text {
                x: 238
                y: 12
                width: 512
                text: channel.name
                font.family: Style.font
                font.pixelSize: 28
                elide: Text.ElideRight
                color: Style.text
            }
            Text {
                x: 238
                y: 48
                width: 592
                text: channel.current ? channel.current.title : ""
                font.family: Style.font
                font.pixelSize: 23
                elide: Text.ElideRight
                color: channel.lit ? Style.text : "#c8f0f0f0"
            }
            Text {
                anchors.right: parent.right
                anchors.rightMargin: 24
                y: 16
                text: channel.current ? win.minutesLeft(channel.current) : ""
                font.family: Style.font
                font.pixelSize: 22
                color: channel.lit ? Style.text : Style.dimText
            }
            Text {
                anchors.right: parent.right
                anchors.rightMargin: 24
                y: 50
                visible: channel.archive || channel.recording
                text: channel.recording ? "REC" : "CATCHUP"
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 15
                font.letterSpacing: 1.5
                color: channel.lit ? Style.text : channel.recording ? "#ff4040" : Style.dimText
            }
            Rectangle {
                visible: channel.current !== null
                x: 238
                y: parent.height - 5
                width: 592
                height: 3
                color: channel.lit ? "#50ffffff" : "#26ffffff"
                Rectangle {
                    width: parent.width * win.progress(channel.current)
                    height: parent.height
                    color: channel.lit ? Style.text : Style.accent
                }
            }
        }
    }

    // Where the list is, on its right edge.
    Rectangle {
        x: 1852
        y: 150
        width: 4
        height: 890
        visible: list.contentHeight > list.height
        color: "#20ffffff"
        Rectangle {
            width: parent.width
            height: Math.max(40, parent.height * list.height / Math.max(list.contentHeight, 1))
            y: (parent.height - height) * Math.min(Math.max(list.contentY / Math.max(list.contentHeight - list.height, 1), 0), 1)
            color: win.fast ? Style.accent : Style.dimText
        }
    }

    // A held key: the number passing, by the focused row.
    Rectangle {
        visible: win.fast && win.row !== null
        x: list.x - width - 24
        y: win.row ? Math.min(Math.max(list.y + win.row.y - list.contentY + 44 - height / 2, list.y), list.y + list.height - height) : list.y
        width: 220
        height: 110
        color: Style.dialog
        border.color: Style.accent
        border.width: 3
        Text {
            anchors.centerIn: parent
            text: win.row ? win.row.number : ""
            font.family: Style.boldFont
            font.bold: true
            font.pixelSize: 54
            color: Style.text
        }
    }

    // A channel number being typed.
    Rectangle {
        visible: win.digits !== ""
        anchors.right: parent.right
        anchors.rightMargin: 80
        y: 96
        width: digitsRow.width + 32
        height: 48
        color: Style.dialog
        border.color: Style.text
        border.width: 2
        Row {
            id: digitsRow
            anchors.centerIn: parent
            spacing: 14
            Text {
                anchors.baseline: digitsText.baseline
                text: Kodi.localize(19029)
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 20
                font.letterSpacing: 2
                font.capitalization: Font.AllUppercase
                color: Style.dimText
            }
            Text {
                id: digitsText
                text: win.digits + "_"
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 30
                color: Style.text
            }
        }
    }

    TvGroups {
        id: groups
        groups: tv.groups
        group: tv.group
        onChosen: id => { win.headerFocus = -1; tv.group = id }
    }
}

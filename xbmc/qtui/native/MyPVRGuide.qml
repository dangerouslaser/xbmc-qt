/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The TV guide (and radio's): the group's channels down, two and a half hours
// across. Up from the first channel reaches the header, which also goes to
// the channels window; Back goes back to now, and from now leaves.
FocusScope {
    id: win

    property bool open
    // Opened, or shown again: on the channel playing, at now.
    onOpenChanged: if (open && tv.count > 0) {
        list.currentIndex = Math.max(tv.playing, 0)
        backToNow()
    }

    readonly property bool radio: kodiWindowId === 10707
    // The time as it is made and while shown; hidden, it does not follow the clock.
    property real now
    Binding on now { when: win.visible; value: win.visible ? Kodi.clock.now.getTime() : win.now; restoreMode: Binding.RestoreNone }
    readonly property real minute: 60000
    readonly property real halfHour: 30 * minute
    property int headerFocus: -1

    // The grid: 2 h 30 min across, from viewStart.
    readonly property real x0: 440
    readonly property real gridWidth: width - 80 - x0
    readonly property real span: 150 * minute
    readonly property real pxPerMs: gridWidth / span
    property real viewStart: Math.floor(now / halfHour) * halfHour
    property real viewTarget: viewStart
    NumberAnimation { id: pan; target: win; property: "viewStart"; duration: 200; easing.type: Easing.OutCubic }
    function panTo(t) {
        viewTarget = t
        pan.stop()
        // a page or more away at once: a pan would make every row's cells on the way
        if (fast || Math.abs(t - viewStart) > span) {
            viewStart = t
        } else {
            pan.to = t
            pan.start()
        }
        if (t < wantedFrom + 4 * halfHour || t + span > wantedTo - 4 * halfHour)
            wantGuide()
    }
    readonly property real nowX: x0 + (now - viewStart) * pxPerMs

    // The cells are placed from a fixed origin, so that panning moves only
    // the rows' strips. A row keeps the cells of the time in view, and of
    // where a pan is going, and an hour either side; it changes by half
    // hours.
    property real origin: 0
    Component.onCompleted: {
        now = Kodi.clock.now.getTime()
        origin = Math.floor(now / halfHour) * halfHour - 48 * 60 * minute
    }
    readonly property real keptFrom: Math.floor(Math.min(viewStart, viewTarget) / halfHour) * halfHour - 2 * halfHour
    readonly property real keptTo: Math.ceil(Math.max(viewStart, viewTarget) / halfHour) * halfHour + span + 2 * halfHour
    readonly property string kept: keptFrom + "-" + keptTo
    readonly property real targetX: (viewTarget - origin) * pxPerMs
    readonly property int nowMinute: Math.floor(now / minute)

    // The rows' guide reads and pending cells, while the frame stays under
    // frameTarget ms (the rest of the frame after the filler as the last
    // frames took it), one step at least: what is in view first, the
    // focused row first and then outward. While keys come, under
    // keyTarget: what a key starts runs in the next frames unseen by it.
    property real frameTarget: 8
    property real keyTarget: 4
    property real keyAt: 0
    property real frameTail: 4
    property real fillEnd: 0
    property bool owed: false
    Connections {
        target: win.Window.window
        function onAfterFrameEnd() {
            const tail = Date.now() - win.fillEnd
            // a frame drawn in the same tick as the filler's last run
            if (win.fillEnd > 0 && tail < 50)
                win.frameTail += (tail - win.frameTail) / 4
            win.fillEnd = 0
        }
    }
    property var filling: []
    function fill(row) {
        if (filling.indexOf(row) < 0)
            filling.push(row)
        filler.running = true
    }
    FrameAnimation {
        id: filler
        onTriggered: {
            const start = Date.now()
            const target = start - win.keyAt < 200 ? win.keyTarget : win.frameTarget
            const until = start + target - win.frameTail
            win.owed = true
            const at = list.currentIndex
            // while the list runs, only the rows on screen
            const top = list.contentY, bottom = top + list.height
            const rows = win.filling.filter(r => r && (r.stale || r.pending.length > 0)
                                                 && (!win.fast || r.y + r.height > top && r.y < bottom))
            rows.sort((a, b) => Math.abs(a.index - at) - Math.abs(b.index - at))
            // what is in view on every row, then the rest
            pass: for (const near of [true, false])
                for (const r of rows)
                    if (!r.work(until, near))
                        break pass
            win.filling = win.filling.filter(r => r && (r.stale || r.pending.length > 0))
            running = win.filling.length > 0
            win.fillEnd = Date.now()
        }
    }

    // Focus: a channel row and one of its programmes, by id so that a guide
    // update keeps it; by its time while the row has no such programme. Up
    // and Down keep the time, as Kodi's guide does.
    readonly property Item row: list.currentItem
    property int focusId: 0
    property real focusTime: now
    readonly property int prog: {
        if (!row)
            return -1
        row.rev
        const r = row.index, n = tv.programmeCount(r)
        if (n === 0)
            return -1
        const i = tv.programmeIndex(r, focusId)
        return i >= 0 ? i : Math.min(tv.programmeAt(r, focusTime), n - 1)
    }
    readonly property var focused: {
        if (prog < 0)
            return null
        row.rev
        const r = row.index
        return { id: tv.programmeId(r, prog), start: tv.programmeStart(r, prog),
                 end: tv.programmeEnd(r, prog), title: tv.programmeTitle(r, prog),
                 episode: tv.programmeEpisode(r, prog), plot: tv.programmePlot(r, prog),
                 playable: tv.programmePlayable(r, prog), timer: tv.programmeTimer(r, prog) }
    }
    function focusOn(i) {
        if (!row || i < 0 || i >= tv.programmeCount(row.index))
            return
        const r = row.index
        focusId = tv.programmeId(r, i)
        focusTime = Math.max(tv.programmeStart(r, i), Math.min(focusTime, tv.programmeEnd(r, i) - 1))
    }
    function keepVisible() {
        const p = focused
        if (!p)
            return
        let t = viewTarget
        if (p.start < t)
            t = Math.max(Math.floor(p.start / halfHour) * halfHour, p.end - span)
        else if (p.start >= t + span - 15 * minute)
            t = Math.floor(p.start / halfHour) * halfHour - halfHour
        if (t !== viewTarget)
            panTo(t)
    }

    // The rows on screen and a page around them, over the time in view and
    // four hours either side: asked for once the list rests.
    property real wantedFrom: 0
    property real wantedTo: 0
    function wantGuide() {
        const first = Math.floor(list.contentY / list.stride)
        const rows = Math.ceil(list.height / list.stride)
        wantedFrom = viewTarget - 8 * halfHour
        wantedTo = viewTarget + span + 8 * halfHour
        tv.want(first - rows, first + 2 * rows, wantedFrom, wantedTo)
    }
    Delay { id: wantLater; interval: 120; onTriggered: win.wantGuide() }
    // while a key is held, for where the list is going
    Delay { id: wantHeld; interval: 150; onTriggered: win.wantGuide() }

    TvModel {
        id: tv
        radio: win.radio
        onNavigate: nav.show()
        onDatePicked: time => win.goTo(time)
        onChannelsReset: {
            list.currentIndex = -1
            list.contentY = 0
            win.focusId = 0
            win.focusTime = win.now
            list.currentIndex = Math.max(tv.playing, 0)
            win.wantGuide()
        }
    }

    // Held Up/Down as the channels window.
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

    function setRow(i) {
        focusId = 0
        focusTime = Math.max(focusTime, viewTarget)
        list.currentIndex = Math.min(Math.max(i, 0), tv.count - 1)
    }
    function backToNow() {
        focusId = 0
        focusTime = now
        panTo(Math.floor(now / halfHour) * halfHour)
    }
    // The guide's time as Kodi's guide window has it, from now at least; 0: not known yet.
    readonly property real rangeStart: tv.guideStart > 0 ? Math.min(tv.guideStart, now) : 0
    readonly property real rangeEnd: tv.guideEnd > 0 ? Math.max(tv.guideEnd, now) : 0
    // The programme at t on the focused row, t at the grid's left edge, within the guide's time.
    function goTo(t) {
        if (rangeEnd > 0)
            t = Math.max(rangeStart, Math.min(t, rangeEnd - 1))
        focusId = 0
        focusTime = t
        let at = Math.floor(t / halfHour) * halfHour
        if (rangeEnd > 0)
            at = Math.max(Math.floor(rangeStart / halfHour) * halfHour,
                          Math.min(at, Math.ceil(rangeEnd / halfHour) * halfHour - span))
        panTo(at)
    }
    // Navigate's jumps, as Kodi's guide controls make them.
    function navigate(what) {
        const twelveHours = 12 * 60 * minute
        switch (what) {
        case "first": goTo(rangeStart > 0 ? rangeStart : focusTime); break
        case "back": goTo(focusTime - twelveHours); break
        case "now": goTo(now); break
        case "forward": goTo(focusTime + twelveHours); break
        case "last": goTo(rangeEnd > 0 ? rangeEnd - 1 : focusTime); break
        case "date": tv.act(list.currentIndex, focused ? focused.id : 0, "pickdate"); break
        case "firstChannel": setRow(0); break
        case "playingChannel": if (tv.playing >= 0) setRow(tv.playing); break
        case "lastChannel": setRow(tv.count - 1); break
        }
    }
    readonly property bool atNow: viewTarget === Math.floor(now / halfHour) * halfHour
                                  && (!focused || focused.start <= now && now < focused.end)

    // What Select does with the focused programme, by Kodi's guide setting
    // (EPG_SELECT_ACTION_*, Show information by default).
    readonly property var selectSetting: Kodi.settings.setting("epg.selectaction")
    readonly property bool onNow: focused !== null && focused.start <= now && now < focused.end
    readonly property string selectAction: {
        if (!focused)
            return ""
        switch (selectSetting.exists ? selectSetting.value : 2) {
        case 0: return "menu"
        case 1: return onNow ? "live" : "switch"
        case 3: return focused.timer ? "untimer" : "rec"
        case 4: return "recording"
        case 5: return onNow ? "live" : focused.playable ? "start" : focused.end <= now ? "none"
                                                              : focused.timer ? "timer" : "record"
        default: return "info"
        }
    }

    Connections {
        target: Kodi
        function onActionTriggered(action) {
            if (!win.activeFocus)
                return
            const id = action.id
            // Kodi's guide controls (the keyboard's n) would move guilib's grid: Navigate's sheet
            if (id === 122 && action.name.replace(/\s/g, "").toLowerCase().startsWith("activatewindow(pvrguidecontrols")) {
                if (!groups.open)
                    nav.show()
                action.accepted = true
                return
            }
            if (groups.open)
                return
            // REMOTE_0..9: a channel number for Navigate
            if (nav.open) {
                if (id >= 58 && id <= 67) {
                    nav.digit(id - 58)
                    action.accepted = true
                }
                return
            }
            // REMOTE_0 is Back held here: back to now
            if (id === 58) {
                win.backToNow()
                action.accepted = true
            } else if (id === 186 || id === 187) {
                const i = tv.groups.findIndex(g => g.id === tv.group)
                const n = tv.groups.length
                if (n > 0)
                    tv.group = tv.groups[(i + (id === 186 ? 1 : n - 1)) % n].id
                action.accepted = true
            } else if ((id === 170 || id === 191) && win.headerFocus < 0 && win.focused) {
                // Record and the timer rule on the focused programme, as Kodi's guide does
                tv.act(list.currentIndex, win.focused.id, id === 170 ? "record" : "timerrule")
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
        if (nav.open) {
            nav.key(event)
            event.accepted = true
            return
        }
        event.accepted = true
        if (headerFocus >= 0) {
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
        switch (event.key) {
        case Qt.Key_Up:
            if (list.currentIndex <= 0 && !event.isAutoRepeat) {
                headerFocus = header.groupIndex
                break
            }
            // fall through
        case Qt.Key_Down:
            setRow(list.currentIndex + stepsHeld(event) * (event.key === Qt.Key_Down ? 1 : -1))
            break
        case Qt.Key_Home: setRow(0); break
        case Qt.Key_End: setRow(tv.count - 1); break
        case Qt.Key_PageUp:
        case Qt.Key_PageDown: {
            const page = Math.floor(list.height / list.stride)
            setRow(list.currentIndex + (event.key === Qt.Key_PageDown ? page : -page))
            break
        }
        case Qt.Key_Left:
        case Qt.Key_Right:
            if (prog >= 0) {
                focusOn(Math.min(Math.max(prog + (event.key === Qt.Key_Right ? 1 : -1), 0), tv.programmeCount(row.index) - 1))
                focusTime = focused.start
                keepVisible()
            }
            break
        case Qt.Key_Back:
            if (atNow)
                event.accepted = false
            else
                backToNow()
            break
        case Qt.Key_Return: case Qt.Key_Enter:
            if (focused)
                tv.act(list.currentIndex, focused.id, "select")
            break
        case Qt.Key_Info:
            if (focused)
                tv.act(list.currentIndex, focused.id, "info")
            break
        case Qt.Key_Menu:
            tv.act(list.currentIndex, focused ? focused.id : 0, "guidemenu")
            break
        case Qt.Key_MediaPlay:
            if (focused)
                tv.act(list.currentIndex, focused.id, "switch")
            break
        default:
            event.accepted = false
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
        current: "guide"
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

    function duration(ms) {
        const m = Math.round(ms / minute)
        return m < 60 ? m + " min" : Math.floor(m / 60) + " h" + (m % 60 ? " " + m % 60 + " min" : "")
    }
    // Today, Yesterday, Tomorrow, or the weekday and date.
    function dayOf(t) {
        const day = ms => new Date(ms).setHours(0, 0, 0, 0)
        const d = Math.round((day(t) - day(now)) / 86400000)
        if (d >= -1 && d <= 1)
            return Kodi.localize(d === 0 ? 33006 : d === 1 ? 33007 : 35346)
        return Kodi.localize(11 + (new Date(t).getDay() + 6) % 7) + " " + Style.dateOf(t, false)
    }

    // The focused programme, and what Select does with it.
    Item {
        id: details
        x: 80
        y: 104
        width: parent.width - 160
        height: 230
        visible: win.row !== null
        opacity: win.fast ? 0.15 : 1
        Behavior on opacity { NumberAnimation { duration: Style.quick } }

        TvLogo {
            width: 200
            height: 120
            source: win.row ? win.row.icon : ""
            name: win.row ? win.row.name : ""
        }
        Column {
            x: 230
            width: parent.width - 230 - 420
            spacing: 6
            Text {
                text: win.row ? win.row.number + "   " + win.row.name + (win.row.archive ? "   \u00b7   Catchup" : "") : ""
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 20
                font.letterSpacing: 2
                font.capitalization: Font.AllUppercase
                color: Style.dimText
            }
            Text {
                width: parent.width
                text: win.focused ? win.focused.title : win.row ? win.row.name : ""
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 44
                elide: Text.ElideRight
                color: Style.text
            }
            Text {
                visible: win.focused !== null
                text: win.focused ? win.dayOf(win.focused.start) + "   " + Style.clockOf(win.focused.start) + " \u2013 " + Style.clockOf(win.focused.end)
                                    + "   \u00b7   " + win.duration(win.focused.end - win.focused.start)
                                    + (win.focused.episode ? "   \u00b7   " + win.focused.episode : "") : ""
                font.family: Style.font
                font.pixelSize: 24
                color: Style.text
            }
            Text {
                width: parent.width
                text: win.focused ? win.focused.plot : ""
                font.family: Style.font
                font.pixelSize: 23
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                elide: Text.ElideRight
                color: "#d8f0f0f0"
            }
        }
        // What Select does.
        Rectangle {
            anchors.right: parent.right
            y: 40
            visible: win.selectAction !== ""
            width: 380
            height: 64
            // an action that plays or records is filled; one that shows something is outlined
            readonly property bool strong: win.selectAction !== "none" && win.selectAction !== "info"
                                           && win.selectAction !== "menu"
            readonly property bool can: win.selectAction !== "none"
            color: strong ? Style.accent : "transparent"
            border.color: strong ? Style.accent : can ? Style.text : "#50f0f0f0"
            border.width: 2
            Text {
                anchors.centerIn: parent
                text: {
                    switch (win.selectAction) {
                    case "live": return list.currentIndex === tv.playing ? "\u25cf  Watching" : "\u25cf  Watch live"
                    case "switch": return Kodi.localize(36426)
                    case "info": return Kodi.localize(36427)
                    case "menu": return Kodi.localize(36425)
                    case "rec": return "\u25cf  " + Kodi.localize(264)
                    case "untimer": return Kodi.localize(19060)
                    case "recording": return "\u25b6  " + Kodi.localize(19687)
                    case "start": return "\u25b6  Play from start"
                    case "none": return "Ended \u00b7 no catchup"
                    case "timer": return "\u25cf  Timer set"
                    default: return "Record or switch"
                    }
                }
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 22
                font.letterSpacing: 1.5
                font.capitalization: Font.AllUppercase
                color: parent.can ? Style.text : Style.dimText
            }
        }
        Text {
            anchors.right: parent.right
            y: 116
            visible: win.focused !== null && win.focused.start > win.now
            text: win.focused ? "Starts in " + win.duration(win.focused.start - win.now) : ""
            font.family: Style.font
            font.pixelSize: 22
            color: Style.dimText
        }
    }

    // Times across the top of the grid.
    Item {
        id: timeline
        x: win.x0
        y: 362
        width: win.gridWidth
        height: 44
        clip: true
        Repeater {
            model: 7
            Item {
                required property int index
                readonly property real t: Math.floor(win.viewStart / win.halfHour) * win.halfHour + index * win.halfHour
                readonly property bool midnight: new Date(t).getHours() === 0 && new Date(t).getMinutes() === 0
                x: (t - win.viewStart) * win.pxPerMs
                Rectangle { width: 2; height: 44; color: "#30ffffff" }
                Text {
                    x: 12
                    y: 6
                    text: Style.clockOf(parent.t) + (parent.midnight ? "   " + win.dayOf(parent.t) : "")
                    font.family: Style.font
                    font.pixelSize: 22
                    color: Style.dimText
                }
            }
        }
    }
    Text {
        x: 80
        y: 368
        text: win.dayOf(win.viewStart + win.span / 2)
        font.family: Style.boldFont
        font.bold: true
        font.pixelSize: 22
        font.letterSpacing: 2
        font.capitalization: Font.AllUppercase
        color: Style.dimText
    }

    // The rows: a channel and its programmes in view.
    ListView {
        id: list
        x: 80
        y: 414
        width: parent.width - 160
        height: 1040 - y
        clip: true
        spacing: 4
        model: tv
        interactive: false
        cacheBuffer: 160
        reuseItems: true
        boundsBehavior: Flickable.StopAtBounds
        highlightRangeMode: ListView.NoHighlightRange
        highlightFollowsCurrentItem: false

        // The focused row stays two rows from either edge; scrolled there at
        // once while a key is held or a page away.
        readonly property real stride: 76
        onCurrentIndexChanged: {
            if (currentIndex < 0)
                return
            const top = currentIndex * stride
            let to = contentY
            if (top < contentY + 2 * stride)
                to = top - 2 * stride
            else if (top + stride > contentY + height - 2 * stride)
                to = top + stride - height + 2 * stride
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
            else if (!wantHeld.running)
                wantHeld.restart()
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
            // row takes them up): on creation and reuse; after a guide
            // answer, by the filler.
            property int rev: 0
            property bool stale: false
            function fetch() {
                stale = false
                ++rev
                update()
            }
            readonly property bool current: ListView.isCurrentItem
            // The cells of the time kept (win.keptFrom to win.keptTo), by id:
            // pooled, so that panning and a new channel reuse them, and
            // placed by the window's filler a few at a time, nearest the
            // focus first.
            property var cells: ({})
            property var spare: []
            property var spareLabels: []
            property var pending: []
            property Item litCell: null
            // pending: indices of the programmes to place
            function update() {
                const row = index, n = tv.programmeCount(row)
                const to = win.keptTo
                const a = win.viewTarget, b = win.viewTarget + win.span
                const kept = {}
                const todo = [], away = []
                for (let i = tv.programmeAt(row, win.keptFrom); i < n; ++i) {
                    const start = tv.programmeStart(row, i)
                    if (start >= to)
                        break
                    const id = tv.programmeId(row, i)
                    kept[id] = true
                    const c = cells[id]
                    if (!c || c.stamp !== tv.programmeStamp(row, i)) {
                        const end = tv.programmeEnd(row, i)
                        away.push(end <= a ? a - end : start >= b ? start - b : 0)
                        todo.push(i)
                    }
                }
                for (const id in cells)
                    if (!kept[id])
                        release(id)
                // what is in view first, then outward from it
                const order = todo.map((i, k) => k)
                order.sort((x, y) => away[x] - away[y])
                pending = order.map(k => todo[k])
                if (todo.length > 0)
                    win.fill(channel)
            }
            function release(id) {
                const c = cells[id]
                delete cells[id]
                c.placed = false
                c.visible = false
                if (c === litCell)
                    litCell = null
                if (c.label) {
                    c.label.cell = null
                    spareLabels.push(c.label)
                    c.label = null
                }
                spare.push(c)
            }
            // Reads the guide if stale, then places what is pending (only
            // what is in view if near) until the time given (Date.now()) and
            // while a step is owed; false when out of time.
            function work(until, near) {
                if (stale) {
                    if (Date.now() >= until && !win.owed)
                        return false
                    win.owed = false
                    fetch()
                }
                const a = Math.min(win.viewStart, win.viewTarget)
                const b = Math.max(win.viewStart, win.viewTarget) + win.span
                for (let i = 0; i < pending.length && (Date.now() < until || win.owed); )
                    if (!near || tv.programmeEnd(index, pending[i]) > a && tv.programmeStart(index, pending[i]) < b) {
                        win.owed = false
                        place(pending.splice(i, 1)[0])
                    } else
                        ++i
                return Date.now() < until || win.owed
            }
            function place(i) {
                const row = index, id = tv.programmeId(row, i)
                let c = cells[id]
                if (!c) {
                    c = spare.length > 0 ? spare.pop() : cellMaker.createObject(strip, { row: channel })
                    cells[id] = c
                }
                c.start = tv.programmeStart(row, i)
                c.end = tv.programmeEnd(row, i)
                c.title = tv.programmeTitle(row, i)
                c.playable = tv.programmePlayable(row, i)
                c.timer = tv.programmeTimer(row, i)
                c.stamp = tv.programmeStamp(row, i)
                c.past = c.end <= win.now
                c.lit = id === litId
                if (c.lit)
                    litCell = c
                c.placed = true
                c.visible = true
                title(c)
            }
            // a title only where one fits
            function title(c) {
                if (c.wide && !c.label) {
                    c.label = spareLabels.length > 0 ? spareLabels.pop() : labelMaker.createObject(titles)
                    c.label.cell = c
                } else if (!c.wide && c.label) {
                    c.label.cell = null
                    spareLabels.push(c.label)
                    c.label = null
                }
            }
            readonly property string kept: win.kept
            onKeptChanged: update()
            onGuideChanged: {
                stale = true
                win.fill(channel)
            }
            Component.onCompleted: fetch()
            ListView.onReused: fetch()
            ListView.onPooled: {
                stale = false
                pending = []
            }
            readonly property int nowMinute: win.nowMinute
            onNowMinuteChanged: {
                for (const id in cells) {
                    const c = cells[id]
                    c.past = c.end <= win.now
                }
            }
            onLitIdChanged: {
                if (litCell)
                    litCell.lit = false
                litCell = cells[litId] || null
                if (litCell)
                    litCell.lit = true
            }
            // the programme on now
            readonly property int onNow: {
                rev
                const t = win.now, i = tv.programmeAt(index, t)
                return i < tv.programmeCount(index) && tv.programmeStart(index, i) <= t ? i : -1
            }
            readonly property real onNowStart: { rev; return onNow >= 0 ? tv.programmeStart(index, onNow) : 0 }
            readonly property real onNowEnd: { rev; return onNow >= 0 ? tv.programmeEnd(index, onNow) : 0 }
            readonly property int onNowId: { rev; return onNow >= 0 ? tv.programmeId(index, onNow) : -1 }
            width: list.width
            height: 72
            // read and without programmes: the row itself has the focus
            readonly property bool lit: current && guide > 0 && win.focused === null && !groups.open
                                        && win.headerFocus < 0

            Rectangle {
                width: win.x0 - 80 - 8
                height: parent.height
                color: channel.lit ? Style.accent : channel.current ? "#d0263a42" : "#b0182226"
                Rectangle {
                    width: 6
                    height: parent.height
                    visible: channel.index === tv.playing
                    color: Style.accent
                }
                TvLogo {
                    x: 14
                    y: 8
                    width: 92
                    height: 56
                    source: channel.icon
                    name: channel.name
                    initialsSize: 21
                }
                Text {
                    x: 122
                    y: 7
                    text: channel.number
                    font.family: Style.boldFont
                    font.bold: true
                    font.pixelSize: 19
                    color: channel.lit ? Style.text : Style.accent
                }
                Text {
                    x: 122
                    y: 32
                    width: parent.width - 122 - 10
                    text: channel.name
                    font.family: Style.font
                    font.pixelSize: 23
                    elide: Text.ElideRight
                    color: Style.text
                }
            }

            // The cells on a strip that pans; a title that starts left of the
            // view is drawn from where the view's left edge is going, which
            // changes once a step rather than every frame.
            readonly property real litId: current && win.focused !== null && !groups.open && win.headerFocus < 0
                                          ? win.focused.id : -1
            Item {
                x: win.x0 - 80
                width: win.gridWidth
                height: parent.height
                clip: true
                Item {
                    id: strip
                    x: -(win.viewStart - win.origin) * win.pxPerMs
                    height: parent.height
                    // on now: how far
                    Rectangle {
                        z: 1
                        visible: channel.onNow >= 0
                        x: channel.onNow >= 0 ? (channel.onNowStart - win.origin) * win.pxPerMs : 0
                        y: parent.height - 4
                        width: channel.onNow >= 0 ? Math.max(Math.min((win.now - channel.onNowStart) * win.pxPerMs,
                                                                      (channel.onNowEnd - channel.onNowStart) * win.pxPerMs - 4), 0) : 0
                        height: 4
                        color: channel.onNow >= 0 && channel.onNowId === channel.litId ? Style.text : Style.accent
                    }
                    Item {
                        id: titles
                        z: 2
                    }
                }
            }
        }
    }

    // A cell of the guide, and the title of one wide enough for it.
    Component {
        id: cellMaker
        Rectangle {
            property real start
            property real end
            property string title
            property real stamp: -1
            property bool playable
            property bool timer
            property bool past
            property bool lit
            property Item label: null
            property Item row: null
            // placed in its row, not a spare (visible is also false while the window is hidden)
            property bool placed: false
            readonly property bool dim: past && !playable
            // follows the scale too: a window made ahead fills before it has its width
            readonly property bool wide: (end - start) * win.pxPerMs - 4 - 14 > 48
            onWideChanged: if (placed) row.title(this)
            visible: false
            x: (start - win.origin) * win.pxPerMs
            width: Math.max((end - start) * win.pxPerMs - 4, 0)
            height: 72
            color: lit ? Style.accent : past ? "#90141c20" : "#c01c2a30"
            // a timer on it
            Rectangle {
                visible: parent.timer
                x: parent.width - 24
                y: 16
                width: 12
                height: 12
                radius: 6
                color: parent.lit ? Style.text : "#ff4040"
            }
        }
    }
    Component {
        id: labelMaker
        Item {
            id: label
            property Item cell: null
            readonly property real inset: cell ? Math.max(14, win.targetX - cell.x + 14) : 0
            // too narrow for a title: no text at all, rather than a row of ellipses
            visible: cell !== null && cell.width - inset > 48
            x: cell ? cell.x + inset : 0
            width: cell ? cell.width - inset - 10 : 0
            Text {
                y: 9
                width: parent.width - (label.cell && label.cell.timer ? 22 : 0)
                text: label.cell ? label.cell.title : ""
                font.family: Style.font
                font.pixelSize: 23
                elide: Text.ElideRight
                color: !label.cell ? Style.text : label.cell.lit ? Style.text : label.cell.dim ? "#70f0f0f0" : "#e8f0f0f0"
            }
            Text {
                y: 40
                width: parent.width
                text: label.cell ? Style.clockOf(label.cell.start) : ""
                font.family: Style.font
                font.pixelSize: 18
                elide: Text.ElideRight
                color: !label.cell ? Style.dimText : label.cell.lit ? Style.text : label.cell.dim ? "#50f0f0f0" : Style.dimText
            }
        }
    }

    // Now, a mark under the times; in the rows the cells' progress bars carry it.
    Rectangle {
        visible: win.nowX >= win.x0 && win.nowX <= win.x0 + win.gridWidth
        x: win.nowX - 1
        y: 398
        width: 3
        height: 16
        color: Style.accent
    }
    // Now, when it is out of view: where it is.
    Rectangle {
        visible: !(win.nowX >= win.x0 && win.nowX <= win.x0 + win.gridWidth)
        x: win.nowX < win.x0 ? win.x0 : win.x0 + win.gridWidth - width
        y: 362
        width: nowText.width + 28
        height: 40
        color: Style.accent
        Text {
            id: nowText
            anchors.centerIn: parent
            text: win.nowX < win.x0 ? "\u2039  " + Kodi.localize(19030) + "  " + Style.clockOf(win.now)
                                    : Kodi.localize(19030) + "  " + Style.clockOf(win.now) + "  \u203a"
            font.family: Style.boldFont
            font.bold: true
            font.pixelSize: 19
            font.letterSpacing: 1.5
            font.capitalization: Font.AllUppercase
            color: Style.text
        }
    }

    // A held key: the number passing.
    Rectangle {
        visible: win.fast && win.row !== null
        x: win.x0 + 40
        y: win.row ? Math.min(Math.max(list.y + win.row.y - list.contentY + 36 - height / 2, list.y), list.y + list.height - height) : list.y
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

    TvNavigate {
        id: nav
        playing: tv.playing >= 0
        when: (win.row ? win.row.number + "   " + win.row.name : "")
              + (win.focused ? "   \u00b7   " + win.dayOf(win.focused.start) + "   " + Style.clockOf(win.focused.start)
                               + " \u2013 " + Style.clockOf(win.focused.end) : "")
        title: win.focused ? win.focused.title : ""
        onGo: what => win.navigate(what)
        onNumber: digits => {
            const i = tv.indexOfNumber(digits)
            if (i >= 0)
                win.setRow(i)
        }
    }

    TvGroups {
        id: groups
        groups: tv.groups
        group: tv.group
        onChosen: id => { win.headerFocus = -1; tv.group = id }
    }
}

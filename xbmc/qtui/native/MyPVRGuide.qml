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
    readonly property real now: Kodi.clock.now.getTime()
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
        if (fast) {
            viewStart = t
        } else {
            pan.to = t
            pan.start()
        }
        if (t < wantedFrom + halfHour || t + span > wantedTo - halfHour)
            wantGuide()
    }
    readonly property real nowX: x0 + (now - viewStart) * pxPerMs

    // Focus: a channel row and one of its programmes, by id so that a guide
    // update keeps it; by its time while the row has no such programme. Up
    // and Down keep the time, as Kodi's guide does.
    readonly property Item row: list.currentItem
    readonly property var programmes: row ? row.programmes : []
    property int focusId: 0
    property real focusTime: now
    readonly property int prog: {
        const i = programmes.findIndex(p => p.id === focusId)
        return i >= 0 ? i : programmeAt(programmes, focusTime)
    }
    readonly property var focused: prog >= 0 ? programmes[prog] : null
    function programmeAt(list, t) {
        for (let i = 0; i < list.length; ++i)
            if (t < list[i].end)
                return i
        return list.length - 1
    }
    function focusOn(i) {
        const p = programmes[i]
        if (!p)
            return
        focusId = p.id
        focusTime = Math.max(p.start, Math.min(focusTime, p.end - 1))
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

    TvModel {
        id: tv
        radio: win.radio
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
            if (!win.activeFocus || groups.open)
                return
            const id = action.id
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
            }
        }
    }

    Keys.onPressed: event => {
        if (groups.open) {
            groups.key(event)
            event.accepted = true
            return
        }
        event.accepted = true
        if (headerFocus >= 0) {
            switch (event.key) {
            case Qt.Key_Left: headerFocus = Math.max(headerFocus - 1, 0); break
            case Qt.Key_Right: headerFocus = Math.min(headerFocus + 1, 2); break
            case Qt.Key_Down: case Qt.Key_Back: headerFocus = -1; break
            case Qt.Key_Return: case Qt.Key_Enter:
                if (headerFocus === 2)
                    groups.show()
                else if (headerFocus === 0)
                    Kodi.execute(win.radio ? "ActivateWindow(RadioChannels)" : "ActivateWindow(TVChannels)")
                break
            default: event.accepted = false
            }
            return
        }
        switch (event.key) {
        case Qt.Key_Up:
            if (list.currentIndex <= 0 && !event.isAutoRepeat) {
                headerFocus = 2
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
                focusOn(Math.min(Math.max(prog + (event.key === Qt.Key_Right ? 1 : -1), 0), programmes.length - 1))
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
            tv.act(list.currentIndex, focused ? focused.id : 0, "menu")
            break
        default:
            event.accepted = false
        }
    }

    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0; color: "#1b2a30" }
            GradientStop { position: 1; color: "#0d1418" }
        }
    }

    TvHeader {
        x: 80
        y: 14
        visible: !groups.open
        guide: true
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
            required property var programmes
            readonly property bool current: ListView.isCurrentItem
            // What is in view, by two-hour blocks. The cells follow it by
            // difference, so that panning makes only the cells that come into
            // view and a guide update changes only the cells it changes.
            readonly property real block: Math.floor(win.viewStart / (4 * win.halfHour)) * 4 * win.halfHour
            ListModel { id: cells }
            function updateCells() {
                const from = block - win.halfHour, to = block + win.span + 6 * win.halfHour
                const next = programmes.filter(p => p.end > from && p.start < to)
                    .map(p => ({ pid: p.id, start: p.start, end: p.end, title: p.title, playable: p.playable, timer: p.timer }))
                let first = 0
                while (first < cells.count && (first >= next.length || cells.get(first).end <= next[0].start))
                    ++first
                if (first > 0)
                    cells.remove(0, first)
                let k = 0
                if (cells.count > 0)
                    for (const start = cells.get(0).start; k < next.length && next[k].start < start; ++k)
                        cells.insert(k, next[k])
                for (; k < next.length && k < cells.count; ++k) {
                    const c = cells.get(k), n = next[k]
                    if (c.pid !== n.pid || c.start !== n.start) {
                        cells.remove(k, cells.count - k)
                        break
                    }
                    if (c.end !== n.end || c.title !== n.title || c.playable !== n.playable || c.timer !== n.timer)
                        cells.set(k, n)
                }
                if (cells.count > next.length)
                    cells.remove(next.length, cells.count - next.length)
                for (; k < next.length; ++k)
                    cells.append(next[k])
            }
            onProgrammesChanged: updateCells()
            onBlockChanged: updateCells()
            Component.onCompleted: updateCells()
            width: list.width
            height: 72

            Rectangle {
                width: win.x0 - 80 - 8
                height: parent.height
                color: channel.current ? "#d0263a42" : "#b0182226"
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
                    color: Style.accent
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

            // The cells, laid out once per block on a strip that pans. A title
            // that starts left of the view is drawn from where the view's left
            // edge is going, which changes once a step rather than every frame.
            readonly property real viewLeft: (win.viewStart - block) * win.pxPerMs
            readonly property real targetLeft: (win.viewTarget - block) * win.pxPerMs
            readonly property real litId: current && win.focused !== null && !groups.open && win.headerFocus < 0
                                          ? win.focused.id : -1
            Item {
                x: win.x0 - 80
                width: win.gridWidth
                height: parent.height
                clip: true
                Item {
                    x: -channel.viewLeft
                    height: parent.height
                    Repeater {
                        model: cells
                        Rectangle {
                            id: cell
                            required property real pid
                            required property real start
                            required property real end
                            required property string title
                            required property bool playable
                            required property bool timer
                            readonly property bool lit: pid === channel.litId
                            readonly property bool past: end <= win.now
                            readonly property bool dim: past && !playable
                            readonly property real inset: Math.max(14, channel.targetLeft - x + 14)
                            x: (start - channel.block) * win.pxPerMs
                            width: Math.max((end - start) * win.pxPerMs - 4, 0)
                            height: parent.height
                            color: lit ? Style.accent : past ? "#90141c20" : "#c01c2a30"
                            // too narrow for a title: no text at all, rather than a row of ellipses
                            readonly property bool labelled: width - inset > 48
                            Text {
                                visible: cell.labelled
                                x: cell.inset
                                y: 9
                                width: cell.width - cell.inset - 10 - (cell.timer ? 22 : 0)
                                text: cell.title
                                font.family: Style.font
                                font.pixelSize: 23
                                elide: Text.ElideRight
                                color: cell.lit ? Style.text : cell.dim ? "#70f0f0f0" : "#e8f0f0f0"
                            }
                            Text {
                                visible: cell.labelled
                                x: cell.inset
                                y: 40
                                width: cell.width - cell.inset - 10
                                text: Style.clockOf(cell.start)
                                font.family: Style.font
                                font.pixelSize: 18
                                elide: Text.ElideRight
                                color: cell.lit ? Style.text : cell.dim ? "#50f0f0f0" : Style.dimText
                            }
                            // a timer on it
                            Rectangle {
                                visible: cell.timer
                                anchors.right: parent.right
                                anchors.rightMargin: 12
                                y: 16
                                width: 12
                                height: 12
                                radius: 6
                                color: cell.lit ? Style.text : "#ff4040"
                            }
                            // on now: how far
                            Rectangle {
                                visible: !cell.past && cell.start <= win.now
                                y: parent.height - 4
                                width: parent.width * (win.now - cell.start) / (cell.end - cell.start)
                                height: 4
                                color: cell.lit ? Style.text : Style.accent
                            }
                        }
                    }
                }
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

    TvGroups {
        id: groups
        groups: tv.groups
        group: tv.group
        onChosen: id => { win.headerFocus = -1; tv.group = id }
    }
}

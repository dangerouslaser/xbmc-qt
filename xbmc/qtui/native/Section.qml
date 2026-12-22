/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi
import "HomeData.js" as Data

// A main menu entry's content: its widget rows, of those whose condition
// holds and that have items, or its empty state. Rows come and go with
// their content, animated. Lists are live only while the section is shown.
// The focused row stays at Style.rowsTop, under the hero. Lists arrive in
// any order: until the user moves between rows, the focused row is the
// remembered one (NativeState) or else the first row with media, wherever
// the rows that have arrived put it.
FocusScope {
    id: section

    property string sectionId
    property bool current
    // Entrance, 0..1; the rows and their tiles follow it in a stagger.
    property real enter: 0

    readonly property var spec: Data.sections[sectionId] || ({ rows: [] })
    readonly property bool focusable: rowsView.count > 0 || (emptyState.visible && emptyState.focusable)
    // The focused item, for the hero; and where focus last moved to.
    readonly property var heroItem: rowsView.currentItem ? rowsView.currentItem.current : null
    property point heroDirection: Qt.point(1, 0)
    readonly property bool repeating: rowsView.currentItem !== null && rowsView.currentItem.repeating
    readonly property string fanart: heroItem && heroItem.art ? heroItem.art.fanart || heroItem.art.landscape || "" : ""
    // The user has moved between the rows.
    property bool moved: false
    // The row to focus until then: its path, or "" for the first with media.
    property string wantedRow: NativeState.value("Home", "row/" + sectionId, "")

    // Whether every row's content is known.
    property bool settled: false
    // Lists are read while the section is shown or being prepared; rows
    // stay while they are not.
    property bool preparing: false
    // Its first rows, of spec.rows, that have let go of their lists and
    // images while Home is hidden.
    property int released: 0
    // Tiles of row `tilesRow` that have let go of their images.
    property int releasedTiles: 0
    property int tilesRow: 0
    // Every row that has content has been made.
    readonly property bool built: settled && pendingRows === 0
    property int pendingRows: 0
    // How soon each row's list is read once it changed (DirectoryModel.readOrder):
    // at once for the rows on screen or next to it and for a readFirst row; the
    // others an update each after, in the order they would come into view. Hidden,
    // every row waits, a readFirst row first.
    readonly property var readOrders: readOrder(rows.count, rowsView.currentIndex, visible, rowsView.height)

    opacity: current ? 1 : 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: Style.quick } }
    transform: Translate {
        x: section.current ? 0 : -40
        Behavior on x { NumberAnimation { duration: Style.quick } }
    }

    onCurrentChanged: if (current) entrance.restart()
    Component.onCompleted: if (current) entrance.restart()

    NumberAnimation {
        id: entrance
        target: section
        property: "enter"
        from: 0
        to: 1
        duration: 900
    }

    // Row indices of spec.rows that are shown.
    ListModel { id: rows }

    Instantiator {
        id: sources
        model: section.spec.rows

        delegate: QtObject {
            id: entry

            required property var modelData
            required property int index

            readonly property InfoBool condition: InfoBool { expression: modelData.when }
            readonly property DirectoryModel items: DirectoryModel {
                path: modelData.path
                target: modelData.target
                sortBy: modelData.sortBy
                sortOrder: modelData.sortOrder
                limit: modelData.limit
                browse: modelData.browse
                active: (section.current || section.preparing) && entry.index >= section.released && condition.value
                readOrder: section.readOrders[entry.index] ?? 0
            }
            readonly property bool shown: condition.value && items.count > modelData.threshold
            readonly property bool settled: !condition.value || items.status === DirectoryModel.Ready
                                            || items.status === DirectoryModel.Error

            onShownChanged: Qt.callLater(section.sync)
            onSettledChanged: Qt.callLater(section.sync)
        }
        onObjectAdded: Qt.callLater(section.sync)
    }

    // Whether every tile made of row `source` of spec.rows has let go.
    function bare(source) {
        for (const slot of rowsView.contentItem.children) {
            if (slot.source === source && slot.row && !slot.row.bare)
                return false
        }
        return true
    }

    function sync() {
        let row = 0, settled = true
        for (let i = 0; i < spec.rows.length; ++i) {
            const source = sources.objectAt(i)
            settled = settled && source !== null && source.settled
            if (!source || !source.shown) {
                if (row < rows.count && rows.get(row).source === i)
                    rows.remove(row)
                continue
            }
            if (row >= rows.count || rows.get(row).source !== i)
                rows.insert(row, { source: i })
            ++row
        }
        if (!moved)
            rowsView.currentIndex = wantedIndex()
        // The rows' places now, so that pendingRows counts them.
        rowsView.forceLayout()
        pump()
        section.settled = settled
    }

    // Starts making the next row: the focused one, then those below it, then
    // those above it; one at a time, so that what is on screen comes first.
    function pump() {
        let pending = 0, busy = false, next = null
        const from = Math.max(0, rowsView.currentIndex)
        for (let step = 0; step < rowsView.count; ++step) {
            const index = step < rowsView.count - from ? from + step : rowsView.count - 1 - step
            const slot = rowsView.itemAtIndex(index)
            if (!slot || slot.made)
                continue
            ++pending
            if (slot.due)
                busy = true
            else if (!next)
                next = slot
        }
        pendingRows = pending
        if (!busy && next)
            next.due = true
    }

    function readOrder() {
        const count = spec.rows.length
        const orders = new Array(count).fill(0)
        // Focus waits for every row.
        if (visible && rowsView.currentIndex < 0)
            return orders
        // The focused row is at the view's top; the last on screen is the one the view ends in.
        const from = Math.max(0, rowsView.currentIndex)
        let last = from
        for (let bottom = 0; last < rows.count; ++last) {
            bottom += Style.rowHeight(spec.rows[rows.get(last).source].kind)
            if (bottom >= rowsView.height)
                break
        }
        // Each row by where it is, or would come if it had items.
        const waiting = []
        for (let i = 0, place = 0; i < count; ++i) {
            const first = spec.rows[i].readFirst === true
            if (!visible || (!first && (place < from - 1 || place > last + 1)))
                waiting.push({ source: i, rank: first ? -1 : place >= from ? place - from : count + from - place })
            if (place < rows.count && rows.get(place).source === i)
                ++place
        }
        waiting.sort((a, b) => a.rank - b.rank)
        waiting.forEach((row, n) => orders[row.source] = n + 1)
        return orders
    }

    // The row to focus while the user has not moved: the remembered one,
    // else the first with media. -1 while that is not known yet, so that it
    // does not change as the rows arrive; rows inserted above it are hidden.
    function wantedIndex() {
        const sourceAt = new Map()
        for (let i = 0; i < rows.count; ++i)
            sourceAt.set(rows.get(i).source, i)
        const remembered = wantedRow ? spec.rows.findIndex(row => row.path === wantedRow) : -1
        if (remembered >= 0) {
            const source = sources.objectAt(remembered)
            if (!source || !source.settled)
                return -1
            if (source.shown)
                return sourceAt.get(remembered)
        }
        let first = -1
        for (let i = 0; i < spec.rows.length; ++i) {
            const source = sources.objectAt(i)
            if (!source || !source.settled)
                return -1
            if (!source.shown)
                continue
            if (first < 0)
                first = sourceAt.get(i)
            if (spec.rows[i].kind !== "category")
                return sourceAt.get(i)
        }
        return Math.max(0, first)
    }

    ListView {
        id: rowsView

        property int previousIndex: 0

        y: Style.rowsTop - section.y
        width: parent.width
        height: parent.height - y
        model: rows
        focus: true
        interactive: false
        keyNavigationEnabled: true
        cacheBuffer: 1200
        highlightRangeMode: ListView.NoHighlightRange
        // Glide scrolls; the view's own highlight animations are not used.
        highlightFollowsCurrentItem: false

        onCurrentIndexChanged: {
            if (currentIndex !== previousIndex)
                section.heroDirection = Qt.point(0, currentIndex > previousIndex ? 1 : -1)
            previousIndex = currentIndex
            if (section.moved && currentItem)
                NativeState.remember("Home", "row/" + section.sectionId, currentItem.spec.path)
        }
        // Up and Down that the focused row left to the view.
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Up || event.key === Qt.Key_Down)
                section.moved = true
            event.accepted = false
        }

        // A row's place, there at once; the row itself is made over a few
        // frames, one row at a time, the focused one and those below it
        // first (pump()).
        delegate: FocusScope {
            id: slot

            required property int source
            required property int index

            readonly property var spec: section.spec.rows[source]
            readonly property Item row: loader.item
            // What the section reads of its focused row.
            readonly property var current: row ? row.current : null
            readonly property bool repeating: row !== null && row.repeating
            property bool due: false
            readonly property bool made: loader.status === Loader.Ready

            width: rowsView.width
            height: Style.rowHeight(spec.kind)
            // Rows scrolled above the focused one make way for the hero, and
            // none shows before it is known which row is focused. appear is
            // not bound: a row added comes in by its own animation, which the
            // view does not cut short as it does its transitions, and goes
            // by the view's remove transition.
            property real appear: 1
            property real shown: rowsView.currentIndex < 0 || index < rowsView.currentIndex ? 0 : 1
            Behavior on shown { enabled: section.moved; NumberAnimation { duration: Style.move } }
            property real arrived: 0
            opacity: appear * shown * arrived

            // Later: the view knows of the slot only once it has been made.
            Component.onCompleted: Qt.callLater(section.pump)
            Component.onDestruction: if (due && !made) Qt.callLater(section.pump)

            ListView.onAdd: coming.restart()
            ListView.onRemove: coming.stop()
            ParallelAnimation {
                id: coming
                NumberAnimation { target: slot; property: "appear"; from: 0; to: 1; duration: Style.slow }
                NumberAnimation { target: slot; property: "x"; from: 80; to: 0; duration: Style.slow; easing.type: Easing.OutCubic }
            }

            NumberAnimation {
                id: arrival
                target: slot
                property: "arrived"
                to: 1
                duration: Style.move
            }

            Loader {
                id: loader

                width: parent.width
                focus: true
                active: slot.due
                asynchronous: true
                onLoaded: {
                    // Seen only when the section is.
                    if (section.visible)
                        arrival.start()
                    else
                        slot.arrived = 1
                    section.pump()
                }

                sourceComponent: WidgetRow {
                    focus: true
                    spec: slot.spec
                    items: sources.objectAt(slot.source).items
                    stateKey: section.sectionId + "/" + slot.spec.path
                    live: slot.source >= section.released
                    dropped: slot.source === section.tilesRow ? section.releasedTiles : 0
                    enter: Math.max(0, Math.min(1, section.enter * 1.6 - Math.max(0, slot.index - rowsView.currentIndex) * 0.22))
                    onStepped: step => section.heroDirection = Qt.point(step > 0 ? 1 : -1, 0)
                }
            }
        }

        remove: Transition {
            NumberAnimation { property: "appear"; to: 0; duration: Style.quick }
        }
        displaced: Transition {
            NumberAnimation { property: "y"; duration: Style.slow; easing.type: Easing.OutCubic }
        }
    }

    // The focused row stays where the first one is.
    Glide {
        view: rowsView
        after: rowsView.height
        instant: !section.moved
    }

    EmptyState {
        id: emptyState

        readonly property bool always: section.spec.rows.length === 0
        readonly property InfoBool condition: InfoBool {
            expression: section.spec.empty && section.spec.empty.when ? section.spec.empty.when : "false"
        }

        y: 260
        width: parent.width
        height: parent.height - y
        spec: section.spec.empty || null
        focus: visible
        // Its focus took the rows' away.
        onVisibleChanged: if (!visible) rowsView.focus = true
        visible: spec !== null && rowsView.count === 0
                 && (always || condition.value || section.settled)
        enter: section.enter
    }
}

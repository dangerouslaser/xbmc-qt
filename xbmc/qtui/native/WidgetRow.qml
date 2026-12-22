/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// A widget: a header over a horizontal list of a DirectoryModel's items.
// Holding a direction glides the list. The hero shows the focused item.
FocusScope {
    id: row

    // An entry of HomeData's rows
    property var spec
    property DirectoryModel items
    // Its tiles load their images.
    property bool live: true
    // Tiles made, counted from the left, that have let go of their images:
    // a hidden Home lets go of a row a few tiles at a time.
    property int dropped: 0
    // Every tile made has let go.
    readonly property bool bare: !live || list.count === 0
                                 || (dropped - 1) * stride > list.width + 2 * list.cacheBuffer
    readonly property real stride: tileSize.width + Style.gap
    // Entrance, 0..1, played when the section is shown.
    property real enter: 1
    readonly property alias list: list
    readonly property bool lit: activeFocus
    // A key is held: focus changes show at once instead of fading.
    property bool repeating: false
    // The focused item, for the hero; again when infoLater() has its labels,
    // and once the list has changed, its rows or the focused row's data.
    readonly property var current: describe(list.currentIndex, list.count, items ? items.infoRevision : 0,
                                            listChanges)
    property int listChanges: 0
    function countListChange() { ++listChanges }
    Connections {
        target: row.items
        function onDataChanged(first, last) {
            if (first.row <= list.currentIndex && list.currentIndex <= last.row)
                Qt.callLater(row.countListChange)
        }
        function onRowsInserted() { Qt.callLater(row.countListChange) }
        function onRowsRemoved() { Qt.callLater(row.countListChange) }
        function onRowsMoved() { Qt.callLater(row.countListChange) }
        function onLayoutChanged() { Qt.callLater(row.countListChange) }
        function onModelReset() { Qt.callLater(row.countListChange) }
    }
    // Where NativeState keeps the focused item; "" to keep nothing.
    property string stateKey
    // The user has moved along the row. Until then the focused item is the
    // remembered one, found by its path once the list has it.
    property bool moved: false
    property var wanted: stateKey ? NativeState.value("Home", "item/" + stateKey, null) : null

    signal stepped(int step)

    readonly property var tileSizes: Style.tileSizes
    readonly property size tileSize: Style.tileSize(spec.kind)
    // Room under the card for labels.
    readonly property real captionHeight: Style.captionHeight(spec.kind)
    readonly property real headerHeight: 52

    // An item's roles, with what the hero needs besides: its kind and the
    // labels the roles do not carry.
    function describe(index, count) {
        if (!items || index < 0 || index >= count)
            return null
        const item = items.get(index)
        item.key = spec.path + "#" + index + "#" + item.path
        item.kind = spec.kind
        item.plot = items.infoLater(index, "ListItem.Plot")
        if (item.mediaType === "movie" || item.mediaType === "tvshow")
            item.genre = items.infoLater(index, "ListItem.Genre")
        if (spec.kind === "channel") {
            item.now = items.infoLater(index, "ListItem.EpgEventTitle")
            item.next = items.infoLater(index, "ListItem.NextTitle")
            item.progress = Number(items.infoLater(index, "ListItem.Progress")) || 0
        }
        return item
    }

    // Whether a tile keeps its image.
    function holds(tile) {
        return live && (dropped === 0
                        || tile.x >= list.contentX - list.cacheBuffer + (dropped - 1) * stride)
    }

    // Entrance of the tile at visible position i, 0..1.
    function tileEnter(i) {
        const t = Math.max(0, Math.min(1, enter * 1.7 - i * 0.12))
        return 1 - Math.pow(1 - t, 3)
    }

    // Opacity of a tile at x, fading as it scrolls out past the left edge.
    function edge(x, width) {
        const past = list.contentX - x
        return past <= 0 ? 1 : Math.max(0, 1 - past / (width * 0.6))
    }

    implicitHeight: Style.rowHeight(spec.kind)

    Text {
        id: header
        y: 6
        text: Kodi.localize(row.spec.header)
        font.family: Style.font
        font.pixelSize: 28
        color: Style.text
        opacity: (row.lit ? 1 : 0.75) * row.enter
        transform: Translate { x: (1 - row.enter) * 60 }
    }

    Text {
        anchors.baseline: header.baseline
        anchors.right: parent.right
        anchors.rightMargin: 60
        text: (list.currentIndex + 1) + " / " + list.count
        font.family: Style.font
        font.pixelSize: 24
        color: "#d8f0f0f0"
        opacity: row.lit ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Style.quick } }
    }

    ListView {
        id: list

        readonly property Item row: row

        y: row.headerHeight
        width: row.width
        height: row.tileSize.height + row.captionHeight
        orientation: ListView.Horizontal
        spacing: Style.gap
        focus: true
        model: row.items
        reuseItems: true
        cacheBuffer: 2 * (row.tileSize.width + Style.gap)
        boundsBehavior: Flickable.StopAtBounds
        keyNavigationEnabled: true
        highlightRangeMode: ListView.NoHighlightRange
        // Glide scrolls; the view's own highlight animations are not used.
        highlightFollowsCurrentItem: false

        delegate: {
            switch (row.spec.kind) {
            case "poster": return posterTile
            case "episode": return episodeTile
            case "category": return categoryTile
            case "channel": return channelTile
            default: return squareTile
            }
        }

        property int previousIndex: 0
        onCurrentIndexChanged: {
            if (!keep.holding)
                row.stepped(currentIndex - previousIndex)
            previousIndex = currentIndex
            rest.restart()
            row.save()
        }
        onCountChanged: row.restore()

        add: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Style.move }
            NumberAnimation { property: "scale"; from: 0.85; to: 1; duration: Style.move; easing.type: Easing.OutBack }
        }
        remove: Transition {
            NumberAnimation { property: "opacity"; to: 0; duration: Style.quick }
            NumberAnimation { property: "scale"; to: 0.85; duration: Style.quick }
        }
        displaced: Transition {
            NumberAnimation { properties: "x"; duration: Style.move; easing.type: Easing.OutCubic }
            NumberAnimation { property: "opacity"; to: 1; duration: Style.quick }
            NumberAnimation { property: "scale"; to: 1; duration: Style.quick }
        }

        Keys.onReturnPressed: row.items.activate(currentIndex)
        Keys.onEnterPressed: row.items.activate(currentIndex)
        Keys.onMenuPressed: row.items.contextMenu(currentIndex)
        Keys.onPressed: event => {
            row.repeating = event.isAutoRepeat
            if (event.key === Qt.Key_Left || event.key === Qt.Key_Right || event.key === Qt.Key_Home
                    || event.key === Qt.Key_End || event.key === Qt.Key_Back)
                row.moved = true
            switch (event.key) {
            case Qt.Key_Info:
                row.items.showInfo(currentIndex)
                break
            case Qt.Key_MediaPlay:
            case Qt.Key_MediaTogglePlayPause:
                row.items.play(currentIndex)
                break
            case Qt.Key_Home:
                if (currentIndex === 0)
                    return
                currentIndex = 0
                break
            case Qt.Key_End:
                if (currentIndex === count - 1)
                    return
                currentIndex = count - 1
                break
            case Qt.Key_Back:
                if (currentIndex === 0)
                    return
                currentIndex = 0
                break
            default:
                return
            }
            event.accepted = true
        }
    }

    KeepPlace {
        id: keep
        view: list
        model: row.items
        glide: glide
        stride: row.stride
    }

    Glide {
        id: glide
        view: list
        after: 140
        instant: !row.moved
        onMovingChanged: if (!moving) row.save()
    }

    Component.onCompleted: restore()

    function save() {
        if (moved && stateKey && list.currentIndex >= 0)
            NativeState.remember("Home", "item/" + stateKey, {
                path: items.get(list.currentIndex).path,
                index: list.currentIndex,
                contentX: glide.moving ? glide.target : list.contentX
            })
    }

    function restore() {
        if (moved || !wanted || list.count === 0)
            return
        let index = -1
        for (let i = 0; i < list.count && index < 0; ++i) {
            if (items.get(i).path === wanted.path)
                index = i
        }
        list.currentIndex = index >= 0 ? index : Math.min(wanted.index, list.count - 1)
        list.contentX = Math.max(list.originX, Math.min(wanted.contentX,
                                 list.originX + list.contentWidth - list.width))
        glide.follow()
    }

    // The light the focused artwork casts, behind every tile.
    Glow {
        parent: list.contentItem
        z: -1
        artwork: list.currentItem ? list.currentItem.artwork : null
        x: list.currentItem ? list.currentItem.x - spread : 0
        y: -spread
        strength: row.lit ? Style.glow : 0
        Behavior on strength { NumberAnimation { duration: Style.move } }
    }

    Delay {
        id: rest
        interval: 300
        onTriggered: row.repeating = false
    }

    Component { id: posterTile; PosterTile {} }
    Component { id: episodeTile; EpisodeTile {} }
    Component { id: squareTile; SquareTile {} }
    Component { id: categoryTile; CategoryTile {} }
    Component { id: channelTile; ChannelTile {} }
}

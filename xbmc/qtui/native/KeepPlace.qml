/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick

// A row read again keeps its place as guilib's containers do: focus stays on its item if the
// item is still there, else on its position, and the row starts at the same item as before.
Item {
    id: keep

    required property ListView view
    // An ItemListModel: rows told apart by keyAt().
    required property var model
    required property Glide glide
    // Distance from one item to the next.
    required property real stride

    // From the model's first change until the view is put back, after the last.
    property bool holding: false
    property string focusKey
    property int focusIndex: -1
    property real first: 0

    function noteFocus() {
        if (!holding)
            focusKey = view.currentIndex >= 0 ? model.keyAt(view.currentIndex) : ""
    }

    function hold() {
        if (holding)
            return
        holding = true
        focusIndex = view.currentIndex
        first = stride > 0 ? (view.contentX - view.originX) / stride : 0
        Qt.callLater(settle)
    }

    function settle() {
        if (!holding)
            return
        view.forceLayout()
        if (focusIndex >= 0 && view.count > 0) {
            let index = -1
            for (let i = 0; focusKey !== "" && i < view.count && index < 0; ++i) {
                if (model.keyAt(i) === focusKey)
                    index = i
            }
            if (index < 0)
                index = Math.min(focusIndex, view.count - 1)
            glide.place(Math.max(view.originX, Math.min(view.originX + first * stride,
                                                        view.originX + view.contentWidth - view.width)))
            view.currentIndex = index
            glide.schedule()
        }
        holding = false
        noteFocus()
    }

    Connections {
        target: keep.view
        function onCurrentIndexChanged() { keep.noteFocus() }
    }

    Connections {
        target: keep.model
        function onRowsAboutToBeInserted() { keep.hold() }
        function onRowsAboutToBeRemoved() { keep.hold() }
        function onRowsAboutToBeMoved() { keep.hold() }
        function onLayoutAboutToBeChanged() { keep.hold() }
        function onModelAboutToBeReset() { keep.hold() }
        // Rows changed in place: the focused item may be in another row now.
        function onDataChanged(topLeft, bottomRight) {
            const current = keep.view.currentIndex
            if (!keep.holding && current >= topLeft.row && current <= bottomRight.row
                    && keep.model.keyAt(current) !== keep.focusKey)
                keep.hold()
        }
    }
}

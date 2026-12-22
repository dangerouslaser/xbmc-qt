/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick

// Scrolls a ListView so that its current item stays between the margins,
// moved by a spring: when the target moves while the view is still moving,
// as under key repeat, its velocity carries over and the view glides.
Item {
    id: glide

    property ListView view
    // Room to keep before and after the current item.
    property real before: 0
    property real after: 0
    // Jump instead: until the user moves, nothing the view does is a move
    // they should see (restoring, lists arriving).
    property bool instant: false

    readonly property bool vertical: view !== null && view.orientation === ListView.Vertical
    readonly property bool moving: spring.running

    // Where the view is headed, and where the spring has it now.
    property real target
    property real position

    // The view moves its items and changes its current one while it lays
    // them out: scrolling it then would lay it out again inside that, which
    // it does not survive. It is followed once it is done.
    function schedule() {
        if (!visible) {
            behind = true
            return
        }
        Qt.callLater(glide.follow)
    }

    // Hidden, it does not scroll: a move under way stops where it is, and the
    // view is brought to its current item, at once, as it shows.
    property bool behind: false
    onVisibleChanged: {
        if (!visible) {
            if (spring.running) {
                behavior.enabled = false
                position = vertical ? view.contentY : view.contentX
                behavior.enabled = true
                behind = true
            }
        } else if (behind) {
            behind = false
            follow(true)
        }
    }

    // Puts the view at once where it was before its model changed.
    function place(to) {
        behavior.enabled = false
        target = to
        position = to
        behavior.enabled = true
        if (vertical)
            view.contentY = to
        else
            view.contentX = to
    }

    function follow(now) {
        const item = view ? view.currentItem : null
        if (!item)
            return
        const size = vertical ? view.height : view.width
        const start = vertical ? item.y : item.x
        const end = start + (vertical ? item.height : item.width)
        const origin = vertical ? view.originY : view.originX
        const current = vertical ? view.contentY : view.contentX
        const from = spring.running ? target : current
        let to = from
        if (start - before < to)
            to = start - before
        else if (end + after > to + size)
            to = Math.min(start - before, end + after - size)
        to = Math.max(origin, to)
        if (to === from)
            return
        if (instant || now) {
            behavior.enabled = false
            target = to
            position = to
            behavior.enabled = true
            return
        }
        if (!spring.running) {
            behavior.enabled = false
            position = current
            behavior.enabled = true
        }
        target = to
        position = to
    }

    onPositionChanged: {
        if (vertical)
            view.contentY = position
        else
            view.contentX = position
    }

    Behavior on position {
        id: behavior
        SpringAnimation {
            id: spring
            spring: 3.2
            damping: 0.42
            epsilon: 0.25
        }
    }

    Connections {
        target: glide.view
        function onCurrentItemChanged() { glide.schedule() }
        function onWidthChanged() { glide.schedule() }
        function onHeightChanged() { glide.schedule() }
    }

    Connections {
        target: glide.view ? glide.view.currentItem : null
        function onXChanged() { if (!glide.vertical) glide.schedule() }
        function onYChanged() { if (glide.vertical) glide.schedule() }
        function onWidthChanged() { if (!glide.vertical) glide.schedule() }
        function onHeightChanged() { if (glide.vertical) glide.schedule() }
    }
}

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

// Home: the main menu on the left on frosted glass; to the right of it the
// hero, the focused item large over its fanart, and the selected section's
// widget rows below it. While the menu has focus the hero shows the item
// focus would go to in the section's rows.
FocusScope {
    id: home

    property bool open
    property bool busy
    // Open and close transition, 0..1.
    property real reveal: 0
    // Hidden, not destroyed, when the window closes; while hidden its lists
    // rest and its images are released.
    property bool keepAlive: true
    // Its key handler answers moves ahead of Kodi's main loop.
    readonly property bool earlyKeys: true
    // How many of each section's rows have let go of their lists and
    // images, from the top. Not in the switch: a while after Home is hidden,
    // a few tiles at a time, then the row's list; back before then, nothing
    // was let go. Nothing is taken before Home is first shown.
    property int released: rowsMost
    // Tiles of row `tilesRow` (row `released` but within a step), from the
    // left, that have let go.
    property int releasedTiles: 0
    property int tilesRow: 0
    readonly property int rowsMost: Math.max(...Object.values(Data.sections).map(s => s.rows ? s.rows.length : 0))
    Component.onCompleted: if (visible) released = 0
    onVisibleChanged: {
        if (visible) {
            releasedTiles = 0
            tilesRow = 0
            released = 0
        }
    }
    Release {
        pending: !home.visible && home.released < home.rowsMost
        onStep: home.releaseStep()
    }

    function releaseStep() {
        for (let i = 0; i < sections.count; ++i) {
            const loader = sections.itemAt(i)
            if (loader && loader.item && !loader.item.bare(released)) {
                releasedTiles += 2
                return
            }
        }
        // in this order, so that no row takes its images back for a moment
        ++released
        releasedTiles = 0
        tilesRow = released
    }

    // The section shown; follows the menu once it rests.
    property string sectionId
    // Sections kept loaded, most recently shown first.
    property var loaded: []
    // Sections made ahead of their first visit, artwork and all, so that it
    // is like any other: after Home has opened and rested, one at a time.
    property var prepared: []
    property string preparing

    readonly property Item section: {
        for (let i = 0; i < sections.count; ++i) {
            const loader = sections.itemAt(i)
            if (loader && loader.sectionId === sectionId)
                return loader.item
        }
        return null
    }

    width: 1920
    height: 1080

    onOpenChanged: {
        busy = true
        revealAnimation.stop()
        revealAnimation.to = open ? 1 : 0
        revealAnimation.duration = open ? 560 : 280
        revealAnimation.easing.type = open ? Easing.OutCubic : Easing.InCubic
        revealAnimation.start()
    }

    NumberAnimation {
        id: revealAnimation
        target: home
        property: "reveal"
        onFinished: {
            home.busy = false
            if (home.open)
                prepare.restart()
            else
                home.stopPreparing()
        }
    }

    Delay {
        id: prepare
        interval: 1000
        onTriggered: home.prepareNext()
    }

    // Prepares the next section: those next to the one shown first. A
    // section whose lists never settle is left after a while.
    function prepareNext() {
        preparing = ""
        if (!open)
            return
        const ids = menu.ids().filter(id => Data.sections[id])
        const at = Math.max(0, ids.indexOf(sectionId))
        ids.sort((x, y) => Math.abs(ids.indexOf(x) - at) - Math.abs(ids.indexOf(y) - at))
        const next = ids.find(id => loaded.indexOf(id) < 0 && prepared.indexOf(id) < 0)
        if (!next)
            return
        prepared = prepared.concat([next])
        preparing = next
        prepare.interval = 5000
        prepare.restart()
    }

    function finishPreparing(id) {
        if (id !== preparing)
            return
        preparing = ""
        prepare.interval = 100
        prepare.restart()
    }

    function stopPreparing() {
        prepare.stop()
        preparing = ""
    }

    // Where the hero's item came from: along the menu, or within the rows.
    property point heroDirection: Qt.point(1, 0)

    Connections {
        target: home.section
        function onHeroDirectionChanged() { home.heroDirection = home.section.heroDirection }
    }

    function show(id) {
        if (!id || id === sectionId)
            return
        const order = Data.menu.map(entry => entry.id)
        heroDirection = Qt.point(0, order.indexOf(id) > order.indexOf(sectionId) ? 1 : -1)
        sectionId = id
        loaded = [id].concat(loaded.filter(other => other !== id)).slice(0, 4)
        NativeState.remember("Home", "section", id)
    }

    function enterContent() {
        show(menu.currentId)
        if (section && section.focusable)
            content.forceActiveFocus()
    }

    Delay {
        id: follow
        // Lets the menu rest before switching section.
        interval: 180
        onTriggered: home.show(menu.currentId)
    }

    Backdrop {
        id: backdrop
        anchors.fill: parent
        fanart: home.visible && home.section ? home.section.fanart : ""
        opacity: 0.35 + 0.65 * home.reveal
        // The hero's text, from the left edge; the clock with its date at
        // its widest; the focused row's header.
        textArea: Qt.rect(0, (hero.y + hero.height - hero.textHeight) / height,
                          (hero.x + hero.textWidth) / width, hero.textHeight / height)
        clockArea: Qt.rect((width - 380) / width, 20 / height, 320 / width, 130 / height)
        headerArea: Qt.rect(0, Style.rowsTop / height, 1, 44 / height)
    }

    Hero {
        id: hero
        x: content.x
        width: Math.min(940, home.width - x - 540)
        height: Style.rowsTop - 52
        opacity: home.reveal
        item: home.visible && home.section ? home.section.heroItem : null
        direction: home.heroDirection
        repeating: home.section !== null && home.section.repeating
    }

    Item {
        id: topBar

        anchors.fill: parent
        opacity: home.reveal

        // Clear of the clock at its widest.
        NowPlaying {
            id: nowPlaying

            x: parent.width - 60 - 360 - 36 - width
            y: 30
            backdrop: backdrop
            following: home.open || home.busy

            // Back to where focus came from.
            function leave() {
                if (home.section && home.section.focusable)
                    content.forceActiveFocus()
                else
                    menu.forceActiveFocus()
            }

            onShownChanged: if (!shown && activeFocus) leave()
            Keys.onDownPressed: leave()
            Keys.onLeftPressed: menu.forceActiveFocus()
            Keys.onPressed: event => {
                if (event.key === Qt.Key_Back) {
                    leave()
                    event.accepted = true
                }
            }
        }

        Text {
            id: clock
            anchors.right: parent.right
            anchors.rightMargin: 60
            y: 26
            text: visible ? Kodi.clock.time : ""
            font.family: Style.thinFont
            font.pixelSize: 70
            color: Style.text
        }
        Text {
            anchors.right: clock.right
            anchors.top: clock.bottom
            anchors.topMargin: -6
            text: visible ? Kodi.clock.date : ""
            font.family: Style.font
            font.pixelSize: 22
            color: "#d8f0f0f0"
        }
    }

    FocusScope {
        id: content

        x: menu.x + menu.width + 64 + (1 - home.reveal) * 260
        // As wide as beside the rail: it moves with the menu and the
        // reveal, and resizing it would lay out every section's rows anew.
        width: home.width - menu.railWidth - 64
        height: home.height - y
        opacity: home.reveal

        Repeater {
            id: sections
            model: Data.menu

            delegate: Loader {
                required property var modelData
                readonly property string sectionId: modelData.id
                readonly property bool current: home.sectionId === sectionId

                readonly property bool built: item !== null && item.built
                onBuiltChanged: if (built) home.finishPreparing(sectionId)

                anchors.fill: parent
                active: home.loaded.indexOf(sectionId) >= 0 || home.prepared.indexOf(sectionId) >= 0
                // The first section is there with the window; others load
                // over a few frames.
                asynchronous: home.loaded.length > 1 || home.prepared.length > 0
                focus: current
                sourceComponent: Section {
                    focus: true
                    sectionId: modelData.id
                    current: home.sectionId === sectionId
                    preparing: home.preparing === sectionId
                    released: home.released
                    releasedTiles: home.releasedTiles
                    tilesRow: home.tilesRow
                }
            }
        }

        Keys.onLeftPressed: menu.forceActiveFocus()
        // Up from the top row, to what is playing.
        Keys.onUpPressed: event => {
            if (nowPlaying.shown)
                nowPlaying.forceActiveFocus()
            else
                event.accepted = false
        }
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Back) {
                menu.forceActiveFocus()
                event.accepted = true
            }
        }
    }

    MainMenu {
        id: menu

        backdrop: backdrop
        height: home.height
        x: -(1 - home.reveal) * 180
        opacity: home.reveal
        focus: true
        collapsed: !activeFocus
        wantedId: NativeState.value("Home", "section", "")
        onCurrentIdChanged: {
            if (home.sectionId && moved)
                follow.restart()
            else
                home.show(currentId)
        }
        onMoving: home.restoreContent = false
        onEnterContent: home.enterContent()
    }

    // Focus goes to the rows once they can take it, if it was there when
    // Home closed or when they emptied; unless the user moves in the menu
    // first.
    property bool restoreContent: NativeState.value("Home", "focus", "menu") === "content"

    function restoreFocus() {
        if (restoreContent && section && section.focusable) {
            restoreContent = false
            content.forceActiveFocus()
        }
    }

    Connections {
        target: home.section
        function onFocusableChanged() {
            if (!home.section.focusable && content.activeFocus) {
                home.restoreContent = true
                menu.forceActiveFocus()
            } else {
                home.restoreFocus()
            }
        }
    }
    onSectionChanged: restoreFocus()

    readonly property bool contentFocused: content.activeFocus || restoreContent
    onContentFocusedChanged: if (open) NativeState.remember("Home", "focus", contentFocused ? "content" : "menu")
}

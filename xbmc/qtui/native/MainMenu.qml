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

// Home's main menu on frosted glass: the sections whose conditions hold,
// and the settings, power and search buttons below them. It narrows to a
// rail of icons while focus is elsewhere.
FocusScope {
    id: menu

    property Item backdrop
    property bool collapsed
    // Moves the menu out to the left, 0..1.
    property real away: 0

    readonly property alias currentIndex: list.currentIndex
    readonly property string currentId: list.currentItem ? list.currentItem.entryId : ""
    readonly property real expandedWidth: 440
    readonly property real railWidth: 120
    // The entry to select until the user moves along the menu.
    property string wantedId
    property bool moved: false

    signal enterContent()
    // The user moves along the menu or to its buttons.
    signal moving()

    function move() {
        moved = true
        moving()
    }

    // The ids of the entries shown, in order.
    function ids() {
        const result = []
        for (let i = 0; i < entries.count; ++i)
            result.push(entries.get(i).id)
        return result
    }

    function select(id) {
        for (let i = 0; i < entries.count; ++i) {
            if (entries.get(i).id === id) {
                list.currentIndex = i
                return
            }
        }
    }

    width: collapsed ? railWidth : expandedWidth
    Behavior on width { NumberAnimation { duration: Style.move; easing.type: Easing.OutCubic } }

    // Entries whose visibility condition holds, in menu order.
    ListModel { id: entries }

    Instantiator {
        id: conditions
        model: Data.menu
        delegate: InfoBool {
            expression: modelData.visible
            onValueChanged: Qt.callLater(menu.sync)
        }
        onObjectAdded: Qt.callLater(menu.sync)
    }

    function sync() {
        let row = 0
        for (let i = 0; i < Data.menu.length; ++i) {
            const condition = conditions.objectAt(i)
            if (!condition || !condition.value) {
                if (row < entries.count && entries.get(row).entry === i)
                    entries.remove(row)
                continue
            }
            if (row >= entries.count || entries.get(row).entry !== i)
                entries.insert(row, { entry: i, id: Data.menu[i].id })
            ++row
        }
        if (!moved && wantedId)
            select(wantedId)
    }

    function run(entry) {
        for (const [condition, builtin] of entry.actions) {
            if (!condition || Kodi.evaluate(condition)) {
                Kodi.execute(builtin)
                return
            }
        }
    }

    FrostedPanel {
        backdrop: menu.backdrop
        origin: Qt.point(menu.x, menu.y)
        width: menu.width
        height: menu.height
    }

    ListView {
        id: list

        y: 150
        width: menu.width
        height: 8 * 88
        clip: true
        focus: true
        model: entries
        keyNavigationEnabled: true
        highlightRangeMode: ListView.NoHighlightRange
        highlightFollowsCurrentItem: false
        boundsBehavior: Flickable.StopAtBounds

        highlight: Item {
            y: list.currentItem ? list.currentItem.y : 0
            Behavior on y {
                enabled: menu.moved
                SpringAnimation { spring: 4; damping: 0.45; epsilon: 0.25 }
            }

            Artwork {
                x: 16
                y: 8
                width: menu.collapsed ? menu.railWidth - 32 : menu.expandedWidth - 32
                height: 72
                fill: menu.collapsed ? "#30ffffff" : Style.accent
                shadow: menu.collapsed ? 0 : Style.focusShadow
                Behavior on width { NumberAnimation { duration: Style.move; easing.type: Easing.OutCubic } }
                Behavior on fill { ColorAnimation { duration: Style.quick } }
            }
        }

        delegate: Item {
            id: item

            required property int entry
            readonly property var spec: Data.menu[entry]
            readonly property string entryId: spec.id
            readonly property bool current: ListView.isCurrentItem

            width: list.width
            height: 88

            Image {
                x: 38
                anchors.verticalCenter: parent.verticalCenter
                width: 44
                height: 44
                sourceSize: Qt.size(44, 44)
                source: Kodi.image(item.spec.icon)
                opacity: item.current || !menu.collapsed ? 1 : 0.55
                Behavior on opacity { NumberAnimation { duration: Style.quick } }
            }

            Text {
                x: 112
                anchors.verticalCenter: parent.verticalCenter
                width: menu.expandedWidth - x - 30
                text: Kodi.localize(item.spec.label)
                font.family: Style.font
                font.pixelSize: 33
                color: Style.text
                elide: Text.ElideRight
                opacity: menu.collapsed ? 0 : (item.current && menu.activeFocus ? 1 : 0.8)
                Behavior on opacity { NumberAnimation { duration: Style.quick } }
            }
        }

        Keys.onReturnPressed: menu.run(currentItem.spec)
        Keys.onEnterPressed: menu.run(currentItem.spec)
        Keys.onRightPressed: event => {
            menu.enterContent()
            event.accepted = !menu.activeFocus
        }
        Keys.onUpPressed: event => {
            menu.move()
            if (currentIndex > 0)
                event.accepted = false
            else
                buttons.focusLast()
        }
        Keys.onDownPressed: event => {
            menu.move()
            if (currentIndex < count - 1)
                event.accepted = false
            else
                buttons.focusFirst()
        }
    }

    Glide {
        view: list
        before: 88
        after: 88
        instant: !menu.moved
    }

    Row {
        id: buttons

        function focusFirst() { repeater.itemAt(0).forceActiveFocus() }
        function focusLast() { repeater.itemAt(repeater.count - 1).forceActiveFocus() }

        x: (menu.expandedWidth - width) / 2
        y: 940
        spacing: 30
        opacity: menu.collapsed ? 0 : 1
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: Style.quick } }

        Repeater {
            id: repeater
            model: Data.buttons

            delegate: FocusScope {
                id: button

                required property var modelData
                required property int index

                width: 84
                height: 84
                activeFocusOnTab: true

                Artwork {
                    anchors.fill: parent
                    radius: width / 2
                    fill: button.activeFocus ? Style.accent : "#1effffff"
                    shadow: button.activeFocus ? Style.focusShadow : 0
                    lit: 0
                }

                Image {
                    anchors.centerIn: parent
                    width: 40
                    height: 40
                    sourceSize: Qt.size(40, 40)
                    source: Kodi.image(button.modelData.icon)
                    opacity: button.activeFocus ? 1 : 0.7
                }

                scale: activeFocus ? 1.08 : 1
                Behavior on scale { SpringAnimation { spring: 5; damping: 0.3; epsilon: 0.002 } }

                Keys.onReturnPressed: Kodi.execute(modelData.action)
                Keys.onEnterPressed: Kodi.execute(modelData.action)
                Keys.onLeftPressed: event => {
                    if (index > 0)
                        repeater.itemAt(index - 1).forceActiveFocus()
                    else
                        event.accepted = false
                }
                Keys.onRightPressed: event => {
                    if (index < repeater.count - 1) {
                        repeater.itemAt(index + 1).forceActiveFocus()
                    } else {
                        menu.enterContent()
                        event.accepted = !button.activeFocus
                    }
                }
                Keys.onUpPressed: {
                    menu.move()
                    list.currentIndex = list.count - 1
                    list.forceActiveFocus()
                }
                Keys.onDownPressed: {
                    menu.move()
                    list.currentIndex = 0
                    list.forceActiveFocus()
                }
            }
        }
    }
}

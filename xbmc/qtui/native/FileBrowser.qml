/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The file browser settings and source dialogs open to pick a folder, a file
// or an image. CGUIDialogFileBrowser lists the directory in panel 450, or
// in 451 as thumbnails when it browses for images, and says the chosen
// path in label 412; its buttons are OK (413), cancel (414), and new folder
// (415) and flip (416) when it enables them. Kodi decides with the item it
// has selected, so its selection and focus follow this one's.
FocusScope {
    id: dialog

    property bool open
    property bool busy
    // Hidden, not destroyed, when the window closes.
    property bool keepAlive: true
    // Its key handler answers moves ahead of Kodi's main loop.
    readonly property bool earlyKeys: true

    width: 1920
    height: 1080
    focus: true

    WindowItems {
        id: window
        active: false
    }
    WindowItems {
        id: listItems
        control: 450
    }
    WindowItems {
        id: thumbItems
        control: 451
    }
    // Kodi fills the view it shows and empties the other.
    readonly property bool thumbs: thumbItems.count > 0
    readonly property var rows: thumbs ? thumbItems : listItems
    readonly property int count: rows.count

    ContainerState {
        id: kodiList
        controlId: dialog.thumbs ? 451 : 450
    }
    ControlState { id: viewControl; controlId: dialog.thumbs ? 451 : 450 }
    ControlState { id: heading; controlId: 411 }
    ControlState { id: pathLabel; controlId: 412 }
    ControlState { id: ok; controlId: 413 }
    ControlState { id: cancel; controlId: 414 }
    ControlState { id: newFolder; controlId: 415 }
    ControlState { id: flip; controlId: 416 }
    readonly property var buttons: [ok, cancel, newFolder, flip].filter(b => b.exists && b.visible
                                                                         && (b === ok || b === cancel || b.enabled))

    // "list" or "buttons"
    property string zone: "list"
    property int button: 0
    // the place Kodi gives the dialog, until a key moves it; a new directory gives it again
    property bool moved: false
    readonly property var view: thumbs ? grid : list
    readonly property int columns: thumbs ? 5 : 1

    function place() {
        if (!open || moved)
            return
        if (count === 0 || kodiButton >= 0) {
            zone = "buttons"
            button = kodiButton >= 0 ? kodiButton : nextButton(-1, 1)
        } else {
            zone = "list"
        }
        if (count > 0)
            view.currentIndex = Math.min(Math.max(kodiList.offset + kodiList.cursor, 0), count - 1)
    }
    // once the view is laid out, which a model change does
    function reveal() {
        if (view.currentIndex >= 0)
            view.positionViewAtIndex(view.currentIndex, thumbs ? GridView.Contain : ListView.Contain)
    }
    // bumped when the window's items change
    property int revision: 0
    // the directory starts with its parent folder
    readonly property bool parentRow: {
        revision
        const shown = thumbItems.count > 0 ? thumbItems : listItems
        return shown.count > 0 && shown.get(0).isParentFolder
    }
    function entered() {
        revision++
        moved = false
        place()
        Qt.callLater(reveal)
    }
    // the button Kodi has focused, -1 for none
    readonly property int kodiButton: buttons.findIndex(b => b.focused)
    onCountChanged: place()
    onKodiButtonChanged: place()
    onButtonsChanged: if (button >= buttons.length) button = Math.max(buttons.length - 1, 0)
    onThumbsChanged: entered()
    Connections {
        target: dialog.rows
        function onModelReset() { dialog.entered() }
        function onRowsInserted() { dialog.entered() }
        function onRowsRemoved() { dialog.entered() }
    }
    Connections {
        target: kodiList
        function onOffsetChanged() { dialog.place() }
        function onCursorChanged() { dialog.place() }
    }
    // the letter, SMS and typed-letter jumps move Kodi's list, which the dialog then follows
    Connections {
        target: Kodi
        enabled: dialog.open && dialog.activeFocus && dialog.zone === "list" && dialog.count > 0
        function onActionTriggered(action) {
            const id = action.id
            if (id === 140 || id === 141 || (id >= 142 && id <= 149) || id === 0xFFFE) {
                dialog.moved = false
                viewControl.act(id, action.text)
                action.accepted = true
            }
        }
    }

    // the next button from \p from that Kodi can focus, \p by 1 or -1, round the end
    function nextButton(from, by) {
        for (let i = 1; i <= buttons.length; ++i) {
            const at = (from + by * i + 2 * buttons.length) % buttons.length
            if (buttons[at].enabled)
                return at
        }
        return Math.max(from, 0)
    }
    // Kodi's focus follows the lit row or button
    function follow() {
        if (!moved)
            return
        if (zone === "buttons" && button < buttons.length) {
            buttons[button].act("noop")
        } else if (zone === "list" && view.currentIndex >= 0) {
            viewControl.act("noop")
            rows.act(view.currentIndex, "noop")
        }
    }

    property real appear: 0

    onOpenChanged: {
        busy = true
        if (open) {
            moved = false
            place()
            leaving.stop()
            arrival.restart()
        } else {
            arrival.stop()
            leaving.restart()
        }
    }

    NumberAnimation {
        id: arrival
        target: dialog
        property: "appear"
        to: 1
        duration: Style.quick
        easing.type: Easing.OutCubic
        onFinished: dialog.busy = false
    }
    NumberAnimation {
        id: leaving
        target: dialog
        property: "appear"
        to: 0
        duration: 120
        easing.type: Easing.InCubic
        onFinished: dialog.busy = false
    }

    // the lit row, for the preview
    readonly property var current: count > 0 && view.currentIndex >= 0 && view.currentIndex < count
                                   ? rows.get(view.currentIndex) : null

    Rectangle {
        anchors.fill: parent
        color: "#99000000"
        opacity: dialog.appear
    }

    Rectangle {
        id: panel
        anchors.centerIn: parent
        width: 1560
        height: footer.y + footer.height
        color: Style.dialog
        opacity: dialog.appear
        scale: 0.96 + 0.04 * dialog.appear

        Rectangle {
            id: header
            width: parent.width
            height: 84
            color: "#e6101418"

            Text {
                anchors.verticalCenter: parent.verticalCenter
                x: 36
                width: parent.width - 72 - countText.width
                text: heading.label
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 34
                color: Style.text
            }
            Text {
                id: countText
                anchors.verticalCenter: parent.verticalCenter
                anchors.right: parent.right
                anchors.rightMargin: 36
                // as Kodi counts them, without the parent folder
                readonly property int items: dialog.count - (dialog.parentRow ? 1 : 0)
                visible: items > 0
                text: items + " " + Kodi.localize(31036)
                font.family: Style.font
                font.pixelSize: 24
                color: Style.dimText
            }
        }

        Item {
            id: body
            x: 28
            y: header.height + 20
            width: 1060
            height: 700
            clip: true

            ListView {
                id: list
                anchors.fill: parent
                visible: !dialog.thumbs
                interactive: false
                highlightFollowsCurrentItem: false
                keyNavigationEnabled: false
                model: dialog.thumbs ? null : listItems
                onCurrentIndexChanged: Qt.callLater(dialog.reveal)
                Behavior on contentY {
                    NumberAnimation { duration: Style.quick; easing.type: Easing.OutCubic }
                }

                delegate: Rectangle {
                    id: row

                    required property int index
                    required property string label
                    required property string label2
                    required property bool isSelected
                    required property var art

                    readonly property bool lit: dialog.zone === "list" && index === list.currentIndex

                    width: list.width
                    height: 70
                    color: lit ? Style.accent : "transparent"

                    Image {
                        x: 14
                        anchors.verticalCenter: parent.verticalCenter
                        width: 42
                        height: 42
                        sourceSize: Qt.size(42, 42)
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                        source: Kodi.image(row.art.icon || "DefaultFolder.png")
                    }
                    Text {
                        x: 74
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - x - 24 - (detail.text !== "" ? detail.width + 24 : 0)
                               - (mark.visible ? mark.width + 20 : 0)
                        text: row.label
                        elide: Text.ElideMiddle
                        font.family: Style.font
                        font.pixelSize: 28
                        color: Style.text
                    }
                    Text {
                        id: detail
                        anchors.right: mark.visible ? mark.left : parent.right
                        anchors.rightMargin: 24
                        anchors.verticalCenter: parent.verticalCenter
                        text: row.label2
                        font.family: Style.font
                        font.pixelSize: 22
                        color: row.lit ? Style.text : Style.dimText
                    }
                    // chosen, when the browser takes several files
                    Rectangle {
                        id: mark
                        anchors.right: parent.right
                        anchors.rightMargin: 24
                        anchors.verticalCenter: parent.verticalCenter
                        width: 18
                        height: 18
                        visible: row.isSelected
                        color: row.lit ? Style.text : Style.accent
                    }
                }
            }

            GridView {
                id: grid
                anchors.fill: parent
                visible: dialog.thumbs
                cellWidth: width / 5
                cellHeight: 233
                interactive: false
                highlightFollowsCurrentItem: false
                keyNavigationEnabled: false
                model: dialog.thumbs ? thumbItems : null
                onCurrentIndexChanged: Qt.callLater(dialog.reveal)
                Behavior on contentY {
                    NumberAnimation { duration: Style.quick; easing.type: Easing.OutCubic }
                }

                delegate: Item {
                    id: tile

                    required property int index
                    required property string label
                    required property bool isSelected
                    required property var art

                    readonly property bool lit: dialog.zone === "list" && index === grid.currentIndex

                    width: grid.cellWidth
                    height: grid.cellHeight

                    Artwork {
                        id: picture
                        x: 8
                        y: 8
                        width: parent.width - 16
                        height: 160
                        source: tile.art.thumb || ""
                        fallbackIcon: tile.art.icon || "DefaultPicture.png"
                        lit: tile.lit ? 1 : 0
                    }
                    Rectangle {
                        anchors.fill: picture
                        anchors.margins: -4
                        visible: tile.lit
                        color: "transparent"
                        border.width: 4
                        border.color: Style.accent
                    }
                    Rectangle {
                        anchors.right: picture.right
                        anchors.top: picture.top
                        anchors.margins: 10
                        width: 18
                        height: 18
                        visible: tile.isSelected
                        color: Style.accent
                    }
                    Text {
                        x: picture.x
                        y: picture.y + picture.height + 10
                        width: picture.width
                        horizontalAlignment: Text.AlignHCenter
                        text: tile.label
                        elide: Text.ElideMiddle
                        font.family: Style.font
                        font.pixelSize: 22
                        color: tile.lit ? Style.text : Style.dimText
                    }
                }
            }

            Text {
                anchors.centerIn: parent
                visible: dialog.count === 0
                text: Kodi.localize(31025)
                font.family: Style.font
                font.pixelSize: 28
                color: Style.dimText
            }
        }

        // where the view is in the directory
        Rectangle {
            x: body.x + body.width + 8
            y: body.y
            width: 6
            height: body.height
            visible: dialog.view.contentHeight > body.height
            color: "#1fffffff"

            Rectangle {
                readonly property real end: Math.max(1, dialog.view.contentHeight - body.height)
                width: parent.width
                height: Math.max(40, parent.height * body.height / Math.max(body.height, dialog.view.contentHeight))
                y: (parent.height - height) * Math.min(1, Math.max(0, (dialog.view.contentY - dialog.view.originY) / end))
                color: Style.accent
            }
        }

        Column {
            id: side
            x: body.x + body.width + 40
            y: body.y
            width: panel.width - x - 28
            spacing: 8

            Repeater {
                model: dialog.buttons

                delegate: Rectangle {
                    required property int index
                    required property var modelData

                    readonly property bool lit: dialog.zone === "buttons" && index === dialog.button

                    width: side.width
                    height: 70
                    color: lit ? Style.accent : "#1fffffff"
                    opacity: modelData.enabled ? 1 : 0.4

                    Text {
                        anchors.centerIn: parent
                        width: parent.width - 48
                        horizontalAlignment: Text.AlignHCenter
                        text: parent.modelData.label
                        elide: Text.ElideRight
                        font.family: Style.font
                        font.pixelSize: 28
                        color: Style.text
                    }
                }
            }
        }

        // the lit item's picture, as Kodi gives it
        Artwork {
            x: side.x
            width: side.width
            height: 300
            y: body.y + body.height - height
            visible: !dialog.thumbs && dialog.current !== null && !!dialog.current.art.thumb
            source: visible ? dialog.current.art.thumb : ""
            fill: "transparent"
        }

        // the path OK would choose
        Item {
            id: footer
            y: body.y + body.height + 12
            width: panel.width
            height: 72

            Text {
                x: 36
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 72
                text: pathLabel.label
                elide: Text.ElideMiddle
                font.family: Style.font
                font.pixelSize: 24
                color: Style.dimText
            }
        }
    }

    Keys.onPressed: event => {
        if (!open) {
            event.accepted = event.key !== Qt.Key_Back
            return
        }
        const at = view.currentIndex
        const inList = zone === "list" && count > 0
        const pageRows = thumbs ? 3 : 10
        switch (event.key) {
        case Qt.Key_Up:
        case Qt.Key_Down: {
            moved = true
            const by = event.key === Qt.Key_Down ? columns : -columns
            if (inList && at + by >= 0 && at + by < count)
                view.currentIndex = at + by
            else if (inList && !thumbs && count > 1)
                view.currentIndex = by > 0 ? 0 : count - 1
            else if (zone === "buttons" && buttons.length > 0)
                button = nextButton(button, by > 0 ? 1 : -1)
            follow()
            event.accepted = true
            break
        }
        case Qt.Key_PageUp:
        case Qt.Key_PageDown:
        case Qt.Key_Home:
        case Qt.Key_End: {
            moved = true
            if (inList) {
                const column = at % columns
                const to = event.key === Qt.Key_Home ? 0
                         : event.key === Qt.Key_End ? count - 1
                         : at + pageRows * columns * (event.key === Qt.Key_PageDown ? 1 : -1)
                view.currentIndex = Math.min(Math.max(to, event.key === Qt.Key_PageUp ? column : 0), count - 1)
                follow()
            }
            event.accepted = true
            break
        }
        case Qt.Key_Left:
        case Qt.Key_Right: {
            moved = true
            const right = event.key === Qt.Key_Right
            if (inList && thumbs && (right ? at % columns < columns - 1 && at < count - 1 : at % columns > 0)) {
                view.currentIndex = at + (right ? 1 : -1)
                follow()
            } else if (zone === "list" && buttons.length > 0) {
                zone = "buttons"
                button = nextButton(-1, 1)
                follow()
            } else if (zone === "buttons" && count > 0) {
                zone = "list"
                follow()
            }
            event.accepted = true
            break
        }
        case Qt.Key_Return:
        case Qt.Key_Enter:
            moved = true
            if (inList && at >= 0) {
                rows.act(at, "select")
                // marking a file moves Kodi on to the next
                moved = false
            } else if (zone === "buttons" && button < buttons.length)
                window.click(buttons[button].controlId)
            event.accepted = true
            break
        default:
            event.accepted = false
        }
    }
}

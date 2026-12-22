/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// qtui-when: Window.Is(selectdialog) | Window.Is(dialogselectvideo) | Window.Is(dialogselectaudio) | Window.Is(dialogselectsubtitle)
import QtQuick
import Kodi

// The select dialog. CGUIDialogSelect fills its list (3, or 6 with
// details), keeps what is chosen and shows the buttons it offers (5 and 8,
// OK in a multiple choice; 7, cancel); this shows them and gives it the
// presses. The player's video, audio and subtitle stream choices are select
// dialogs of their own, whose rows tell a stream's codec, channels or
// resolution and flags under its name.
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
        id: simple
        control: 3
    }
    WindowItems {
        id: detailed
        control: 6
    }
    // Kodi fills the view it shows and empties the other.
    readonly property bool details: detailed.count > 0
    readonly property var rows: details ? detailed : simple
    readonly property int count: rows.count
    // Nothing to choose: a line saying so, and the buttons under it as in
    // the other dialogs.
    readonly property bool empty: count === 0
    // the kind of stream the dialog chooses, if it is a stream choice
    readonly property string streams: ({ 12300: "video", 12301: "audio", 12302: "subtitle" })[kodiWindowId] || ""

    readonly property var hdrNames: ({ dolbyvision: "Dolby Vision", hdr10: "HDR10", hdr10plus: "HDR10+", hlg: "HLG" })
    readonly property var codecNames: ({ hevc: "HEVC", h264: "H.264", av1: "AV1", vp9: "VP9", vp8: "VP8",
                                         mpeg2video: "MPEG-2", mpeg4: "MPEG-4", vc1: "VC-1" })
    // Kodi gives kb/s; none when unknown
    function bitrate(kbps) {
        return !(kbps > 0) ? "" : kbps >= 1000 ? (kbps / 1000).toFixed(1) + " Mb/s" : kbps + " kb/s"
    }
    function streamInfo(index, name) {
        return rows.info(index, "ListItem.Property(stream." + name + ")")
    }
    // a video stream without a name, by what it is: "4K Dolby Vision", "1080p"
    function videoTitle(index) {
        const size = streamInfo(index, "resolution").split("x").map(Number)
        const w = size[0] || 0, h = size[1] || 0
        const resolution = w >= 3200 || h >= 1700 ? "4K" : w >= 1800 || h >= 1000 ? "1080p"
                         : w >= 1200 || h >= 700 ? "720p" : w > 0 ? "SD" : ""
        return [resolution, hdrNames[streamInfo(index, "hdrtype")] || ""].filter(t => t !== "").join(" ")
    }
    function streamTitle(index, label) {
        return label !== "" ? label : streams === "video" && videoTitle(index) !== "" ? videoTitle(index)
                                    : Kodi.localize(13205)
    }
    // what Kodi gives a stream's row beside its title, each part once: one whose words another
    // part (or the title) already has is left out
    function streamDetail(index, title) {
        const p = name => streamInfo(index, name)
        const fps = p("fps")
        const codec = codecNames[p("codec")] || p("codec")
        const parts = streams === "video" ? [p("resolution"), fps !== "" ? Kodi.localize(38016).replace("{0:d}", fps) : "",
                                             hdrNames[p("hdrtype")] || "", codec, bitrate(Number(p("bitrate")))]
                    : streams === "audio" ? [p("codecdesc"), p("channels")]
                    : [p("codecdesc") || codec]
        parts.push(p("description"))
        const words = t => t.toLowerCase().split(/[^a-z0-9.+]+/).filter(w => w !== "")
        const within = (a, b) => a.length > 0 && a.every(w => b.indexOf(w) >= 0)
        const shown = parts.filter(t => t !== "")
        const kept = shown.filter((t, i) => !within(words(t), words(title))
                                  && !shown.some((o, j) => j !== i && within(words(t), words(o))
                                                         && (words(o).length > words(t).length || j < i)))
        const flags = [["isdefault", 39105], ["isforced", 39106], ["ishearingimpaired", 39107],
                       ["isvisualimpaired", 39108], ["isoriginal", 39111]]
                      .filter(f => p(f[0]) === "true").map(f => Kodi.localize(f[1]))
        return kept.concat(flags).join("  \u00b7  ")
    }

    ContainerState {
        id: kodiList
        controlId: dialog.details ? 6 : 3
    }
    ControlState { id: heading; controlId: 1 }
    ControlState { id: extra; controlId: 5 }
    ControlState { id: extra2; controlId: 8 }
    ControlState { id: cancel; controlId: 7 }
    readonly property var buttons: [extra, extra2, cancel].filter(b => b.exists && b.visible)

    readonly property int rowHeight: details ? 126 : 70
    readonly property int maxRows: details ? 5 : 9

    // "list" or "buttons"
    property string zone: "list"
    property int button: 0
    // the place Kodi gives the dialog, until a key moves it
    property bool moved: false

    function place() {
        if (!open || moved)
            return
        const focused = buttons.findIndex(b => b.focused)
        if (count === 0 || focused >= 0) {
            zone = "buttons"
            button = Math.max(focused, 0)
        } else {
            zone = "list"
        }
        if (count > 0)
            list.currentIndex = Math.min(Math.max(kodiList.offset + kodiList.cursor, 0), count - 1)
    }
    // once the view is laid out, which a model change does
    function reveal() {
        if (list.currentIndex >= 0)
            list.positionViewAtIndex(list.currentIndex, ListView.Contain)
    }
    onCountChanged: place()
    onButtonsChanged: place()
    Connections {
        target: kodiList
        function onOffsetChanged() { dialog.place() }
        function onCursorChanged() { dialog.place() }
    }
    Connections {
        target: extra
        function onFocusedChanged() { dialog.place() }
    }
    Connections {
        target: cancel
        function onFocusedChanged() { dialog.place() }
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

    ImageAdmission {
        id: images
        limit: 4
    }

    Rectangle {
        anchors.fill: parent
        color: "#99000000"
        opacity: dialog.appear
    }

    Rectangle {
        id: panel
        anchors.centerIn: parent
        width: dialog.empty ? 1000 : 1220
        height: header.height + (dialog.empty ? emptyText.height + 80 + bottom.height + 40
                                              : Math.max(list.height, side.height))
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
                width: parent.width - 72
                text: heading.label
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 34
                color: Style.text
            }
        }

        Text {
            id: emptyText
            x: 40
            y: header.height + 40
            width: parent.width - 80
            visible: dialog.empty
            text: Kodi.localize(2080)
            font.family: Style.font
            font.pixelSize: 28
            color: Style.dimText
        }

        Row {
            id: bottom
            anchors.horizontalCenter: parent.horizontalCenter
            y: emptyText.y + emptyText.height + 40
            visible: dialog.empty

            Repeater {
                model: dialog.empty ? dialog.buttons : []

                delegate: Rectangle {
                    required property int index
                    required property var modelData
                    readonly property bool lit: index === dialog.button

                    width: 280
                    height: 70
                    color: lit ? Style.accent : "#1fffffff"

                    Text {
                        anchors.centerIn: parent
                        width: parent.width - 32
                        horizontalAlignment: Text.AlignHCenter
                        text: modelData.label
                        elide: Text.ElideRight
                        font.family: Style.font
                        font.pixelSize: 28
                        color: Style.text
                    }
                }
            }
        }

        ListView {
            id: list
            y: header.height
            visible: !dialog.empty
            width: 920
            height: Math.max(Math.min(dialog.count, dialog.maxRows), 1) * dialog.rowHeight
            clip: true
            interactive: false
            highlightFollowsCurrentItem: false
            model: dialog.rows
            onCurrentIndexChanged: Qt.callLater(dialog.reveal)

            delegate: Rectangle {
                id: row

                required property int index
                required property string label
                required property string label2
                required property bool isSelected
                required property var art

                readonly property bool lit: dialog.zone === "list" && index === list.currentIndex
                readonly property string image: dialog.details ? art.thumb || art.icon || "" : ""
                // ImageAdmission's, the nearest to focus first
                property bool admitted: false
                property var admittedFor
                readonly property real priority: Math.abs(index - list.currentIndex)
                function admits() {
                    return admitted && (admittedFor === undefined || admittedFor === image)
                }
                onImageChanged: if (image) images.request(row)
                Component.onCompleted: if (image) images.request(row)
                Component.onDestruction: images.release(row)

                width: list.width
                height: dialog.rowHeight
                color: lit ? Style.accent : "transparent"

                Image {
                    id: thumb
                    x: 12
                    y: 8
                    width: 110
                    height: 110
                    visible: dialog.details
                    fillMode: Image.PreserveAspectFit
                    sourceSize: Qt.size(width, height)
                    source: visible && row.image && row.admits() ? Kodi.image(row.image) : ""
                }

                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    x: dialog.details && !dialog.streams ? 140 : 36
                    width: parent.width - x - 84
                    spacing: 4

                    Text {
                        width: parent.width
                        // a stream without a name or language is "Unknown", as Kodi names such an audio
                        // stream; a video stream is named by what it is
                        text: dialog.streams ? dialog.streamTitle(row.index, row.label) : row.label
                        elide: Text.ElideRight
                        font.family: Style.font
                        font.pixelSize: 30
                        color: Style.text
                    }
                    Text {
                        width: parent.width
                        visible: dialog.details && text !== ""
                        text: dialog.streams ? dialog.streamDetail(row.index, dialog.streamTitle(row.index, row.label)) : row.label2
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                        font.family: Style.font
                        font.pixelSize: 22
                        color: row.lit ? Style.text : Style.dimText
                    }
                }

                // chosen
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.right: parent.right
                    anchors.rightMargin: 36
                    width: 18
                    height: 18
                    visible: row.isSelected
                    color: row.lit ? Style.text : Style.accent
                }
            }
        }

        Column {
            id: side
            x: list.width
            y: header.height
            width: panel.width - list.width
            visible: !dialog.empty

            Repeater {
                model: dialog.empty ? [] : dialog.buttons

                delegate: Rectangle {
                    required property int index
                    required property var modelData
                    readonly property bool lit: dialog.zone === "buttons" && index === dialog.button

                    width: side.width
                    height: 70
                    color: lit ? Style.accent : "transparent"

                    Text {
                        anchors.centerIn: parent
                        width: parent.width - 48
                        horizontalAlignment: Text.AlignHCenter
                        text: modelData.label
                        elide: Text.ElideRight
                        font.family: Style.font
                        font.pixelSize: 28
                        color: Style.text
                    }
                }
            }
        }
    }

    function moveList(step) {
        if (count === 0)
            return
        list.currentIndex = (list.currentIndex + step + count) % count
    }

    Keys.onPressed: event => {
        if (!open) {
            event.accepted = event.key !== Qt.Key_Back
            return
        }
        const inList = zone === "list" && count > 0
        switch (event.key) {
        case Qt.Key_Up:
        case Qt.Key_Down:
            moved = true
            if (inList)
                moveList(event.key === Qt.Key_Down ? 1 : -1)
            else if (!empty)
                button = Math.min(Math.max(button + (event.key === Qt.Key_Down ? 1 : -1), 0), buttons.length - 1)
            event.accepted = true
            break
        case Qt.Key_PageUp:
        case Qt.Key_PageDown:
            moved = true
            if (inList)
                list.currentIndex = Math.min(Math.max(list.currentIndex + (event.key === Qt.Key_PageDown ? maxRows : -maxRows), 0), count - 1)
            event.accepted = true
            break
        case Qt.Key_Left:
        case Qt.Key_Right:
            moved = true
            if (empty)
                button = Math.min(Math.max(button + (event.key === Qt.Key_Right ? 1 : -1), 0), buttons.length - 1)
            else if (event.key === Qt.Key_Right && buttons.length > 0)
                zone = "buttons"
            else if (event.key === Qt.Key_Left && count > 0)
                zone = "list"
            event.accepted = true
            break
        case Qt.Key_Return:
        case Qt.Key_Enter:
            moved = true
            if (inList)
                rows.act(list.currentIndex, "select")
            else if (button < buttons.length)
                window.click(buttons[button].controlId)
            event.accepted = true
            break
        default:
            event.accepted = false
        }
    }
}

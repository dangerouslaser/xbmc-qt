/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// An add-on's information: its icon, name, version and author, what it is
// and does, where it came from, its screenshots, and what can be done with
// it. Kodi's dialog stays the controller: the add-on is its item, the
// screenshots its container 50, and the buttons its buttons by id, shown
// while it shows and enables them, with its labels (Install or Uninstall,
// Enable or Disable, Open, Run or Use).
FocusScope {
    id: dialog

    property bool open
    property bool busy
    // Hidden, not destroyed, when the window closes.
    property bool keepAlive: true
    readonly property bool earlyKeys: true

    width: 1920
    height: 1080
    focus: true

    WindowItems {
        id: shown
        active: dialog.open || dialog.started
    }
    WindowItems {
        id: shots
        control: 50
        active: dialog.open || dialog.started
    }
    readonly property var item: shown.item
    readonly property bool ready: shown.count > 0
    readonly property var art: item.art || ({})
    readonly property string icon: art.thumb || art.icon || ""
    readonly property string fanart: art.fanart || ""

    // A label of the add-on, as Kodi answers it, without its markup.
    function label(name) {
        item.key
        return plain(shown.infoRevision >= 0 ? shown.infoLater(0, name) : "")
    }
    // [CR] a new line, the rest of Kodi's markup dropped
    function plain(text) {
        return text.replace(/\[CR\]/g, "\n")
                   .replace(/\[\/?(B|I|LIGHT|UPPERCASE|LOWERCASE|CAPITALIZE|TABS)\]|\[COLOR [^\]]*\]|\[\/COLOR\]/g, "")
    }

    readonly property string name: label("ListItem.AddonName") || item.label || ""
    readonly property string version: label("ListItem.AddonVersion")
    readonly property string summary: label("ListItem.AddonSummary")
    readonly property string description: label("ListItem.AddonDescription").trim()
    readonly property string news: label("ListItem.AddonNews").trim()
    readonly property string disclaimer: label("ListItem.AddonDisclaimer")
    readonly property string lifecycle: label("ListItem.AddonLifecycleType")
    readonly property bool marked: lifecycle !== "" && (lifecycle === Kodi.localize(24170) || lifecycle === Kodi.localize(24171))

    // Where the icon rests, the text column beside it, and the actions.
    readonly property rect box: Qt.rect(96, 120, 400, 400)
    readonly property real textX: box.x + box.width + 64
    readonly property real textRight: 1824
    readonly property real actionsY: 860
    readonly property real shotsY: actionsY - 40 - 180
    readonly property real textBottom: shots.count > 0 ? shotsY - 36 : actionsY - 40

    property real appear: 0
    property bool started: false
    // What has focus: "about", "shots" or "actions"; an open panel: "about".
    property string section: "actions"
    property string panel: ""

    onOpenChanged: open ? begin() : end()
    onReadyChanged: if (ready && open && !started) begin()
    readonly property string itemKey: item.key || ""
    onItemKeyChanged: if (started) home()

    function begin() {
        if (!ready)
            return
        started = true
        busy = true
        leaving.stop()
        home()
        arrival.restart()
    }
    function end() {
        arrival.stop()
        if (!started) {
            busy = false
            return
        }
        busy = true
        leaving.restart()
    }
    function home() {
        section = "actions"
        panel = ""
        shotList.currentIndex = 0
        actions.currentIndex = Math.max(0, actionList.findIndex(a => a.control.focused))
    }

    NumberAnimation {
        id: arrival
        target: dialog
        property: "appear"
        to: 1
        duration: Style.move
        easing.type: Easing.OutCubic
        onFinished: dialog.busy = false
    }
    NumberAnimation {
        id: leaving
        target: dialog
        property: "appear"
        to: 0
        duration: 220
        easing.type: Easing.InCubic
        onFinished: {
            dialog.started = false
            dialog.busy = false
        }
    }

    Loader {
        anchors.fill: parent
        active: dialog.started
        opacity: dialog.appear
        sourceComponent: Backdrop {
            fanart: dialog.fanart
            textArea: Qt.rect(0, 0, 1, 1)
        }
    }

    Item {
        id: content
        anchors.fill: parent
        visible: dialog.started

        // The icon; a deprecated or broken add-on says so across it.
        Item {
            x: dialog.box.x - 60 * (1 - dialog.appear)
            y: dialog.box.y
            width: dialog.box.width
            height: dialog.box.height
            opacity: dialog.appear

            Rectangle {
                anchors.fill: parent
                color: "#26ffffff"
            }
            Image {
                id: iconImage
                anchors.fill: parent
                fillMode: Image.PreserveAspectFit
                sourceSize: Qt.size(width, height)
                source: dialog.icon ? Kodi.image(dialog.icon) : ""
                opacity: status === Image.Ready ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: Style.quick } }
            }
            Image {
                anchors.centerIn: parent
                width: 136
                height: 136
                visible: !dialog.icon || iconImage.status === Image.Error
                opacity: 0.55
                fillMode: Image.PreserveAspectFit
                sourceSize: Qt.size(136, 136)
                source: visible ? Kodi.image("DefaultAddon.png") : ""
            }
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 64
                visible: dialog.marked
                color: dialog.lifecycle === Kodi.localize(24171) ? "#d0443a" : "#b87a1c"
                Text {
                    anchors.centerIn: parent
                    text: dialog.lifecycle
                    font.family: Style.boldFont
                    font.bold: true
                    font.pixelSize: 26
                    font.capitalization: Font.AllUppercase
                    font.letterSpacing: 1
                    color: Style.text
                }
            }
        }

        // Estuary's facts under the icon: { label, value }.
        Column {
            x: dialog.box.x
            y: dialog.box.y + dialog.box.height + 32
            width: dialog.box.width
            spacing: 14
            opacity: dialog.appear

            Repeater {
                model: dialog.details
                Column {
                    required property var modelData
                    width: parent.width
                    Text {
                        text: modelData.label
                        font.family: Style.font
                        font.pixelSize: 22
                        font.capitalization: Font.AllUppercase
                        font.letterSpacing: 1
                        color: Style.dimText
                    }
                    Text {
                        width: parent.width
                        text: modelData.value
                        elide: Text.ElideRight
                        font.family: Style.font
                        font.pixelSize: 27
                        color: "#d8f0f0f0"
                    }
                }
            }
        }

        // What it is, its state, its summary and description.
        Column {
            id: textColumn

            x: dialog.textX
            y: dialog.box.y
            width: dialog.textRight - dialog.textX
            spacing: 12
            opacity: dialog.appear * (dialog.panel === "" ? 1 : 0)
            transform: Translate { y: 24 * (1 - dialog.appear) }
            Behavior on opacity { enabled: dialog.appear === 1; NumberAnimation { duration: Style.quick } }

            Text {
                id: typeText
                width: parent.width
                visible: text !== ""
                text: dialog.label("ListItem.AddonType")
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 28
                color: Style.dimText
            }

            Text {
                id: title
                width: parent.width
                text: dialog.name
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                elide: Text.ElideRight
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 58
                lineHeight: 0.92
                color: Style.text
            }

            // its version and author, then its state
            Flow {
                id: factsRow
                width: parent.width
                spacing: 16
                visible: dialog.facts.length > 0 || dialog.badges.length > 0

                Repeater {
                    model: dialog.facts
                    Row {
                        required property var modelData
                        required property int index
                        height: 40
                        spacing: 16
                        Rectangle {
                            visible: index > 0
                            anchors.verticalCenter: parent.verticalCenter
                            width: 5
                            height: 5
                            radius: 2.5
                            color: Style.dimText
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData
                            font.family: Style.font
                            font.pixelSize: 28
                            color: "#d8f0f0f0"
                        }
                    }
                }
                Repeater {
                    model: dialog.badges
                    Rectangle {
                        required property var modelData
                        height: 40
                        width: badgeText.implicitWidth + 28
                        color: modelData.fill
                        Text {
                            id: badgeText
                            anchors.centerIn: parent
                            text: modelData.text
                            font.family: Style.boldFont
                            font.bold: true
                            font.pixelSize: 22
                            font.capitalization: Font.AllUppercase
                            font.letterSpacing: 1
                            color: Style.text
                        }
                    }
                }
            }

            Text {
                id: lifecycleText
                width: parent.width
                visible: text !== ""
                text: dialog.marked ? dialog.label("ListItem.AddonLifecycleDesc") : ""
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                elide: Text.ElideRight
                font.family: Style.font
                font.italic: true
                font.pixelSize: 27
                color: "#d8f0f0f0"
            }

            Text {
                id: summaryText
                width: parent.width
                visible: text !== ""
                text: dialog.summary
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                elide: Text.ElideRight
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 30
                color: Style.text
            }

            // Up from the actions; select shows all of it, and what is new.
            Item {
                width: parent.width
                height: about.height
                visible: about.text !== ""

                Rectangle {
                    x: -14
                    y: -10
                    width: parent.width + 28
                    height: parent.height + 20
                    color: "transparent"
                    border.width: 3
                    border.color: Style.accent
                    visible: dialog.section === "about"
                }
                Text {
                    id: about
                    width: parent.width
                    text: dialog.description
                    wrapMode: Text.WordWrap
                    maximumLineCount: dialog.aboutLines
                    elide: Text.ElideRight
                    font.family: Style.font
                    font.pixelSize: 28
                    lineHeight: 1.12
                    color: Style.text
                }
            }
        }

        // The description whole and what is new in this version, in the
        // text column's place.
        Item {
            x: dialog.textX
            y: dialog.box.y
            width: dialog.textRight - dialog.textX
            height: dialog.actionsY - 40 - y
            opacity: dialog.panel === "about" ? dialog.appear : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Style.quick } }

            Text {
                id: panelTitle
                width: parent.width
                text: dialog.name
                elide: Text.ElideRight
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 40
                color: Style.text
            }
            Flickable {
                id: fullAbout
                y: panelTitle.height + 20
                width: parent.width
                height: parent.height - y
                clip: true
                contentHeight: fullColumn.height
                interactive: false
                Behavior on contentY { NumberAnimation { duration: Style.quick; easing.type: Easing.OutCubic } }

                Column {
                    id: fullColumn
                    width: parent.width
                    spacing: 16
                    Text {
                        width: parent.width
                        visible: dialog.panel === "about"
                        text: dialog.description
                        wrapMode: Text.WordWrap
                        font.family: Style.font
                        font.pixelSize: 28
                        lineHeight: 1.12
                        color: Style.text
                    }
                    Text {
                        width: parent.width
                        topPadding: 16
                        visible: dialog.panel === "about" && dialog.news !== ""
                        text: [Kodi.localize(31141), dialog.version].filter(s => s).join(" ")
                        font.family: Style.boldFont
                        font.bold: true
                        font.pixelSize: 30
                        color: Style.text
                    }
                    Text {
                        width: parent.width
                        visible: dialog.panel === "about" && dialog.news !== ""
                        text: dialog.news
                        wrapMode: Text.WordWrap
                        font.family: Style.font
                        font.pixelSize: 27
                        lineHeight: 1.12
                        color: "#d8f0f0f0"
                    }
                }
            }
        }

        // The screenshots; select shows them as a slideshow.
        ListView {
            id: shotList

            x: dialog.textX
            y: dialog.shotsY
            width: dialog.textRight - dialog.textX
            height: 180
            visible: count > 0
            clip: true
            orientation: ListView.Horizontal
            spacing: 16
            interactive: false
            highlightFollowsCurrentItem: false
            opacity: dialog.appear * (dialog.panel === "" ? 1 : 0)
            model: shots
            onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)

            delegate: Item {
                id: shot
                required property var art
                required property int index
                width: 320
                height: 180

                Rectangle {
                    anchors.fill: parent
                    color: "#26ffffff"
                }
                Image {
                    anchors.fill: parent
                    fillMode: Image.PreserveAspectCrop
                    sourceSize: Qt.size(width, height)
                    source: shot.art && shot.art.thumb ? Kodi.image(shot.art.thumb) : ""
                }
                Rectangle {
                    anchors.fill: parent
                    color: "transparent"
                    border.width: 4
                    border.color: Style.accent
                    visible: dialog.section === "shots" && shot.index === shotList.currentIndex
                }
            }
        }

        // What can be done with it: Kodi's buttons.
        ListView {
            id: actions

            x: 96
            y: dialog.actionsY
            width: dialog.width - 192
            height: 76
            clip: true
            orientation: ListView.Horizontal
            spacing: 12
            interactive: false
            highlightFollowsCurrentItem: false
            opacity: dialog.appear
            transform: Translate { y: 30 * (1 - dialog.appear) }
            model: dialog.actionList
            onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
            onCountChanged: if (currentIndex >= count) currentIndex = Math.max(0, count - 1)

            delegate: Rectangle {
                id: button
                required property var modelData
                required property int index
                readonly property bool lit: dialog.section === "actions" && index === actions.currentIndex

                width: buttonRow.implicitWidth + 52
                height: 76
                color: lit ? Style.accent : "#cc101a1e"

                Row {
                    id: buttonRow
                    anchors.centerIn: parent
                    spacing: 14
                    Image {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 34
                        height: 34
                        visible: button.modelData.icon !== ""
                        fillMode: Image.PreserveAspectFit
                        sourceSize: Qt.size(34, 34)
                        source: visible ? Kodi.image(button.modelData.icon) : ""
                    }
                    // a toggle's state
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 28
                        height: 28
                        visible: button.modelData.toggle === true
                        color: button.modelData.on ? Style.text : "transparent"
                        border.width: 3
                        border.color: Style.text
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: button.modelData.label
                        font.family: Style.font
                        font.pixelSize: 27
                        color: Style.text
                    }
                }
            }
        }

        Text {
            x: 96
            y: dialog.actionsY + 76 + 36
            width: dialog.width - 192
            visible: text !== ""
            opacity: dialog.appear
            text: dialog.disclaimer
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            elide: Text.ElideRight
            font.family: Style.font
            font.italic: true
            font.pixelSize: 24
            color: Style.dimText
        }
    }

    // As many lines of the description as there is room for above the
    // screenshots or the actions.
    FontMetrics {
        id: aboutMetrics
        font: about.font
    }
    readonly property int aboutLines: {
        const parts = [typeText, title, factsRow, lifecycleText, summaryText].filter(p => p.visible)
        const used = parts.reduce((sum, p) => sum + p.height, 0) + parts.length * textColumn.spacing
        const room = textBottom - textColumn.y - used
        return Math.max(2, Math.min(12, Math.floor(room / (aboutMetrics.height * about.lineHeight))))
    }

    readonly property var facts: [version, label("ListItem.AddonCreator")].filter(s => s)

    // What the add-on is to Kodi: { text, fill }.
    readonly property var badges: {
        const status = label("ListItem.Property(Addon.Status)")
        if (!status)
            return []
        let fill = "#33ffffff"
        if (status === Kodi.localize(24023))
            fill = "#22ffffff"
        else if (status === Kodi.localize(24068))
            fill = Style.accent
        else if (status === Kodi.localize(24098))
            fill = "#d0443a"
        else if (status === Kodi.localize(24170))
            fill = "#b87a1c"
        const out = [{ text: status, fill: fill }]
        const update = label("ListItem.Property(Addon.ValidUpdateVersion)")
        if (update)
            out.push({ text: Kodi.localize(19114) + " " + update, fill: "#33ffffff" })
        return out
    }

    readonly property var details: {
        const out = []
        const add = (id, value) => { if (value) out.push({ label: Kodi.localize(id), value: value }) }
        add(31150, label("ListItem.AddonOrigin"))
        add(22031, label("ListItem.AddonSize"))
        const binary = label("ListItem.Property(Addon.IsBinary)")
        add(467, binary !== "" && binary !== "false" ? Kodi.localize(31135) : "")
        return out
    }

    // Kodi's buttons, in Estuary's order, while Kodi shows and enables them.
    ControlState { id: launch; controlId: 12 }
    ControlState { id: configure; controlId: 9 }
    ControlState { id: autoUpdate; controlId: 13 }
    ControlState { id: dependencies; controlId: 10 }
    ControlState { id: enable; controlId: 7 }
    ControlState { id: update; controlId: 8 }
    ControlState { id: versions; controlId: 14 }
    ControlState { id: install; controlId: 6 }

    readonly property var actionList: {
        const out = []
        const add = (control, fallback, icon, extra) => {
            if (control.exists && control.visible && control.enabled)
                out.push(Object.assign({
                    control: control,
                    label: control.label || Kodi.localize(fallback),
                    icon: icon,
                    run: () => shown.click(control.controlId)
                }, extra || {}))
        }
        add(launch, 518, "icons/infodialogs/launch.png")
        add(configure, 24020, "icons/infodialogs/configure.png")
        // a radio button: selecting it in Kodi turns it over before the click
        add(autoUpdate, 21340, "", { toggle: true, on: autoUpdate.selected, run: () => autoUpdate.act("select") })
        add(dependencies, 39024, "icons/infodialogs/info.png")
        add(enable, 24022, enable.label.startsWith(Kodi.localize(24022)) ? "icons/infodialogs/enabled.png"
                                                                          : "icons/infodialogs/disable.png")
        add(update, 24138, "icons/infodialogs/install.png")
        add(versions, 24069, "icons/infodialogs/update.png")
        add(install, 24038, install.label === Kodi.localize(24037) ? "icons/infodialogs/uninstall.png"
                                                                   : "icons/infodialogs/install.png")
        return out
    }
    // Kodi focuses a button when it changes them (Configure once installed).
    readonly property int kodiFocus: actionList.findIndex(a => a.control.focused)
    onKodiFocusChanged: if (started && kodiFocus >= 0) actions.currentIndex = kodiFocus

    function step(by) {
        if (section === "shots")
            shotList.currentIndex = Math.max(0, Math.min(shotList.count - 1, shotList.currentIndex + by))
        else if (section === "actions") {
            actions.currentIndex = Math.max(0, Math.min(actions.count - 1, actions.currentIndex + by))
            // Kodi's focus follows the lit button
            if (actions.currentIndex < actionList.length)
                actionList[actions.currentIndex].control.act("noop")
        }
    }
    // up and down through the description, the screenshots and the actions
    function move(by) {
        const order = ["about", "shots", "actions"].filter(s => s === "about" ? about.text !== "" && about.visible
                                                              : s === "shots" ? shotList.count > 0
                                                              : actions.count > 0)
        const at = order.indexOf(section)
        const to = Math.max(0, Math.min(order.length - 1, at + by))
        if (at >= 0)
            section = order[to]
    }

    Keys.onPressed: event => {
        if (!started || leaving.running) {
            event.accepted = event.key !== Qt.Key_Back
            return
        }
        if (panel !== "") {
            // Back and select close the panel; up and down scroll it
            switch (event.key) {
            case Qt.Key_Back:
            case Qt.Key_Return:
            case Qt.Key_Enter:
                panel = ""
                event.accepted = true
                return
            case Qt.Key_Up:
            case Qt.Key_Down: {
                const max = Math.max(0, fullAbout.contentHeight - fullAbout.height)
                fullAbout.contentY = Math.max(0, Math.min(max, fullAbout.contentY + (event.key === Qt.Key_Down ? 140 : -140)))
                event.accepted = true
                return
            }
            default:
                event.accepted = [Qt.Key_Left, Qt.Key_Right].includes(event.key)
                return
            }
        }
        switch (event.key) {
        case Qt.Key_Left:
        case Qt.Key_Right:
            event.accepted = true
            step(event.key === Qt.Key_Left ? -1 : 1)
            break
        case Qt.Key_Up:
        case Qt.Key_Down:
            event.accepted = true
            move(event.key === Qt.Key_Up ? -1 : 1)
            break
        case Qt.Key_Return:
        case Qt.Key_Enter:
            event.accepted = true
            if (section === "about") {
                fullAbout.contentY = 0
                panel = "about"
            } else if (section === "shots") {
                shots.act(shotList.currentIndex, "select")
            } else if (actions.currentIndex >= 0 && actions.currentIndex < actionList.length) {
                actionList[actions.currentIndex].run()
            }
            break
        default:
            // Back, info and the rest are the dialog's
            event.accepted = false
        }
    }
}

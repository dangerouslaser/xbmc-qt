/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// System information. CGUIWindowSystemInfo shows the section of the button
// it has focused (group list 9000: summary, storage, network, video,
// hardware, PVR, privacy policy, donate): its title in label 40 (Estuary has
// none: the button's name then), its lines in labels 2 to 13, the privacy
// policy in text box 30, the donate page in group 102, and the memory, CPU
// and version bar (group 104) for the others. Kodi keeps the focus, as in
// the settings sections; the policy scrolls here.
FocusScope {
    id: win

    property bool open

    width: 1920
    height: 1080
    focus: true

    GroupState {
        id: sectionGroup
        controlId: 9000
    }
    ControlState { id: title; controlId: 40 }
    ControlState { id: policy; controlId: 30 }
    ControlState { id: donate; controlId: 102 }
    ControlState { id: systemBar; controlId: 104 }
    ControlState { id: version; controlId: 52 }
    ControlState { id: buildDate; controlId: 53 }

    // the section button Kodi has focused
    property var section: null
    readonly property int sectionId: section ? section.controlId : 95
    // "sections", or "policy" while its text scrolls
    property string zone: "sections"
    onSectionIdChanged: {
        zone = "sections"
        policyView.contentY = policyView.originY
    }

    readonly property var paragraphs: {
        const text = policy.label.replace(/\[CR\]/gi, "\n").replace(/\r\n?/g, "\n")
        return Style.styledText(text).split("\n")
    }

    Keys.onPressed: event => {
        if (!open) {
            event.accepted = event.key !== Qt.Key_Back
            return
        }
        event.accepted = true
        if (zone === "policy") {
            switch (event.key) {
            case Qt.Key_Up:
            case Qt.Key_Down:
                policyView.scrollTo(policyView.contentY + (event.key === Qt.Key_Down ? 3 : -3) * policyView.line)
                break
            case Qt.Key_PageUp:
            case Qt.Key_PageDown:
                policyView.scrollTo(policyView.contentY + (event.key === Qt.Key_PageDown ? 1 : -1)
                                    * (policyView.height - policyView.line))
                break
            case Qt.Key_Left:
                zone = "sections"
                break
            case Qt.Key_Right:
                break
            default:
                event.accepted = false
            }
            return
        }
        switch (event.key) {
        case Qt.Key_Up: if (section) section.act("up"); break
        case Qt.Key_Down: if (section) section.act("down"); break
        case Qt.Key_Right:
        case Qt.Key_Return:
        case Qt.Key_Enter:
            if (sectionId === 100 && policyView.end > policyView.originY)
                zone = "policy"
            break
        case Qt.Key_Left: break
        default: event.accepted = false
        }
    }

    TvBackdrop {
        anchors.fill: parent
    }

    Row {
        x: 80
        y: 22
        spacing: 16
        Text {
            text: Kodi.localize(5)
            font.family: Style.font
            font.pixelSize: 40
            color: Style.dimText
        }
        Text {
            text: "/"
            font.family: Style.font
            font.pixelSize: 40
            color: Style.dimText
        }
        Text {
            text: Kodi.localize(130)
            font.family: Style.font
            font.pixelSize: 40
            color: Style.text
        }
    }
    Text {
        anchors.right: parent.right
        anchors.rightMargin: 80
        y: 6
        text: visible ? Style.clockOf(Kodi.clock.now.getTime()) : ""
        font.family: Style.thinFont
        font.pixelSize: 64
        color: Style.text
    }

    // the sections
    Column {
        id: sections
        x: 80
        y: 132
        width: 440

        Repeater {
            model: sectionGroup.children

            delegate: Rectangle {
                id: entry

                required property var modelData
                readonly property bool current: control.focused
                readonly property bool lit: current && win.zone === "sections"

                ControlState {
                    id: control
                    controlId: entry.modelData.id
                    onFocusedChanged: if (focused) win.section = control
                }
                Component.onCompleted: if (control.focused) win.section = control

                visible: control.exists && control.visible
                width: sections.width
                height: visible ? 76 : 0
                color: lit ? Style.accent : current ? "#1fffffff" : "transparent"
                opacity: control.enabled ? 1 : 0.4

                Rectangle {
                    visible: entry.current && !entry.lit
                    width: 6
                    height: parent.height
                    color: Style.accent
                }
                Text {
                    x: 32
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 56
                    text: control.label
                    elide: Text.ElideRight
                    font.family: Style.font
                    font.pixelSize: 30
                    color: entry.current ? Style.text : Style.dimText
                }
            }
        }
    }

    Rectangle {
        id: panel
        x: 560
        y: 132
        width: 1920 - 80 - x
        height: (systemBar.visible ? bar.y - 24 : 1080 - 72) - y
        color: Style.card

        Text {
            id: sectionTitle
            x: 28
            y: 24
            width: parent.width - 56
            text: (title.label || (win.section ? win.section.label : "")).toUpperCase()
            elide: Text.ElideRight
            font.family: Style.boldFont
            font.pixelSize: 22
            font.letterSpacing: 1.5
            color: Style.dimText
        }

        // the section's lines; storage is df's table, kept in columns
        Column {
            x: 28
            y: sectionTitle.y + sectionTitle.height + 18
            width: parent.width - 56
            visible: !policy.visible && !donate.visible

            Repeater {
                model: 12

                delegate: Text {
                    required property int index

                    ControlState { id: line; controlId: index + 2 }

                    width: parent.width
                    height: 50
                    verticalAlignment: Text.AlignVCenter
                    text: line.label
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                    font.family: win.sectionId === 94 ? Style.monoFont : Style.font
                    font.pixelSize: win.sectionId === 94 ? 24 : 28
                    color: Style.text
                }
            }
        }

        // the privacy policy
        ListView {
            id: policyView

            readonly property real line: 38
            readonly property real end: originY + Math.max(0, contentHeight - height)

            function scrollTo(y) {
                contentY = Math.max(originY, Math.min(end, y))
            }

            x: 28
            y: sectionTitle.y + sectionTitle.height + 18
            width: parent.width - 56 - 20
            height: parent.height - y - 24
            visible: policy.visible
            clip: true
            interactive: false
            cacheBuffer: height
            model: visible ? win.paragraphs : []
            Behavior on contentY {
                NumberAnimation { duration: Style.quick; easing.type: Easing.OutCubic }
            }

            delegate: Text {
                required property string modelData

                width: policyView.width
                text: modelData === "" ? " " : modelData
                textFormat: Text.StyledText
                wrapMode: Text.WordWrap
                font.family: Style.font
                font.pixelSize: 28
                lineHeight: 1.12
                color: Style.text
            }
        }
        Rectangle {
            x: parent.width - 28
            y: policyView.y
            width: 6
            height: policyView.height
            visible: policyView.visible && policyView.end > policyView.originY
            color: "#1fffffff"

            Rectangle {
                width: parent.width
                height: Math.max(40, parent.height * policyView.height / Math.max(policyView.height, policyView.contentHeight))
                y: (parent.height - height) * (policyView.contentY - policyView.originY)
                   / Math.max(1, policyView.end - policyView.originY)
                color: win.zone === "policy" ? Style.accent : Style.dimText
            }
        }

        // donate
        Column {
            x: 28
            y: sectionTitle.y + sectionTitle.height + 18
            width: parent.width - 56
            spacing: 24
            visible: donate.visible

            Text {
                width: parent.width
                text: Kodi.localize(12397)
                wrapMode: Text.WordWrap
                font.family: Style.font
                font.pixelSize: 28
                color: Style.text
            }
            Image {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 480
                height: 480
                sourceSize: Qt.size(480, 480)
                fillMode: Image.PreserveAspectFit
                source: donate.visible ? Kodi.image("special://xbmc/media/qr/kodilove/qr-logo.png") : ""
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: Kodi.localize(12398)
                font.family: Style.font
                font.pixelSize: 28
                color: Style.text
            }
        }
    }

    // memory, CPU and version
    Item {
        id: bar
        x: panel.x
        y: 1080 - 72 - height
        width: panel.width
        height: 150
        visible: systemBar.visible

        InfoLabel { id: memoryUsed; text: "$INFO[system.memory(used)]"; interval: 1000 }
        InfoLabel { id: memoryTotal; text: "$INFO[system.memory(total)]"; interval: 1000 }
        InfoLabel { id: memoryPercent; text: "$INFO[system.memory(used.percent)]"; interval: 1000 }
        InfoLabel { id: cpuUsage; text: "$INFO[System.CPUUsage]"; interval: 1000 }
        InfoBool { id: cpuShown; expression: "System.SupportsCPUUsage" }
        InfoLabel { id: build; text: "$INFO[System.BuildVersionShort]$INFO[System.BuildVersionCode, (,)]"; interval: 0 }
        InfoLabel { id: git; text: "$INFO[System.BuildVersionGit]"; interval: 0 }

        component Meter: Column {
            id: meter

            property string label
            property real fraction

            width: (bar.width - 40) / 2
            spacing: 12

            Text {
                width: parent.width
                text: meter.label
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 24
                color: Style.dimText
            }
            Rectangle {
                width: parent.width
                height: 8
                color: "#1fffffff"

                Rectangle {
                    width: parent.width * Math.min(1, Math.max(0, meter.fraction))
                    height: parent.height
                    color: Style.accent
                }
            }
        }

        Row {
            width: parent.width
            spacing: 40

            Meter {
                label: Kodi.localize(31030) + ": " + memoryUsed.value + " / " + memoryTotal.value
                       + " - " + memoryPercent.value
                fraction: parseFloat(memoryPercent.value) / 100
            }
            Meter {
                // Kodi gives each core's share on Linux ("#0: 4.2% #1:  12%"), else the whole
                readonly property var shares: (cpuUsage.value.match(/[0-9.]+(?=%)/g) || []).map(Number)
                readonly property real average: shares.length > 0 ? shares.reduce((a, b) => a + b, 0) / shares.length : 0

                visible: cpuShown.value
                label: Kodi.localize(13271) + " " + Math.round(average) + "%"
                fraction: average / 100
            }
        }

        Text {
            y: 84
            width: parent.width
            text: [Kodi.localize(144) + " " + build.value, git.value !== "" ? "Git: " + git.value : "",
                   buildDate.label !== "" ? Kodi.localize(174) + " " + buildDate.label : ""]
                  .filter(t => t !== "").join("    ")
            elide: Text.ElideRight
            font.family: Style.font
            font.pixelSize: 24
            color: Style.dimText
        }
    }
}

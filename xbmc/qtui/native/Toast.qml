/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// A card at the right edge for what Kodi tells in passing: an icon, a
// caption and up to two lines of message; for a task also how far it is,
// as a percent beside the caption and a line along its foot.
Item {
    id: card

    // As Kodi.image() takes it; empty for none.
    property string icon
    property string caption
    property string message
    // 0..1, below 0 for none.
    property real progress: -1
    // The text's opacity, for a window that swaps what it shows in place.
    property real textOpacity: 1

    width: 640
    height: 160

    // Kodi's label markup taken out: [CR] a space, the others dropped.
    function plain(label) {
        return label.replace(/\[CR\]/g, " ")
                    .replace(/\[\/?(B|I|LIGHT|UPPERCASE|LOWERCASE|CAPITALIZE|TABS)\]|\[COLOR [^\]]*\]|\[\/COLOR\]/g, "")
    }

    readonly property bool hasProgress: progress >= 0

    Rectangle {
        anchors.fill: parent
        color: Style.dialog
    }
    Rectangle {
        width: 4
        height: parent.height
        color: Style.accent
    }

    Image {
        id: picture
        x: 36
        anchors.verticalCenter: parent.verticalCenter
        width: 88
        height: 88
        visible: !!card.icon
        source: visible ? Kodi.image(card.icon) : ""
        sourceSize: Qt.size(88, 88)
        fillMode: Image.PreserveAspectFit
        asynchronous: true
    }

    Column {
        id: lines
        x: card.icon ? 156 : 40
        width: card.width - x - 36
        anchors.verticalCenter: parent.verticalCenter
        spacing: 6
        opacity: card.textOpacity

        Item {
            width: parent.width
            height: title.height

            Text {
                id: title
                width: parent.width - (card.hasProgress ? percent.width + 20 : 0)
                text: card.plain(card.caption)
                font.family: Style.boldFont
                font.pixelSize: 30
                color: Style.text
                elide: Text.ElideRight
            }
            Text {
                id: percent
                anchors.right: parent.right
                anchors.baseline: title.baseline
                visible: card.hasProgress
                text: Math.round(Math.max(0, Math.min(1, card.progress)) * 100) + "%"
                font.family: Style.boldFont
                font.pixelSize: 26
                color: Style.accent
            }
        }
        Text {
            width: parent.width
            visible: text !== ""
            text: card.plain(card.message)
            font.family: Style.font
            font.pixelSize: 26
            lineHeight: 1.1
            color: Style.dimText
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
        }
    }

    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 4
        visible: card.hasProgress
        color: "#33ffffff"

        Rectangle {
            height: parent.height
            width: parent.width * Math.max(0, Math.min(1, card.progress))
            color: Style.accent
            Behavior on width {
                NumberAnimation { duration: Style.move; easing.type: Easing.OutCubic }
            }
        }
    }
}

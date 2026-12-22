/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// An image as a card, with Style's corners and shadow, drawn by one shader.
// Until the image has loaded, and without one, the card shows its fill
// colour; without one, also the fallback icon and title, if given.
Item {
    id: root

    property string source
    property color fill: "#26ffffff"
    property real radius: Style.radius
    property real shadow: Style.shadow + (Style.focusShadow - Style.shadow) * lit
    // Focus, 0..1.
    property real lit: 0
    // Resume position, 0..1; < 0 for none.
    property real progress: -1
    // Vertical alignment of the cropped image: 0 top, 0.5 centre.
    property real alignY: 0.5
    // Shown on the card when there is no image: what kind of item it is, and
    // its title.
    property string fallbackIcon
    property string fallbackTitle
    // The part of the card whose tone is measured, in its coordinates 0..1.
    property rect toneRegion: Qt.rect(0, 0, 1, 1)
    // The image fades in once it has loaded.
    property bool fadeIn: true
    // Whether the image may be loaded: without, the card shows its fill
    // alone, image and fallback gone in the one change.
    property bool admitted: true

    readonly property alias image: image
    readonly property bool loaded: image.status === Image.Ready
    // What the image looks like in toneRegion, once it has loaded
    // (Kodi.imageTone): { color, luminance, peak }; null before.
    readonly property var tone: loaded ? Kodi.imageTone(source, Qt.rect(crop.x + toneRegion.x * crop.width,
                                                                        crop.y + toneRegion.y * crop.height,
                                                                        toneRegion.width * crop.width,
                                                                        toneRegion.height * crop.height))
                                       : null
    // The image's texture coordinates that fill the card.
    readonly property rect crop: {
        const w = image.implicitWidth, h = image.implicitHeight
        if (w <= 0 || h <= 0 || width <= 0 || height <= 0)
            return Qt.rect(0, 0, 1, 1)
        const card = width / height, art = w / h
        if (art > card)
            return Qt.rect((1 - card / art) / 2, 0, card / art, 1)
        const visible = art / card
        return Qt.rect(0, (1 - visible) * alignY, 1, visible)
    }

    Image {
        id: image
        visible: false
        // Asked for once the card has its size: each size asked for is a
        // decode and an upload of its own.
        source: root.admitted && root.width > 0 && root.height > 0 ? Kodi.image(root.source) : ""
        sourceSize: Qt.size(root.width, root.height)
        // The focused card's glow reads the smallest mipmaps.
        mipmap: true
    }

    ShaderEffect {
        // How far the shadow reaches past the card (artwork.frag: at most 8
        // to the sides, lowered by 3), and no further: every pixel of the
        // item is shaded.
        readonly property real side: root.shadow > 0 ? 8 : 0
        readonly property real above: root.shadow > 0 ? 5 : 0
        readonly property real below: root.shadow > 0 ? 11 : 0

        x: -side
        y: -above
        width: root.width + 2 * side
        height: root.height + above + below

        property size size: Qt.size(width, height)
        property rect box: Qt.rect(side, above, root.width, root.height)
        property rect crop: root.crop
        property real radius: root.radius
        property real shadow: root.shadow
        property real ready: root.loaded ? 1 : 0
        property real progress: root.progress
        property real lit: root.lit
        property color accent: Style.accent
        property color fill: root.fill
        property var source: image

        // nothing to fade in where it is not seen, and no pages drawn for it
        Behavior on ready { enabled: root.fadeIn && root.visible; NumberAnimation { duration: Style.move } }

        fragmentShader: "shaders/artwork.frag.qsb"
    }

    Loader {
        anchors.centerIn: parent
        width: parent.width - 32
        active: root.admitted && (root.source === "" || image.status === Image.Error)
                && (root.fallbackIcon !== "" || root.fallbackTitle !== "")

        sourceComponent: Column {
            spacing: 14

            Image {
                anchors.horizontalCenter: parent.horizontalCenter
                readonly property real size: Math.round(Math.min(root.width, root.height) * 0.34)
                width: size
                height: size
                visible: root.fallbackIcon !== ""
                sourceSize: Qt.size(size, size)
                fillMode: Image.PreserveAspectFit
                source: visible ? Kodi.image(root.fallbackIcon) : ""
                opacity: 0.55
            }
            Text {
                width: parent.width
                visible: root.fallbackTitle !== ""
                text: root.fallbackTitle
                font.family: Style.font
                font.pixelSize: 25
                lineHeight: 0.95
                wrapMode: Text.WordWrap
                maximumLineCount: 3
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignHCenter
                color: Style.text
            }
        }
    }
}

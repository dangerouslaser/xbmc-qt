/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The skin's background with the focused item's fanart crossfading over it,
// whole and sharp in the hero area at the top right (backdrop.frag). A new
// fanart eases in with a short settle from a slight zoom; nothing moves once
// it has settled. Around a fanart the background takes that fanart's
// colour. Under the text drawn over it, a scrim in the fanart's own
// darkest hue is as strong as that fanart needs for the text to read. glass
// is a small copy of the result for frosted panels, redrawn only when the
// backdrop changes. While a video plays, it is that video, the whole item,
// under a flat dim: no background or fanart, and nothing to frost.
Item {
    id: root

    readonly property bool video: Kodi.player.hasVideo
    // Back at once, with the fanart wanted by then.
    onVideoChanged: {
        if (video)
            return
        settle.stop()
        show(fanart)
        a.finish()
        b.finish()
    }

    // The fanart to show, as LoadImage() takes it; empty for none.
    property string fanart
    // Changes are shown at once, with no settle, crossfade or easing.
    property bool instant: false
    onInstantChanged: {
        if (!instant)
            return
        settle.stop()
        a.finish()
        b.finish()
        if ((front === 0 ? a : b).url !== fanart)
            show(fanart)
    }
    // The height of the hero area, of the item's.
    readonly property real heroHeight: 0.74
    // Where text is drawn over the backdrop, in its coordinates 0..1: the
    // hero's, the clock's at the top right and the rows' headers. Text
    // there has at least the contrast of #d8f0f0f0.
    property rect textArea: Qt.rect(0, 0, 0, 0)
    property rect clockArea: Qt.rect(0, 0, 0, 0)
    property rect headerArea: Qt.rect(0, 0, 0, 0)

    // The encoded luminance a scrim brings the backdrop under text down to,
    // and that of its tint, at most.
    readonly property real scrimTarget: 0.31
    readonly property real scrimTint: 0.1
    // Of the skin's background as the shader dims it, at most.
    readonly property real baseLevel: 0.15

    function encoded(l) {
        return l <= 0.0031308 ? l * 12.92 : 1.055 * Math.pow(l, 1 / 2.4) - 0.055
    }

    // How much of a fanart in area shows at local, its coordinates 0..1
    // (backdrop.frag).
    function shownAt(x, y) {
        const t = Math.max(0, Math.min(1, x / 0.55))
        const left = t * t * (3 - 2 * t)
        const u = Math.max(0, Math.min(1, (y - 0.42) / 0.58))
        const bottom = 1 - u * u * (3 - 2 * u)
        return left * left * (3 - 2 * left) * bottom * bottom
    }

    // The scrim a slot's fanart needs over region (the item's coordinates):
    // from the brightest of the strips across it, each as bright as its
    // image's bright parts where the fanart shows most.
    function scrimFor(slot, region) {
        if (region.width <= 0 || region.height <= 0)
            return 0
        const area = slot.area
        const strips = 8
        let brightest = baseLevel
        for (let i = 0; i < strips; ++i) {
            const x0 = (region.x + region.width * i / strips - area.x) / area.width
            const x1 = (region.x + region.width * (i + 1) / strips - area.x) / area.width
            const y0 = Math.max(0, (region.y - area.y) / area.height)
            const y1 = Math.min(1, (region.y + region.height - area.y) / area.height)
            if (x1 <= 0 || x0 >= 1 || y0 >= y1)
                continue
            // A little wider: the settling zoom moves the image.
            const left = Math.max(0, x0 - 0.03), right = Math.min(1, x1 + 0.03)
            const tone = Kodi.imageTone(slot.url, Qt.rect(left, y0, right - left, y1 - y0))
            const peak = tone ? encoded(tone.peak) : 1
            const shown = shownAt(Math.min(1, x1), y0)
            brightest = Math.max(brightest, shown * peak + (1 - shown) * baseLevel)
        }
        return brightest <= scrimTarget ? 0
                                        : (brightest - scrimTarget) / (brightest - scrimTint)
    }

    // How colourful the background around a fanart gets, at most.
    readonly property real washSaturation: 0.62

    // The colour of an image at full brightness, for the background around
    // it: that of the hue most of its colourful parts have. White for an
    // image without colour.
    function washFor(url) {
        const cells = 8, hues = 12
        const sums = []
        for (let i = 0; i < hues; ++i)
            sums.push({ r: 0, g: 0, b: 0, weight: 0 })
        let all = 0
        for (let i = 0; i < cells * cells; ++i) {
            const tone = Kodi.imageTone(url, Qt.rect((i % cells) / cells, Math.floor(i / cells) / cells,
                                                     1 / cells, 1 / cells))
            if (!tone)
                return "white"
            const c = tone.color
            all += c.hsvValue
            if (c.hsvHue < 0)
                continue
            const weight = c.hsvSaturation * c.hsvValue
            const sum = sums[Math.min(hues - 1, Math.floor(c.hsvHue * hues))]
            sum.r += c.r * weight
            sum.g += c.g * weight
            sum.b += c.b * weight
            sum.weight += weight
        }
        // With its neighbours: a hue on the border of two counts once.
        let best = 0, most = 0
        for (let i = 0; i < hues; ++i) {
            const weight = sums[(i + hues - 1) % hues].weight / 2 + sums[i].weight + sums[(i + 1) % hues].weight / 2
            if (weight > most) {
                most = weight
                best = i
            }
        }
        const sum = sums[best]
        if (sum.weight <= 0 || all <= 0)
            return "white"
        const mean = Qt.rgba(sum.r / sum.weight, sum.g / sum.weight, sum.b / sum.weight, 1)
        // As colourful as the image is of that hue: none for a grey image
        // with one coloured corner.
        const share = Math.min(1, most / all * 4)
        return Qt.hsva(mean.hsvHue, Math.min(washSaturation, mean.hsvSaturation * 1.5) * share, 1, 1)
    }

    readonly property alias glass: glass

    // How long a new fanart takes to come in and settle from its zoom.
    readonly property int arrival: 350

    // Which slot shows the latest fanart: 0 is a, 1 is b.
    property int front: 0
    property string pending

    onFanartChanged: {
        if (video)
            return
        // With none on screen, as when a window is shown, there is no
        // moving focus to wait for; hidden, nothing to show.
        const current = front === 0 ? a : b
        if (!visible || instant || fanart && !(current.url && current.weight > 0)) {
            settle.stop()
            show(fanart)
        } else {
            settle.restart()
        }
    }

    Delay {
        id: settle
        // Lets focus rest before loading anything for it: longer than a held
        // key's repeat.
        interval: 250
        onTriggered: root.show(root.fanart)
    }

    function show(url) {
        const current = front === 0 ? a : b
        if (current.url === url && current.weight > 0)
            return
        const next = front === 0 ? b : a
        front = 1 - front
        const ready = next.url === url && next.status === Image.Ready
        next.url = url
        // Otherwise the slot reveals itself once its image is ready.
        if (!url || ready)
            next.reveal()
    }

    component Slot: Image {
        id: slot

        property string url
        property real weight: 0
        property real zoom: 1
        // Where the image is, in the item's coordinates 0..1: as high as the
        // hero area, against the right edge.
        readonly property rect area: {
            const w = implicitWidth, h = implicitHeight
            if (w <= 0 || h <= 0)
                return Qt.rect(1, 0, 0, root.heroHeight)
            const width = root.heroHeight * (w / h) / (root.width / root.height)
            if (width <= 1)
                return Qt.rect(1 - width, 0, width, root.heroHeight)
            return Qt.rect(0, 0, 1, (root.width / root.height) / (w / h))
        }

        function reveal() {
            const other = slot === a ? b : a
            fade.stop()
            fade.other = other
            fade.start()
            if (!root.visible || root.instant)
                fade.complete()
        }

        function finish() {
            if (fade.running)
                fade.complete()
        }

        // The scrims this fanart needs under the hero's text, the clock and
        // the rows' headers, and their tint: its own hue, dark.
        property real textScrim: status === Image.Ready && url ? root.scrimFor(slot, root.textArea) : 0
        property real clockScrim: status === Image.Ready && url ? root.scrimFor(slot, root.clockArea) : 0
        property real headerScrim: status === Image.Ready && url ? root.scrimFor(slot, root.headerArea) : 0
        Behavior on textScrim {
            enabled: !root.instant
            NumberAnimation { duration: Style.move; easing.type: Easing.OutCubic }
        }
        readonly property color tint: {
            const tone = status === Image.Ready && url ? Kodi.imageTone(url, Qt.rect(0, 0, 1, 1)) : null
            if (!tone)
                return Style.background
            const c = tone.color, top = Math.max(c.r, c.g, c.b, 0.001)
            const k = root.scrimTint / top
            return Qt.rgba(c.r * k, c.g * k, c.b * k, 1)
        }
        readonly property color wash: status === Image.Ready && url ? root.washFor(url) : "white"

        visible: false
        source: url ? Kodi.image(url) : ""
        // Drawn at most at this size, no smaller: no mipmaps.
        sourceSize.height: root.height * root.heroHeight
        onStatusChanged: if (status === Image.Ready && url && (root.front === 0) === (slot === a)) reveal()

        ParallelAnimation {
            id: fade

            property Image other

            NumberAnimation {
                target: fade.other
                property: "weight"
                to: 0
                duration: root.arrival
                easing.type: Easing.InOutQuad
            }
            NumberAnimation {
                target: slot
                property: "weight"
                to: slot.url ? 1 : 0
                duration: root.arrival
                easing.type: Easing.InOutQuad
            }
            NumberAnimation {
                target: slot
                property: "zoom"
                from: 1.03
                to: 1
                duration: root.arrival
                easing.type: Easing.OutCubic
            }
        }
    }

    Slot { id: a }
    Slot { id: b }

    Image {
        id: base
        visible: false
        source: Kodi.image("special://skin/extras/backgrounds/primary.jpg")
        sourceSize.width: root.width / 2
        sourceSize.height: root.height / 2
    }

    VideoArea {
        anchors.fill: parent
        active: root.video
    }
    Rectangle {
        anchors.fill: parent
        visible: root.video
        color: Style.videoDim
    }

    ShaderEffect {
        id: scene
        anchors.fill: parent
        visible: !root.video
        // Opaque: nothing behind it needs reading unless it is fading.
        blending: root.opacity < 1

        property color tint: Qt.rgba(Style.background.r, Style.background.g, Style.background.b, 0.55)
        property color accent: Style.accent
        property rect areaA: a.area
        property rect areaB: b.area
        property rect textArea: root.textArea
        property rect clockArea: root.clockArea
        property rect headerArea: root.headerArea
        property vector3d scrimA: Qt.vector3d(a.textScrim, a.clockScrim, a.headerScrim)
        property vector3d scrimB: Qt.vector3d(b.textScrim, b.clockScrim, b.headerScrim)
        property color scrimTintA: a.tint
        property color scrimTintB: b.tint
        property color scrimTintNone: Style.background
        property color washA: a.wash
        property color washB: b.wash
        property real weightA: a.weight
        property real weightB: b.weight
        property real zoomA: a.zoom
        property real zoomB: b.zoom
        property var base: base
        property var fanartA: a
        property var fanartB: b

        Behavior on textArea {
            enabled: !root.instant
            PropertyAnimation { duration: Style.move; easing.type: Easing.OutCubic }
        }

        fragmentShader: "shaders/backdrop.frag.qsb"
    }

    ShaderEffectSource {
        id: glass
        sourceItem: scene
        textureSize: Qt.size(256, 144)
        smooth: true
        live: !root.video
        visible: false
    }
}

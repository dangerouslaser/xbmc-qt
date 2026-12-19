import QtQuick
import Kodi

// The skin's background with the focused item's fanart crossfading over it.
// A new fanart eases in with a slow settle from a slight zoom; nothing moves
// once it has settled. glass is a small copy of the result for frosted
// panels, redrawn only when the backdrop changes.
Item {
    id: root

    // The fanart to show, as LoadImage() takes it; empty for none.
    property string fanart
    // How much fanart shows through, 0..1.
    property real level: 0.5

    readonly property alias glass: glass

    // Which slot shows the latest fanart: 0 is a, 1 is b.
    property int front: 0
    property string pending

    onFanartChanged: settle.restart()

    Delay {
        id: settle
        // Lets focus rest before loading anything for it.
        interval: 350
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
        readonly property rect crop: {
            const w = implicitWidth, h = implicitHeight
            if (w <= 0 || h <= 0)
                return Qt.rect(0, 0, 1, 1)
            const screen = root.width / root.height, art = w / h
            if (art > screen)
                return Qt.rect((1 - screen / art) / 2, 0, screen / art, 1)
            return Qt.rect(0, (1 - art / screen) / 2, 1, art / screen)
        }

        function reveal() {
            const other = slot === a ? b : a
            fade.stop()
            fade.other = other
            fade.start()
        }

        visible: false
        mipmap: true
        source: url ? Kodi.image(url) : ""
        // The backdrop is dimmed and shaded: half the output's resolution is
        // indistinguishable from all of it.
        sourceSize.width: root.width / 2
        sourceSize.height: root.height / 2
        onStatusChanged: if (status === Image.Ready && url && (root.front === 0) === (slot === a)) reveal()

        ParallelAnimation {
            id: fade

            property Image other

            NumberAnimation {
                target: fade.other
                property: "weight"
                to: 0
                duration: 700
                easing.type: Easing.InOutQuad
            }
            NumberAnimation {
                target: slot
                property: "weight"
                to: slot.url ? 1 : 0
                duration: 700
                easing.type: Easing.InOutQuad
            }
            NumberAnimation {
                target: slot
                property: "zoom"
                from: 1.06
                to: 1
                duration: 2200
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

    ShaderEffect {
        id: scene
        anchors.fill: parent
        // Opaque: nothing behind it needs reading unless it is fading.
        blending: root.opacity < 1

        property size size: Qt.size(width, height)
        property color tint: Qt.rgba(Style.background.r, Style.background.g, Style.background.b, 0.55)
        property rect cropA: a.crop
        property rect cropB: b.crop
        property real weightA: a.weight
        property real weightB: b.weight
        property real zoomA: a.zoom
        property real zoomB: b.zoom
        property real level: root.level
        property real shade: 1
        property var base: base
        property var fanartA: a
        property var fanartB: b

        fragmentShader: "shaders/backdrop.frag.qsb"
    }

    ShaderEffectSource {
        id: glass
        sourceItem: scene
        textureSize: Qt.size(256, 144)
        smooth: true
        visible: false
    }
}

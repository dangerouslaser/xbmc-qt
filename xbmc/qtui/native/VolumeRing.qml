import QtQuick
import Kodi

// A volume shown for a moment at the top in the middle, where the skin
// shows it: a ring of the level on a small square card with the number in
// it, or a crossed speaker when muted. open brings it in and takes it away;
// busy holds Kodi's close until it has gone.
Item {
    id: ring

    property bool open
    property bool busy
    // 0..1
    property real level
    property string number
    property bool muted

    width: 1920
    height: 1080

    property real appear: 0
    onOpenChanged: {
        busy = true
        if (open) {
            leaving.stop()
            arrival.restart()
        } else {
            arrival.stop()
            leaving.restart()
        }
    }
    NumberAnimation {
        id: arrival
        target: ring
        property: "appear"
        to: 1
        duration: Style.quick
        easing.type: Easing.OutCubic
        onFinished: ring.busy = false
    }
    NumberAnimation {
        id: leaving
        target: ring
        property: "appear"
        to: 0
        duration: Style.move
        easing.type: Easing.InCubic
        onFinished: ring.busy = false
    }

    Rectangle {
        x: (ring.width - width) / 2
        y: 24 - 16 * (1 - ring.appear)
        width: 128
        height: 128
        visible: ring.appear > 0
        opacity: ring.appear
        color: Style.dialog

        ProgressRing {
            anchors.centerIn: parent
            size: 96
            thickness: 8
            value: ring.level
            opacity: ring.muted ? 0.3 : 1
            Behavior on value {
                NumberAnimation { duration: Style.quick; easing.type: Easing.OutCubic }
            }
        }
        Text {
            anchors.centerIn: parent
            width: 68
            visible: !ring.muted
            text: ring.number
            horizontalAlignment: Text.AlignHCenter
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: 18
            font.family: Style.boldFont
            font.pixelSize: 28
            color: Style.text
        }
        SpeakerIcon {
            anchors.centerIn: parent
            size: 56
            visible: ring.muted

            Rectangle {
                anchors.centerIn: parent
                width: 4
                height: 52
                rotation: -45
                color: Style.text
            }
        }
    }
}

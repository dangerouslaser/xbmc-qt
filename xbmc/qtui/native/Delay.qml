import QtQuick

// A one-shot timer on the animation clock, which the host steps with Kodi's
// frame clock. A QML Timer with no animation running falls back to the wall
// clock instead.
NumberAnimation {
    id: delay

    property int interval
    property real elapsed

    signal triggered()

    target: delay
    property: "elapsed"
    from: 0
    to: 1
    duration: interval
    onFinished: triggered()
}

import QtQuick
import Kodi

// Paces a hidden window letting go of what it holds: step() comes 4 s after
// pending is set, then every 100 ms while no key has come for 500 ms and no
// window is opening, closing or changing level. Each step draws a page.
Item {
    id: release

    // The window is hidden and holds more to let go.
    property bool pending
    signal step()

    property bool due: false
    property bool quiet: true
    onPendingChanged: {
        due = false
        quiet = true
        hush.stop()
        if (pending)
            wait.restart()
        else
            wait.stop()
    }
    Timer {
        id: wait
        interval: 4000
        onTriggered: release.due = true
    }
    Timer {
        id: hush
        interval: 500
        onTriggered: release.quiet = true
    }
    // connected only while pending: Kodi posts no key that nobody hears
    Connections {
        target: release.pending ? Kodi : null
        function onKeyArrived() {
            release.quiet = false
            hush.restart()
        }
    }
    Timer {
        interval: 100
        repeat: true
        running: release.pending && release.due && release.quiet && !Kodi.settling
        onTriggered: release.step()
    }
}

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// Paces a hidden window letting go of what it holds: step() comes `delay` ms
// after pending is set, or once `now` is, then every 100 ms while no key has
// come for 500 ms and no window is opening, closing or changing level. Each
// step draws a page.
Item {
    id: release

    // The window is hidden and holds more to let go.
    property bool pending
    property int delay: 4000
    // What it holds is wanted elsewhere: no waiting for the delay.
    property bool now: false
    signal step()

    property bool due: false
    property bool quiet: true
    onNowChanged: if (now && pending) due = true
    onPendingChanged: {
        due = pending && now
        quiet = true
        hush.stop()
        if (pending && !due)
            wait.restart()
        else
            wait.stop()
    }
    Timer {
        id: wait
        interval: release.delay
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

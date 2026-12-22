/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

pragma Singleton
import QtQuick

// Animation time for all Kodi animations, in ms. Runs only while something
// animates. Driven by the Qt animation driver's clock, which hosts may
// simulate, not by wall time.
QtObject {
    id: clock

    property real now: 0
    property int users: 0
    signal tick()

    property real base: 0
    property real t: 0

    property NumberAnimation driver: NumberAnimation {
        target: clock
        property: "t"
        from: 0
        to: 1e9
        duration: 1e9
        running: clock.users > 0
        onRunningChanged: if (!running) clock.base += clock.t
    }

    onTChanged: {
        now = base + t
        tick()
    }
}

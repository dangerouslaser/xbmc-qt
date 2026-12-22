/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

pragma Singleton
import QtQuick

// What native windows remember while they are closed: a window's root goes
// with it, the engine and this store stay. Values are kept by window name,
// then by keys of the window's own choosing; a value is any JS value.
QtObject {
    property var windows: ({})

    function value(window, key, fallback) {
        const values = windows[window]
        return values && key in values ? values[key] : fallback
    }

    function remember(window, key, value) {
        if (!(window in windows))
            windows[window] = {}
        windows[window][key] = value
    }
}

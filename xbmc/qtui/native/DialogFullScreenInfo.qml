/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// Full-screen video's information mode (CGUIDialogFullScreenInfo): it draws
// nothing, the seek bar shows the information while it is open. Its one
// control, the skin's full-screen button (999), keeps the keys the player
// has in full screen: Left and Right step, Up and Down go a chapter or a big
// step, Select opens the OSD. Info and Back are Kodi's and close it.
FocusScope {
    id: dialog

    property bool open
    property bool busy
    property bool keepAlive: true

    width: 1920
    height: 1080
    focus: true

    ControlState { id: keys; controlId: 999 }

    Keys.onPressed: event => {
        if (!open) {
            event.accepted = false
            return
        }
        switch (event.key) {
        case Qt.Key_Left: keys.act("left"); break
        case Qt.Key_Right: keys.act("right"); break
        case Qt.Key_Up: keys.act("up"); break
        case Qt.Key_Down: keys.act("down"); break
        case Qt.Key_Return:
        case Qt.Key_Enter: keys.act("select"); break
        default:
            event.accepted = false
            return
        }
        event.accepted = true
    }
}

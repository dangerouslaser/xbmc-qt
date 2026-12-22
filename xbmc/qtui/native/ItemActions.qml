/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// Kodi's actions on an item that a native page's list would otherwise lose:
// Kodi's window takes them from its view, which a native page bypasses.
// Those in `clicks` go to the window as its view's click on `row` (queue,
// play next, delete, record ...), so it asks what it asks for its own view;
// the letter and SMS jumps move the view. Only while `enabled`: the page's
// list has its focus, not the options, a header or a sheet.
QtObject {
    id: actions

    property MediaWindow media
    property int row: -1
    property bool enabled: false
    // action ids the page's Kodi window takes from its view's click
    property var clicks: []
    // the view's letter and SMS jumps; false where the page jumps itself
    property bool jumps: true

    readonly property Connections watch: Connections {
        target: Kodi
        enabled: actions.enabled && actions.media !== null && !actions.media.loading
        function onActionTriggered(action) {
            const id = action.id
            if (actions.clicks.includes(id)) {
                if (actions.row >= 0)
                    action.accepted = actions.media.act(actions.row, id)
            } else if (actions.jumps && (id === 140 || id === 141 || (id >= 142 && id <= 149) || id === 0xFFFE)) {
                if (actions.media.count > 0) {
                    actions.media.sendAction(id, action.text)
                    action.accepted = true
                }
            }
        }
    }
}

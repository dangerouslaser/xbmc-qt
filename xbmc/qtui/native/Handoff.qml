/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

pragma Singleton
import QtQuick

// An item one native window hands to another that opens over it: the
// library's focused poster, which the info dialog takes over, flies in and
// gives back. The giver offers the item where it shows it; the taker, if it
// is that item, shows it from there and says when it starts to give it
// back and when it has landed. Meanwhile the giver hides its own and lends
// the taker its backdrop.
QtObject {
    // The item's key, its image as LoadImage() takes it, where it is drawn
    // (scene coordinates) and the sourceSize the giver decoded it at.
    property string key
    property string image
    property rect rect
    property size sourceSize
    // The taker shows the item; the giver hides its own.
    property bool taken: false
    // A taker is open over the giver; it is closing, and the giver comes
    // back.
    property bool covering: false
    property bool returning: false
    // The giver is on screen: a taker over it uses its backdrop.
    property bool lends: false
    // What the taker wants of the backdrop it is lent: the fanart to show,
    // and where its text is (as Backdrop's textArea).
    property string fanart
    property rect textArea

    function offer(itemKey, itemImage, where, size) {
        key = itemKey
        image = itemImage
        rect = where
        sourceSize = size
        taken = false
        covering = false
        returning = false
        fanart = ""
        textArea = Qt.rect(0, 0, 0, 0)
    }

    // The taker covers the giver from now on. Whether the item offered is
    // the one with this key: the taker has it then.
    function take(itemKey) {
        covering = true
        returning = false
        if (!itemKey || itemKey !== key)
            return false
        taken = true
        return true
    }

    function giveBack() {
        covering = false
        returning = true
    }

    function landed() {
        taken = false
        key = ""
        fanart = ""
    }
}

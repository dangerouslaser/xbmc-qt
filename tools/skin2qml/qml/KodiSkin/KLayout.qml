/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick

// One instance of an itemlayout or focusedlayout, showing item itemIndex.
// hasFocus: the item is the container's focused item and the container has focus.
Item {
    property int itemIndex: -1
    property bool hasFocus: false
}

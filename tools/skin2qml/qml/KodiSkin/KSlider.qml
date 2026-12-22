/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// <control type="slider">: value from guilib (percent) or its <info>.
KControl {
    id: sl

    property var textureBackground: null
    property var textureBar: null
    property var textureBarFocus: null
    property var textureBarDisabled: null
    property var textureNib: null
    property var textureNibFocus: null
    property var textureNibDisabled: null
    property bool horizontal: false
    property string info: ""

    InfoLabel { id: infoValue; text: sl.info; containerId: sl.containerId; itemIndex: sl.itemIndex }

    KSliderBar {
        width: sl.width; height: sl.height
        ctl: sl
        percent: sl.hasState ? sl.state.value : (parseFloat(infoValue.value) || 0)
        focused: sl.focused
        enabled_: sl.kodiEnabled
        horizontal: sl.horizontal
    }
}

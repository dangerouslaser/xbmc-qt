/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// <control type="sliderex">: a button with a slider at its right end.
KButton {
    id: sx

    property var textureBackground: null
    property var textureBar: null
    property var textureBarFocus: null
    property var textureBarDisabled: null
    property var textureNib: null
    property var textureNibFocus: null
    property var textureNibDisabled: null
    property real sliderWidth: 150
    property real sliderHeight: 16
    property string info: ""

    InfoLabel { id: infoValue; text: sx.info; containerId: sx.containerId; itemIndex: sx.itemIndex }

    KSliderBar {
        x: sx.width - sx.sliderWidth - sx.offsetX
        y: (sx.height - sx.sliderHeight) / 2
        width: sx.sliderWidth; height: sx.sliderHeight
        ctl: sx
        percent: sx.hasState ? sx.state.value : (parseFloat(infoValue.value) || 0)
        focused: sx.focused
        enabled_: sx.kodiEnabled
    }
}

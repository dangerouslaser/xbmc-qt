/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi
import "KUtil.js" as U

// <control type="colorbutton">: a button with a colour box drawn through a mask
// texture, by default 10 pixels in from the right and centred.
KButton {
    id: cb

    property var colorMask: null
    property var colorDisabledMask: null
    property string colorBox: ""
    property var colorRect: [0, 0, 0, 0]

    InfoLabel { id: boxValue; text: U.isInfo(cb.colorBox) ? cb.colorBox : ""; containerId: cb.containerId; itemIndex: cb.itemIndex }

    KTexture {
        width: cb.colorRect[2] ? cb.colorRect[2] : 16
        height: cb.colorRect[3] ? cb.colorRect[3] : 16
        x: cb.colorRect[0] ? cb.colorRect[0] : cb.width - 10 - width
        y: cb.colorRect[1] ? cb.colorRect[1] : (cb.height - height) / 2
        spec: !cb.kodiEnabled && cb.colorDisabledMask ? cb.colorDisabledMask : cb.colorMask
        controlDiffuse: U.isInfo(cb.colorBox) ? boxValue.value : cb.colorBox
    }
}

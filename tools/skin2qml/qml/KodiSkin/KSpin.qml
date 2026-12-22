/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// <control type="spincontrol">: arrows at the control's position, the value
// (guilib's label) beside them. Arrows go right of the text unless the label
// is left aligned.
KControl {
    id: sp

    property var labelInfo: ({})
    property var textureUp: null
    property var textureDown: null
    property var textureUpFocus: null
    property var textureDownFocus: null
    property var textureUpDisabled: null
    property var textureDownDisabled: null
    property real spinWidth: 16
    property real spinHeight: 16
    property real spinPosX: 0
    property real spinPosY: 0

    readonly property bool arrowsOnRight: !labelInfo || labelInfo.align === "right" || labelInfo.align === "center"

    KSpinArrows {
        ctl: sp
        focused: sp.focused
        enabled_: sp.kodiEnabled
    }
    KText {
        id: valueText
        x: sp.arrowsOnRight ? -5 - width : sp.spinWidth * 2 + 5
        width: textWidth + 2 * (sp.labelInfo && sp.labelInfo.offsetX ? sp.labelInfo.offsetX : 0)
        height: sp.height
        text: sp.hasState ? sp.state.label : ""
        info: sp.labelInfo
        colorState: !sp.kodiEnabled ? "disabled" : sp.focused ? "focused" : "text"
        containerId: sp.containerId
        itemIndex: sp.itemIndex
    }
}

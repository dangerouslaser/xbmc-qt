/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick

// <control type="spincontrolex">: a button with a spin control at its right
// end; the spin's value is guilib's label2.
KButton {
    id: sx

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

    label2Text: ""

    KSpinArrows {
        id: arrows
        ctl: sx
        x: sx.width - sx.spinWidth * 2 - (sx.spinPosX ? sx.spinPosX : sx.offsetX)
        y: (sx.height - sx.spinHeight) / 2
        focused: sx.focused
        enabled_: sx.kodiEnabled
    }
    // CGUISpinControl::Render: the value's box is its text plus the offsets,
    // TEXT_SPACE (5) left of the arrows
    KText {
        x: arrows.x - 5 - width
        width: textWidth + 2 * sx.offsetX
        height: sx.height
        text: sx.hasState ? sx.state.label2 : ""
        info: sx.labelInfo
        colorState: sx.colorState
        containerId: sx.containerId
        itemIndex: sx.itemIndex
    }
}

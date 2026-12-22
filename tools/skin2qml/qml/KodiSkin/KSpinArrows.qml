/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick

// The down and up arrows of a spin control, side by side from x = 0.
Item {
    id: arrows

    property Item ctl: null
    property bool focused: false
    property bool enabled_: true

    width: ctl.spinWidth * 2
    height: ctl.spinHeight

    function pick(normal, focus, disabled) {
        if (!enabled_)
            return disabled ? disabled : normal;
        return focused && focus ? focus : normal;
    }

    KTexture {
        width: arrows.ctl.spinWidth; height: arrows.ctl.spinHeight
        spec: arrows.pick(arrows.ctl.textureDown, arrows.ctl.textureDownFocus, arrows.ctl.textureDownDisabled)
        controlDiffuse: arrows.ctl.colorDiffuse
        containerId: arrows.ctl.containerId; itemIndex: arrows.ctl.itemIndex
    }
    KTexture {
        x: arrows.ctl.spinWidth
        width: arrows.ctl.spinWidth; height: arrows.ctl.spinHeight
        spec: arrows.pick(arrows.ctl.textureUp, arrows.ctl.textureUpFocus, arrows.ctl.textureUpDisabled)
        controlDiffuse: arrows.ctl.colorDiffuse
        containerId: arrows.ctl.containerId; itemIndex: arrows.ctl.itemIndex
    }
}

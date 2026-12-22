/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick

// The background and nib of a slider, as CGUISliderControl::Process and
// ProcessSelector place them. texturesliderbar is the background; the nib is
// scaled by the background's height (or the control's width), kept to its
// aspect ratio and centred on the value, but kept inside the control.
Item {
    id: sb

    property Item ctl: null
    property real percent: 0
    property bool focused: false
    property bool enabled_: true
    property bool horizontal: true

    readonly property real scale: horizontal && bg.sourceHeight > 0 ? height / bg.sourceHeight
                                  : width > 0 && nib.sourceWidth > 0 ? width / nib.sourceWidth : 1
    // the nib's box, then the texture fitted into it (aspect keep)
    readonly property real boxH: horizontal ? nib.sourceHeight * scale : nib.sourceWidth * scale * 2
    readonly property real boxW: horizontal ? boxH * 2 : nib.sourceWidth * scale
    readonly property real fit: nib.sourceWidth > 0 && nib.sourceHeight > 0
                                ? Math.min(boxW / nib.sourceWidth, boxH / nib.sourceHeight) : 0
    readonly property real nibW: nib.sourceWidth * fit
    readonly property real nibH: nib.sourceHeight * fit
    readonly property real offset: {
        var o = percent / 100 * (horizontal ? width : height) - (horizontal ? nibW : nibH) / 2;
        return Math.max(0, Math.min((horizontal ? width - nibW : height - nibH), o));
    }

    KTexture {
        id: bg
        width: sb.width; height: sb.height
        spec: !sb.enabled_ && sb.ctl.textureBarDisabled ? sb.ctl.textureBarDisabled : sb.ctl.textureBar
        controlDiffuse: sb.ctl.colorDiffuse
        containerId: sb.ctl.containerId; itemIndex: sb.ctl.itemIndex
    }
    KTexture {
        id: nib
        x: sb.horizontal ? sb.offset : 0
        y: sb.horizontal ? (sb.boxH - sb.nibH) / 2
                         : sb.height - sb.offset - ((sb.boxH - sb.nibH) / 2 + sb.nibH)
        width: sb.nibW; height: sb.nibH
        spec: !sb.enabled_ && sb.ctl.textureNibDisabled ? sb.ctl.textureNibDisabled
              : sb.focused && sb.ctl.textureNibFocus ? sb.ctl.textureNibFocus : sb.ctl.textureNib
        controlDiffuse: sb.ctl.colorDiffuse
        containerId: sb.ctl.containerId; itemIndex: sb.ctl.itemIndex
    }
}

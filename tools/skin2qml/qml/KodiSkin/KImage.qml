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

// <control type="image">, with <bordertexture> as CGUIBorderedImage draws it:
// around the rectangle the image covers, once the image is ready.
KControl {
    id: img

    property var texture: null
    property var aspect: null
    property int fadeTime: 0
    property var borderTexture: null
    property var borderSize: [0, 0, 0, 0]

    readonly property int aspectMode: aspect ? U.aspectOf(aspect.aspect) : 0
    readonly property int alignXMode: aspect && aspect.alignX !== undefined ? aspect.alignX : 0
    readonly property int alignYMode: aspect && aspect.alignY !== undefined ? aspect.alignY : 0

    // the part of the control the image covers
    readonly property rect coverRect: {
        var sw = main.sourceWidth, sh = main.sourceHeight;
        if (aspectMode !== Texture.Keep && aspectMode !== Texture.Center || sw <= 0 || sh <= 0)
            return Qt.rect(0, 0, width, height);
        var s = aspectMode === Texture.Keep ? Math.min(width / sw, height / sh) : 1;
        var rw = Math.min(sw * s, width), rh = Math.min(sh * s, height);
        var rx = alignXMode < 0 ? 0 : alignXMode > 0 ? width - rw : (width - rw) / 2;
        var ry = alignYMode < 0 ? 0 : alignYMode > 0 ? height - rh : (height - rh) / 2;
        return Qt.rect(rx, ry, rw, rh);
    }

    KTexture {
        visible: img.borderTexture !== null && main.status === Texture.Ready
        x: img.coverRect.x - img.borderSize[0]
        y: img.coverRect.y - img.borderSize[1]
        width: img.coverRect.width + img.borderSize[0] + img.borderSize[2]
        height: img.coverRect.height + img.borderSize[1] + img.borderSize[3]
        spec: img.borderTexture
        controlDiffuse: img.colorDiffuse
        containerId: img.containerId
        itemIndex: img.itemIndex; infoUpdate: img.infoUpdate
    }
    KTexture {
        id: main
        width: img.width
        height: img.height
        spec: img.texture
        controlDiffuse: img.colorDiffuse
        containerId: img.containerId
        itemIndex: img.itemIndex; infoUpdate: img.infoUpdate
        overrideSource: img.hasState && !img.sharedId ? img.state.texture : ""
        aspect: img.aspectMode
        alignX: img.alignXMode
        alignY: img.alignYMode
        fadeTime: img.fadeTime
    }
}

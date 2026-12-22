/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// <control type="progress">, laid out as CGUIProgressControl::UpdateLayout,
// scaled by the background texture's size.
KControl {
    id: pc

    property var textureBg: null
    property var textureLeft: null
    property var textureMid: null
    property var textureRight: null
    property var textureOverlay: null
    property bool reveal: false
    property string info: ""
    property string info2: ""

    readonly property real percent: clampPercent(hasState ? state.value : parseFloat(infoValue.value))
    readonly property real percent2: clampPercent(info2 !== "" ? parseFloat(info2Value.value) : 0)

    readonly property real bgW: bg.sourceWidth > 0 ? bg.sourceWidth : width
    readonly property real bgH: bg.sourceHeight > 0 ? bg.sourceHeight : height
    readonly property real scaleX: bgW ? width / bgW : 1
    readonly property real scaleY: bgH ? height / bgH : 1
    readonly property bool hasEnds: textureLeft !== null || textureRight !== null
    readonly property real leftW: hasEnds && left.sourceWidth > 0 ? left.sourceWidth : 0
    readonly property real rightW: hasEnds && right.sourceWidth > 0 ? right.sourceWidth : 0
    readonly property real fullW: hasEnds ? bgW - leftW - rightW : width
    readonly property real fillW: (percent - percent2) / 100 * fullW
    readonly property real midStart: hasEnds ? scaleX * leftW + percent2 * fillW * 0.01
                                             : Math.max(0, percent2 * width * 0.01)

    function clampPercent(v) { return isNaN(v) ? 0 : Math.max(0, Math.min(100, v)); }
    function texH(t) { return t.sourceHeight > 0 ? t.sourceHeight : bgH; }
    function offY(t) { return Math.abs(scaleY * 0.5 * (texH(t) - bgH)); }

    InfoLabel { id: infoValue; text: pc.info; containerId: pc.containerId; itemIndex: pc.itemIndex; infoUpdate: pc.infoUpdate }
    InfoLabel { id: info2Value; text: pc.info2; containerId: pc.containerId; itemIndex: pc.itemIndex; infoUpdate: pc.infoUpdate }

    KTexture {
        id: bg
        width: pc.width; height: pc.height
        spec: pc.textureBg
        controlDiffuse: pc.colorDiffuse
        containerId: pc.containerId; itemIndex: pc.itemIndex; infoUpdate: pc.infoUpdate
    }
    KTexture {
        id: left
        visible: pc.hasEnds
        y: pc.offY(left)
        width: pc.scaleX * pc.leftW; height: pc.scaleY * pc.texH(left)
        spec: pc.textureLeft
        controlDiffuse: pc.colorDiffuse
        containerId: pc.containerId; itemIndex: pc.itemIndex; infoUpdate: pc.infoUpdate
    }
    Item {
        x: pc.midStart
        y: pc.offY(mid)
        width: pc.scaleX * pc.fillW
        height: pc.scaleY * pc.texH(mid)
        clip: pc.reveal
        KTexture {
            id: mid
            width: pc.reveal ? pc.scaleX * pc.fullW : parent.width
            height: parent.height
            spec: pc.textureMid
            controlDiffuse: pc.colorDiffuse
            containerId: pc.containerId; itemIndex: pc.itemIndex; infoUpdate: pc.infoUpdate
        }
    }
    KTexture {
        id: right
        visible: pc.hasEnds
        x: pc.scaleX * pc.leftW + pc.fillW * pc.scaleX
        y: pc.offY(right)
        width: pc.scaleX * pc.rightW; height: pc.scaleY * pc.texH(right)
        spec: pc.textureRight
        controlDiffuse: pc.colorDiffuse
        containerId: pc.containerId; itemIndex: pc.itemIndex; infoUpdate: pc.infoUpdate
    }
    KTexture {
        width: pc.width; height: pc.height
        spec: pc.textureOverlay
        controlDiffuse: pc.colorDiffuse
        containerId: pc.containerId; itemIndex: pc.itemIndex; infoUpdate: pc.infoUpdate
    }
}

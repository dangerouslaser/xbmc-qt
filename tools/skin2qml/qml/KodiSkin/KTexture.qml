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

// One skin texture: {src, fallback, border, infill, flipX, flipY, diffuse} as the
// converter reads it. The texture's own colordiffuse replaces the control's.
// infill="false" draws only the border: the texture is shown through four edge strips.
Texture {
    id: t

    property var spec: null
    property string controlDiffuse: ""
    property int containerId: 0
    property int itemIndex: -1
    property int infoUpdate: 0
    property string overrideSource: ""  // a file guilib set on the control
    property bool failed: false

    readonly property string diffuseSpec: spec && spec.diffuse ? spec.diffuse : controlDiffuse
    readonly property string fallbackSrc: spec && spec.fallback ? spec.fallback : ""

    InfoLabel {
        id: src
        text: t.spec && t.spec.src ? t.spec.src : ""
        fallback: t.fallbackSrc
        containerId: t.containerId
        itemIndex: t.itemIndex; infoUpdate: t.infoUpdate
        image: true
        onValueChanged: t.failed = false
    }
    InfoLabel {
        id: dif
        text: U.isInfo(t.diffuseSpec) ? t.diffuseSpec : ""
        containerId: t.containerId
        itemIndex: t.itemIndex; infoUpdate: t.infoUpdate
    }

    readonly property bool noInfill: spec ? spec.infill === false : false
    readonly property string resolvedSource: overrideSource !== "" ? overrideSource
                                                                  : (failed ? fallbackSrc : src.value)
    source: noInfill ? "" : resolvedSource
    diffuse: diffuseSpec === "" ? "white"
             : U.color(Kodi, U.isInfo(diffuseSpec) ? (dif.value === "" ? "FFFFFFFF" : dif.value)
                                                   : diffuseSpec)
    borderLeft: spec && spec.border ? spec.border[0] : 0
    borderTop: spec && spec.border ? spec.border[1] : 0
    borderRight: spec && spec.border ? spec.border[2] : 0
    borderBottom: spec && spec.border ? spec.border[3] : 0
    flipX: spec ? spec.flipX === true : false
    flipY: spec ? spec.flipY === true : false

    Repeater {
        model: t.noInfill ? 4 : 0
        Item {
            readonly property real midH: Math.max(0, t.height - t.borderTop - t.borderBottom)
            x: index === 3 ? t.width - t.borderRight : 0
            y: index === 0 ? 0 : index === 1 ? t.height - t.borderBottom : t.borderTop
            width: index === 2 ? t.borderLeft : index === 3 ? t.borderRight : t.width
            height: index === 0 ? t.borderTop : index === 1 ? t.borderBottom : midH
            clip: true
            Texture {
                x: -parent.x
                y: -parent.y
                width: t.width
                height: t.height
                source: t.resolvedSource
                diffuse: t.diffuse
                borderLeft: t.borderLeft
                borderTop: t.borderTop
                borderRight: t.borderRight
                borderBottom: t.borderBottom
                flipX: t.flipX
                flipY: t.flipY
            }
        }
    }

    onStatusChanged: {
        if (status === Texture.Error && !failed && fallbackSrc !== "" && source !== fallbackSrc)
            failed = true;
    }
}

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// <control type="ranges">, laid out as CGUIRangesControl: the background, then for
// each "start,end" pair of percentages in the info its lower, fill and upper
// textures, then the overlay.
KControl {
    id: rc

    property var textureBg: null
    property var textureLeft: null
    property var textureMid: null
    property var textureRight: null
    property var textureOverlay: null
    property string info: ""

    readonly property real bgTexH: bg.sourceHeight
    readonly property real scaleX: bg.sourceWidth ? width / bg.sourceWidth : 1
    readonly property real scaleY: bgTexH ? height / bgTexH : 1
    readonly property bool hasEnds: (textureLeft !== null && textureLeft.src !== "")
                                    || (textureRight !== null && textureRight.src !== "")
    readonly property var ranges: parse(infoValue.value)

    // CGUIRangesControl::UpdateInfo: an even number of values, pairs with start <= end
    function parse(value) {
        var values = value === "" ? [] : value.split(",");
        var out = [];
        if (values.length % 2)
            return out;
        for (var i = 0; i < values.length; i += 2) {
            var a = parseFloat(values[i]), b = parseFloat(values[i + 1]);
            if (a <= b)
                out.push([a, b]);
        }
        return out;
    }
    function offY(texH) { return Math.abs(scaleY * 0.5 * (texH - bgTexH)); }

    InfoLabel { id: infoValue; text: rc.info; containerId: rc.containerId; itemIndex: rc.itemIndex }

    KTexture {
        id: bg
        width: rc.width; height: rc.height
        spec: rc.textureBg
        controlDiffuse: rc.colorDiffuse
        containerId: rc.containerId; itemIndex: rc.itemIndex
    }
    Repeater {
        model: rc.ranges
        Item {
            readonly property real first: modelData[0]
            readonly property real second: modelData[1]
            readonly property real lowerW: lower.sourceWidth
            readonly property real upperW: upper.sourceWidth
            readonly property real lowerX: first * rc.width * 0.01 - lowerW * 0.5
            readonly property real fillW: rc.hasEnds
                                          ? (second - first) * rc.width * 0.01 - lowerW * 0.5 - upperW * 0.5
                                          : (second - first) * rc.width * 0.01
            readonly property real fillX: rc.hasEnds ? lowerX + lowerW : Math.max(0, first * rc.width * 0.01)

            KTexture {
                id: lower
                visible: rc.hasEnds
                x: Math.max(0, parent.lowerX)
                y: rc.offY(sourceHeight)
                width: parent.first === 0 ? parent.lowerW * 0.5 : parent.lowerW
                height: rc.scaleY * sourceHeight
                spec: rc.textureLeft
                controlDiffuse: rc.colorDiffuse
                containerId: rc.containerId; itemIndex: rc.itemIndex
            }
            KTexture {
                id: fill
                visible: width > 0 && (!rc.hasEnds || parent.first !== parent.second)
                x: parent.fillX
                y: rc.offY(sourceHeight)
                width: parent.fillW
                height: rc.scaleY * sourceHeight
                spec: rc.textureMid
                controlDiffuse: rc.colorDiffuse
                containerId: rc.containerId; itemIndex: rc.itemIndex
            }
            KTexture {
                id: upper
                visible: rc.hasEnds && parent.first !== parent.second
                x: parent.fillX + parent.fillW
                y: rc.offY(sourceHeight)
                width: parent.first === 100 ? parent.upperW * 0.5 : parent.upperW
                height: rc.scaleY * sourceHeight
                spec: rc.textureRight
                controlDiffuse: rc.colorDiffuse
                containerId: rc.containerId; itemIndex: rc.itemIndex
            }
        }
    }
    KTexture {
        id: overlay
        y: rc.offY(sourceHeight)
        width: rc.scaleX * sourceWidth
        height: rc.scaleY * sourceHeight
        spec: rc.textureOverlay
        controlDiffuse: rc.colorDiffuse
        containerId: rc.containerId; itemIndex: rc.itemIndex
    }
}

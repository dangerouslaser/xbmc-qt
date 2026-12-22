/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// <control type="button">, as CGUIButtonControl: focus or nofocus texture,
// label, and label2 right aligned. Base of the other button-like controls.
KControl {
    id: btn

    property string label: ""
    property string label2: ""
    property var labelInfo: ({})
    property var textureFocus: null
    property var textureNoFocus: null
    property bool wrap: false
    property bool pulse: true

    // what derived controls show instead
    property var focusSpec: textureFocus
    property var noFocusSpec: textureNoFocus
    property string labelSpec: label
    property string label2Align: "right"
    property string label2Text: hasState && state.label2 !== "" ? state.label2 : value2.value

    readonly property string labelText: hasState && state.label !== "" ? state.label : value1.value
    readonly property real offsetX: labelInfo && labelInfo.offsetX ? labelInfo.offsetX : 0
    readonly property string colorState: !kodiEnabled ? "disabled" : focused ? "focused" : "text"
    readonly property bool hasLabel2: label2Text !== ""

    // CGUIButtonControl::GetWidth
    readonly property real contentWidth: text1.textWidth + 2 * offsetX
                                         + (hasLabel2 ? text2.textWidth + 2 * offsetX + 10 : 0)
    width: !autoWidth ? 0 : contentWidth > (maxWidth ? maxWidth : contentWidth) ? maxWidth
                          : Math.max(contentWidth, minWidth)
    readonly property real textAreaWidth: labelInfo && labelInfo.width > 0 && labelInfo.width < width
                                          ? labelInfo.width : width

    // CGUILabel::CheckAndCorrectOverlap of the label and the right aligned label2
    readonly property var chop: {
        if (!hasLabel2)
            return null;
        var a1 = text1.naturalX1, a2 = a1 + text1.naturalWidth;
        var b1 = text2.naturalX1, b2 = b1 + text2.naturalWidth;
        if (Math.min(a2, b2) <= Math.max(a1, b1) || a1 > b1 || text1.align === "right"
                || text1.align === "center")
            return null;
        var c = (text1.maxTextWidth + textAreaWidth - text2.maxTextWidth) / 2;
        if (b1 > c)
            c = b1 - 10;
        else if (a2 < c)
            c = a2 + 10;
        return { left: c - 10, right: c + 10 };
    }

    InfoLabel {
        id: value1
        text: btn.labelSpec
        containerId: btn.containerId
        itemIndex: btn.itemIndex; infoUpdate: btn.infoUpdate
    }
    InfoLabel {
        id: value2
        text: btn.label2
        containerId: btn.containerId
        itemIndex: btn.itemIndex; infoUpdate: btn.infoUpdate
    }

    KTexture {
        width: btn.width
        height: btn.height
        visible: btn.focused
        opacity: btn.hasState && btn.state.focusAlpha !== undefined ? btn.state.focusAlpha / 255 : 1
        spec: btn.focusSpec
        controlDiffuse: btn.colorDiffuse
        containerId: btn.containerId
        itemIndex: btn.itemIndex; infoUpdate: btn.infoUpdate
    }
    KTexture {
        width: btn.width
        height: btn.height
        visible: !btn.focused
        spec: btn.noFocusSpec
        controlDiffuse: btn.colorDiffuse
        containerId: btn.containerId
        itemIndex: btn.itemIndex; infoUpdate: btn.infoUpdate
    }
    KText {
        id: text1
        width: btn.textAreaWidth
        height: btn.height
        text: btn.labelText
        info: btn.labelInfo
        wrap: btn.wrap
        colorState: btn.colorState
        scrolling: btn.focused
        clipX2: btn.chop ? btn.chop.left : NaN
        containerId: btn.containerId
        itemIndex: btn.itemIndex; infoUpdate: btn.infoUpdate
    }
    KText {
        id: text2
        visible: btn.hasLabel2
        width: btn.textAreaWidth
        height: btn.height
        text: btn.label2Text
        info: Object.assign({}, btn.labelInfo, { align: btn.label2Align })
        colorState: btn.colorState
        scrolling: btn.focused
        clipX1: btn.chop ? btn.chop.right : NaN
        containerId: btn.containerId
        itemIndex: btn.itemIndex; infoUpdate: btn.infoUpdate
    }
}

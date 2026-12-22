/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// <control type="radiobutton">: a button with an on/off texture, by default
// 8 pixels in from the right and centred vertically.
KButton {
    id: rb

    property var radioOnFocus: null
    property var radioOnNoFocus: null
    property var radioOffFocus: null
    property var radioOffNoFocus: null
    property var radioOnDisabled: null
    property var radioOffDisabled: null
    property var radioRect: [0, 0, 0, 0]
    property string selectedExpr: ""

    readonly property bool selected: selectedExpr !== "" ? selBool.value : (hasState && state.selected)
    readonly property bool useLabel2: label2 === "" && !radioRect[2] && !radioRect[3]
    readonly property real radioW: radioRect[2] ? radioRect[2] : 16
    readonly property real radioH: radioRect[3] ? radioRect[3] : 16

    label2Text: useLabel2 ? (selected ? on.value : off.value)
                          : (hasState && state.label2 !== "" ? state.label2 : "")

    InfoBool {
        id: selBool
        expression: rb.selectedExpr
        containerId: rb.containerId
        itemIndex: rb.itemIndex
    }
    InfoLabel { id: on; text: rb.useLabel2 ? "$LOCALIZE[16041]" : "" }
    InfoLabel { id: off; text: rb.useLabel2 ? "$LOCALIZE[351]" : "" }

    KTexture {
        x: rb.radioRect[0] ? rb.radioRect[0] : rb.width - 8 - width
        y: rb.radioRect[1] ? rb.radioRect[1] : (rb.height - height) / 2
        width: rb.radioW
        height: rb.radioH
        aspect: Texture.Keep
        spec: !rb.kodiEnabled ? (rb.selected ? rb.radioOnDisabled : rb.radioOffDisabled)
              : rb.selected ? (rb.focused ? rb.radioOnFocus : rb.radioOnNoFocus)
              : (rb.focused ? rb.radioOffFocus : rb.radioOffNoFocus)
        controlDiffuse: rb.colorDiffuse
        containerId: rb.containerId
        itemIndex: rb.itemIndex
    }
}

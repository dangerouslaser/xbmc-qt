/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// <control type="togglebutton">: the alt textures and label while selected.
KButton {
    id: tb

    property var altTextureFocus: null
    property var altTextureNoFocus: null
    property string altLabel: ""
    property string selectedExpr: ""

    readonly property bool selected: selectedExpr !== "" ? selBool.value : (hasState && state.selected)

    focusSpec: selected && altTextureFocus ? altTextureFocus : textureFocus
    noFocusSpec: selected && altTextureNoFocus ? altTextureNoFocus : textureNoFocus
    labelSpec: selected && altLabel !== "" ? altLabel : label

    InfoBool {
        id: selBool
        expression: tb.selectedExpr
        containerId: tb.containerId
        itemIndex: tb.itemIndex
    }
}

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick

// <control type="scrollbar">: the bar covers state.value percent of the
// range starting at state.scroll percent (whole range without a state).
KControl {
    id: sc

    property var textureBackground: null
    property var textureBar: null
    property var textureBarFocus: null
    property var textureNib: null
    property var textureNibFocus: null
    property bool horizontal: false
    property bool showOnePage: true

    readonly property real barSize: hasState && state.value > 0 ? Math.min(1, state.value / 100) : 1
    readonly property real barPos: hasState ? Math.max(0, Math.min(1 - barSize, state.scroll / 100)) : 0
    readonly property bool shown: showOnePage || barSize < 1

    KTexture {
        visible: sc.shown
        width: sc.width; height: sc.height
        spec: sc.textureBackground
        controlDiffuse: sc.colorDiffuse
    }
    KTexture {
        id: bar
        visible: sc.shown
        x: sc.horizontal ? sc.barPos * sc.width : 0
        y: sc.horizontal ? 0 : sc.barPos * sc.height
        width: sc.horizontal ? sc.barSize * sc.width : sc.width
        height: sc.horizontal ? sc.height : sc.barSize * sc.height
        spec: sc.focused && sc.textureBarFocus ? sc.textureBarFocus : sc.textureBar
        controlDiffuse: sc.colorDiffuse
    }
    KTexture {
        visible: sc.shown && sc.textureNib !== null
        x: bar.x + (bar.width - width) / 2
        y: bar.y + (bar.height - height) / 2
        width: Math.min(sourceWidth, bar.width); height: Math.min(sourceHeight, bar.height)
        spec: sc.focused && sc.textureNibFocus ? sc.textureNibFocus : sc.textureNib
        controlDiffuse: sc.colorDiffuse
    }
}

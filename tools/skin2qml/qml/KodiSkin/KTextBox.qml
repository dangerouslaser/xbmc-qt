/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// <control type="textbox">: wrapped text clipped to the control, scrolled by
// guilib's scroll offset.
KControl {
    id: box

    property string label: ""
    property string fallback: ""
    property var labelInfo: ({})
    property var autoScroll: null
    property string monoFont: ""

    clip: true
    height: autoHeight ? Math.max(minHeight, maxHeight > 0 ? Math.min(text.textHeight, maxHeight)
                                                          : text.textHeight) : 0

    InfoLabel {
        id: value
        text: box.label
        fallback: box.fallback
        containerId: box.containerId
        itemIndex: box.itemIndex; infoUpdate: box.infoUpdate
    }

    KText {
        id: text
        width: box.width
        height: box.height
        text: box.hasState && box.state.label !== "" ? box.state.label : value.value
        info: box.labelInfo
        wrap: true
        textBox: true
        scrollY: box.hasState ? box.state.scroll : 0
        containerId: box.containerId
        itemIndex: box.itemIndex; infoUpdate: box.infoUpdate
    }
}

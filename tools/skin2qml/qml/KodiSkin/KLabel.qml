/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// <control type="label"> (and rss). Inside an item layout it behaves as
// CGUIListLabel: selected colour for selected items, scrolling on focus.
KControl {
    id: lbl

    property string label: ""
    property string fallback: ""
    property var labelInfo: ({})
    property bool wrap: false
    property string scroll: ""        // always, never, or "" (list labels: on focus)
    property bool hasPath: false
    property bool listLabel: false

    readonly property string shownText: hasState && state.label !== "" ? state.label : value.value
    // CGUILabelControl::GetMaxWidth and GetWidth
    readonly property real mWidth: autoWidth ? maxWidth : width
    readonly property real layoutWidth: mWidth ? mWidth : text.textWidth

    InfoLabel {
        id: value
        text: lbl.label
        fallback: lbl.fallback
        containerId: lbl.containerId
        itemIndex: lbl.itemIndex; infoUpdate: lbl.infoUpdate
    }
    InfoBool {
        id: selectedBool
        expression: lbl.listLabel ? "ListItem.IsSelected" : "false"
        containerId: lbl.containerId
        itemIndex: lbl.itemIndex
    }

    width: !autoWidth ? 0 : text.textWidth > layoutWidth ? layoutWidth
                          : Math.max(text.textWidth, minWidth)

    KText {
        id: text
        width: lbl.layoutWidth
        height: lbl.height
        text: lbl.shownText
        info: lbl.labelInfo
        wrap: lbl.wrap
        colorState: lbl.listLabel ? (selectedBool.value ? "selected" : "text")
                                  : (lbl.kodiEnabled ? "text" : "disabled")
        scrolling: lbl.scroll === "always" || (lbl.listLabel && lbl.scroll === "" && lbl.focused)
        containerId: lbl.containerId
        itemIndex: lbl.itemIndex; infoUpdate: lbl.infoUpdate
    }
}

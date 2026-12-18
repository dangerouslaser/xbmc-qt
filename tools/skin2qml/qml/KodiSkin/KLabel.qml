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
    readonly property real layoutWidth: autoWidth ? maxWidth : width

    InfoLabel {
        id: value
        text: lbl.label
        fallback: lbl.fallback
        containerId: lbl.containerId
        itemIndex: lbl.itemIndex
    }
    InfoBool {
        id: selectedBool
        expression: lbl.listLabel ? "ListItem.IsSelected" : "false"
        containerId: lbl.containerId
        itemIndex: lbl.itemIndex
    }

    width: autoWidth ? Math.max(minWidth, Math.min(text.textWidth, layoutWidth)) : 0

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
        itemIndex: lbl.itemIndex
    }
}

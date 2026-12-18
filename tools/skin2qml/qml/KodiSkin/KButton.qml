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
    property string label2Text: hasState && state.label2 !== "" ? state.label2 : value2.value

    readonly property string labelText: hasState && state.label !== "" ? state.label : value1.value
    readonly property real offsetX: labelInfo && labelInfo.offsetX ? labelInfo.offsetX : 0
    readonly property real contentWidth: text1.textWidth + 2 * offsetX
                                         + (label2Text !== "" ? text2.textWidth + 2 * offsetX + 10 : 0)
    readonly property string colorState: !kodiEnabled ? "disabled" : focused ? "focused" : "text"
    readonly property real textAreaWidth: labelInfo && labelInfo.width > 0 && labelInfo.width < width
                                          ? labelInfo.width : width

    width: autoWidth ? Math.max(minWidth, Math.min(contentWidth, maxWidth > 0 ? maxWidth : contentWidth)) : 0

    InfoLabel {
        id: value1
        text: btn.labelSpec
        containerId: btn.containerId
        itemIndex: btn.itemIndex
    }
    InfoLabel {
        id: value2
        text: btn.label2
        containerId: btn.containerId
        itemIndex: btn.itemIndex
    }

    KTexture {
        width: btn.width
        height: btn.height
        visible: btn.focused
        spec: btn.focusSpec
        controlDiffuse: btn.colorDiffuse
        containerId: btn.containerId
        itemIndex: btn.itemIndex
    }
    KTexture {
        width: btn.width
        height: btn.height
        visible: !btn.focused
        spec: btn.noFocusSpec
        controlDiffuse: btn.colorDiffuse
        containerId: btn.containerId
        itemIndex: btn.itemIndex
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
        containerId: btn.containerId
        itemIndex: btn.itemIndex
    }
    KText {
        id: text2
        visible: btn.label2Text !== ""
        width: btn.textAreaWidth
        height: btn.height
        text: btn.label2Text
        info: Object.assign({}, btn.labelInfo, { align: "right" })
        colorState: btn.colorState
        scrolling: btn.focused
        containerId: btn.containerId
        itemIndex: btn.itemIndex
    }
}

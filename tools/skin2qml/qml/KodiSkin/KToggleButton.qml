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

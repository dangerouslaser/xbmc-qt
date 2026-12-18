import QtQuick
import Kodi

// <control type="edit">: a button whose label2 is the text being edited, or
// the hint while it is empty.
KButton {
    id: ed

    property string hint: ""

    label2Text: hasState && state.label2 !== "" ? state.label2 : hintValue.value

    InfoLabel { id: hintValue; text: ed.hint; containerId: ed.containerId; itemIndex: ed.itemIndex }
}

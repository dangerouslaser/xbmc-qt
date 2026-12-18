import QtQuick

// One instance of an itemlayout or focusedlayout, showing item itemIndex.
// hasFocus: the item is the container's focused item and the container has focus.
Item {
    property int itemIndex: -1
    property bool hasFocus: false
}

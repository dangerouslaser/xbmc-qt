import QtQuick
import Kodi

// The row above the TV channels and the guide: which of the two, and the
// channel group with its count. Up from the first channel focuses it.
Row {
    id: header

    property bool guide
    property string groupName
    property int groupCount
    property string position
    property int focused: -1 // 0 Channels, 1 Guide, 2 the group

    spacing: 8

    Repeater {
        model: [Kodi.localize(19019), Kodi.localize(19069), header.groupName]
        Rectangle {
            id: item
            required property int index
            required property string modelData
            readonly property bool lit: header.focused === index
            readonly property bool current: index === (header.guide ? 1 : 0)
            readonly property bool group: index === 2
            width: label.width + (group ? count.width + 18 : 0) + 48
            height: 60
            color: lit ? Style.accent : group ? "#40ffffff" : "transparent"
            Text {
                id: label
                x: 24
                anchors.verticalCenter: parent.verticalCenter
                text: item.modelData
                font.family: item.current || item.group ? Style.boldFont : Style.font
                font.bold: item.current || item.group
                font.pixelSize: 26
                color: item.lit || item.current || item.group ? Style.text : Style.dimText
            }
            Text {
                id: count
                visible: item.group
                anchors.left: label.right
                anchors.leftMargin: 18
                anchors.verticalCenter: parent.verticalCenter
                text: header.groupCount
                font.family: Style.font
                font.pixelSize: 24
                color: item.lit ? Style.text : Style.dimText
            }
            Rectangle {
                visible: item.current && !item.lit
                anchors.bottom: parent.bottom
                width: parent.width
                height: 4
                color: Style.accent
            }
        }
    }
    Text {
        anchors.verticalCenter: parent.verticalCenter
        leftPadding: 16
        text: header.position
        font.family: Style.font
        font.pixelSize: 24
        color: Style.dimText
    }
}

import QtQuick

// A stream badge (Style.streamBadges), as the library's hero draws them.
Rectangle {
    property alias text: label.text

    width: label.implicitWidth + 22
    height: 30
    radius: Style.radius / 2
    color: "#1affffff"
    border.color: "#59ffffff"
    border.width: 1.5

    Text {
        id: label
        anchors.centerIn: parent
        font.family: Style.boldFont
        font.bold: true
        font.pixelSize: 19
        color: "#e6f0f0f0"
    }
}

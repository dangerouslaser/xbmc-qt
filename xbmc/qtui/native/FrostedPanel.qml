import QtQuick

// Frosted glass over a Backdrop: shows the backdrop behind it blurred and
// tinted.
ShaderEffect {
    id: panel

    property Item backdrop
    // Where the panel is in the backdrop.
    property point origin: Qt.point(x, y)
    property color tint: Style.glass
    property real edge: 1
    // Of the corners; 0 square.
    property real radius: 0

    readonly property real backdropWidth: backdrop ? Math.max(1, backdrop.width) : 1
    readonly property real backdropHeight: backdrop ? Math.max(1, backdrop.height) : 1

    property rect area: Qt.rect(origin.x / backdropWidth, origin.y / backdropHeight,
                                width / backdropWidth, height / backdropHeight)
    property size texel: backdrop ? Qt.size(1 / backdrop.glass.textureSize.width,
                                            1 / backdrop.glass.textureSize.height)
                                  : Qt.size(0, 0)
    property size size: Qt.size(width, height)
    property var glass: backdrop ? backdrop.glass : null

    fragmentShader: "shaders/frost.frag.qsb"
}

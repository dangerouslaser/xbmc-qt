import QtQuick
import Kodi

// The TV windows' background: while a video plays, that video, the whole
// window, dimmed; otherwise their gradient.
Item {
    readonly property bool video: Kodi.player.hasVideo

    VideoArea {
        anchors.fill: parent
        active: parent.video
    }
    Rectangle {
        anchors.fill: parent
        visible: parent.video
        color: Style.videoDim
    }
    Rectangle {
        anchors.fill: parent
        visible: !parent.video
        gradient: Gradient {
            GradientStop { position: 0; color: "#1b2a30" }
            GradientStop { position: 1; color: "#0d1418" }
        }
    }
}

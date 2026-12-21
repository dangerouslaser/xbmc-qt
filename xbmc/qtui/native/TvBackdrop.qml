import QtQuick
import Kodi

// The TV windows' background: while a video plays, that video, the whole
// window, dimmed; otherwise their gradient.
Item {
    // Read only while shown: the windows keep their backdrops hidden, and a
    // start would reach every one of them.
    readonly property bool video: visible && Kodi.player.hasVideo
    // Over another window: the video clears it (VideoArea's erase).
    property bool over: false

    VideoArea {
        anchors.fill: parent
        active: parent.video
        erase: parent.over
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

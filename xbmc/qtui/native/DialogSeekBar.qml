// qtui-when: !PVR.IsPlayingRecording
import QtQuick
import Kodi

// The seek bar over full-screen video. CGUIDialogSeekBar stays its
// controller: the skin's <visible> conditions open it while Kodi seeks,
// is paused, winds or shows the time, and Kodi's seek handler does the
// seeking; this shows where it will land. While the OSD is up, the OSD
// draws the bar instead; under the player information and the subtitle
// search, which pauses for it, it stands down. On live TV it is also the
// channel's information Kodi shows after a switch.
// Recordings keep the converted one.
FocusScope {
    id: dialog

    property bool open
    property bool busy
    // Hidden, not destroyed, when the window closes.
    property bool keepAlive: true

    readonly property var player: Kodi.player

    width: 1920
    height: 1080

    WindowStatus {
        id: osdWindow
        window: "videoosd"
    }
    WindowStatus {
        id: processInfo
        window: "playerprocessinfo"
    }
    WindowStatus {
        id: subtitleSearch
        window: "subtitlesearch"
    }
    readonly property bool shown: open && !osdWindow.visible && !processInfo.visible && !subtitleSearch.visible
    readonly property bool paused: player.paused && !player.caching
    property real appear: 0
    onShownChanged: {
        busy = true
        if (shown) {
            leaving.stop()
            arrival.restart()
        } else {
            arrival.stop()
            leaving.restart()
        }
    }
    NumberAnimation {
        id: arrival
        target: dialog
        property: "appear"
        to: 1
        duration: Style.move
        easing.type: Easing.OutCubic
        onFinished: dialog.busy = false
    }
    NumberAnimation {
        id: leaving
        target: dialog
        property: "appear"
        to: 0
        duration: Style.quick
        easing.type: Easing.InCubic
        onFinished: dialog.busy = false
    }

    // Paused: the picture steps back.
    Rectangle {
        anchors.fill: parent
        color: "#59000000"
        opacity: dialog.paused ? dialog.appear : 0
        Behavior on opacity { NumberAnimation { duration: Style.move } }
    }
    // From just above the panel where it rests, as in the OSD.
    Rectangle {
        id: fade
        anchors.bottom: parent.bottom
        width: parent.width
        height: parent.height - (panel.y + panel.coverTop) + 30
        opacity: dialog.appear
        gradient: Gradient {
            GradientStop { position: 0; color: "#00000000" }
            GradientStop { position: 1 / fade.height; color: "#08000000" }
            GradientStop { position: 165 / fade.height; color: "#b3000000" }
            GradientStop { position: 1; color: "#e6000000" }
        }
    }
    Item {
        x: 96
        y: 40 * (1 - dialog.appear)
        width: parent.width - 192
        height: parent.height
        opacity: dialog.appear
        visible: opacity > 0

        PlayerPanel {
            id: panel
            y: parent.height - 80 - height
            width: parent.width
            following: dialog.visible && dialog.appear > 0
            Binding {
                target: SubtitleRoom
                property: "seekBar"
                value: dialog.shown ? panel.y + panel.coverTop - 16 : -1
            }
        }
    }
}

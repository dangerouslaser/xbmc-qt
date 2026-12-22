/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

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

    // Read only while the bar shows: the offset of the seek just made, and
    // a time to jump to as its digits are typed.
    Item {
        visible: dialog.shown

        InfoLabel { id: seekOffset; text: "$INFO[Player.SeekOffset]"; interval: 200 }
        InfoBool { id: seekDone; expression: "Player.HasPerformedSeek(3)"; interval: 200 }
        InfoLabel { id: seekNumeric; text: "$INFO[Player.SeekNumeric(hh:mm:ss)]"; interval: 100 }
    }

    // As Kodi writes Player.SeekOffset: -00:30, +01:02:00.
    function stepText(seconds) {
        const s = Math.abs(seconds)
        const pad = n => (n < 10 ? "0" : "") + n
        const ms = pad(Math.floor(s / 60) % 60) + ":" + pad(s % 60)
        return (seconds < 0 ? "-" : "+") + (s >= 3600 ? pad(Math.floor(s / 3600)) + ":" + ms : ms)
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
            // nothing while hidden, so a start does not reach them
            seekNote: !dialog.shown ? ""
                      : dialog.player.seekStep !== 0
                      ? Kodi.localize(773) + "  " + dialog.stepText(dialog.player.seekStep)
                      : seekOffset.value !== "" && seekDone.value ? Kodi.localize(773) + "  " + seekOffset.value
                      : ""
            tempoNote: dialog.shown && dialog.player.speed === 1 && dialog.player.tempo !== 1
                       ? Kodi.localize(31142) + ": " + dialog.player.tempo.toFixed(2) : ""
            typedTime: seekNumeric.value
            Binding {
                target: SubtitleRoom
                property: "seekBar"
                value: dialog.shown ? panel.y + panel.coverTop - 16 : -1
            }
        }
    }
}

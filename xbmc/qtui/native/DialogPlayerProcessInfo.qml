/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// Kodi's player information (CGUIDialogPlayerProcessInfo), a panel at the
// foot of the playing picture. With YBLOD's enhanced information
// (DV.Enhanced, dvbridge.enhancedinfo) it is one view in columns: video,
// audio, Dolby Vision and its metadata when the title has it, rendering and
// the system. Without it, the skin's pages, the page being
// Window(Home).Property(PlayerInfoDialogFocus), which the skin's buttons
// set when they take the focus; Left and Right move that focus.
//
// Values are taken twice a second, all at once, so the panel is still
// between those moments however often Kodi's figures change.
FocusScope {
    id: dialog

    property bool open
    property bool busy
    property bool keepAlive: true

    width: 1920
    height: 1080
    focus: true

    WindowProperty { id: enhanced; window: "playerprocessinfo"; name: "DV.Enhanced" }
    WindowProperty { id: page; window: "home"; name: "PlayerInfoDialogFocus" }
    InfoBool { id: liveTv; expression: "VideoPlayer.Content(livetv)" }

    readonly property bool paged: enhanced.value !== "true"
    readonly property var pageIds: liveTv.value ? [5551, 5552, 5553, 5554] : [5552, 5553, 5554]
    readonly property int pageId: page.value !== "" ? Number(page.value) : 5553
    readonly property var pageButtons: ({ 5551: pvrButton, 5552: mediaButton,
                                          5553: playerButton, 5554: systemButton })
    ControlState { id: pvrButton; controlId: 5551 }
    ControlState { id: mediaButton; controlId: 5552 }
    ControlState { id: playerButton; controlId: 5553 }
    ControlState { id: systemButton; controlId: 5554 }

    signal hold()
    Timer {
        interval: 500
        repeat: true
        running: dialog.open
        onTriggered: dialog.hold()
    }

    property real appear: 0
    onOpenChanged: {
        busy = true
        if (open) {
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
        duration: Style.quick
        easing.type: Easing.OutCubic
        onFinished: dialog.busy = false
    }
    NumberAnimation {
        id: leaving
        target: dialog
        property: "appear"
        to: 0
        duration: 120
        easing.type: Easing.InCubic
        onFinished: dialog.busy = false
    }

    function prop(name) {
        return "$INFO[Window(playerprocessinfo).Property(" + name + ")]"
    }
    readonly property string hasAudio: "Integer.IsGreater(VideoPlayer.AudioStreamCount,0)"
    readonly property string dvTitle: "String.IsEqual(VideoPlayer.HdrType,dolbyvision)"
    readonly property string subtitlesOn: "VideoPlayer.HasSubtitles + VideoPlayer.SubtitlesEnabled"

    // A section is { title, rows }; a row is { label, info, when, bar }: the
    // Kodi label shown, the condition it needs, and whether its value, a
    // percentage, is also drawn as a bar. A row with no value or "N/A" is
    // left out, and a section with no rows.
    readonly property var enhancedVideo: [{
        title: "VIDEO",
        rows: [
            { label: "Format", info: "$VAR[DVSourceFormat]" },
            { label: "Display output", info: prop("DV.Display") },
            { label: "Video stream", info: "$INFO[Player.Process(videowidth)]$INFO[Player.Process(videoheight),x]$INFO[Player.Process(videofps), / , fps]" },
            { label: "Decoder", info: "$INFO[Player.Process(videodecoder)]" },
            { label: "Pixel format", info: prop("DV.SourcePixelFormat") },
            { label: "Source bit depth", info: prop("DV.SourceBits") },
            { label: "Aspect ratio", info: "$INFO[Player.Process(videodar)]" },
            { label: "Video bitrate", info: "$INFO[Player.Process(videolivebitrate)]" },
            { label: "Playback time", info: "$INFO[Player.Time]$INFO[Player.Duration, / ]" }
        ]
    }, {
        title: "HDR METADATA",
        rows: [
            { label: "Mastering max / min", info: prop("DV.SourceMastering") },
            { label: "MaxCLL / MaxFALL", info: prop("DV.SourceLight") }
        ]
    }]
    readonly property var enhancedAudio: [{
        title: "AUDIO",
        rows: [
            { label: "Track", info: "No audio track", when: "!" + hasAudio },
            { label: "Codec", info: "$INFO[Player.Process(audiodecoder)]", when: hasAudio },
            { label: "Resolution", info: "$INFO[Player.Process(audiobitspersample),, bit]$INFO[Player.Process(audiosamplerate), / , Hz]", when: hasAudio },
            { label: "Source channels", info: "$INFO[Player.Process(audiochannels)]", when: hasAudio },
            { label: "Output", info: "$VAR[DVAudioOutput]", when: hasAudio },
            { label: "Bitrate", info: "$INFO[Player.Process(audiolivebitrate)]", when: hasAudio },
            { label: "Language", info: "$INFO[VideoPlayer.AudioLanguage]", when: hasAudio },
            { label: "Subtitles", info: "$VAR[DVSubtitleLanguage]" }
        ]
    }, {
        title: "OUTPUT",
        rows: [
            { label: "Precision", info: prop("DV.Precision") },
            { label: "FEL reconstructed", info: prop("DV.FEL"), when: dvTitle }
        ]
    }]
    readonly property var enhancedDolbyVision: [{
        title: "DOLBY VISION",
        rows: [
            { label: "Profile", info: prop("DV.Profile") },
            { label: "Level", info: prop("DV.Level") },
            { label: "Version", info: prop("DV.Version") },
            { label: "CM metadata", info: prop("DV.CM") },
            { label: "RPU", info: prop("DV.RPU") },
            { label: "Base layer", info: prop("DV.BL") },
            { label: "Enhancement layer", info: prop("DV.EL") }
        ]
    }, {
        title: "RPU METADATA",
        rows: [
            { label: "Max / min", info: prop("DV.Mastering") },
            { label: "CLL / FALL", info: prop("DV.CLL") },
            { label: "L1 PQ", info: prop("DV.L1PQ") },
            { label: "L1 nits", info: prop("DV.L1Nits") },
            { label: "L5 L/R/T/B", info: prop("DV.L5") }
        ]
    }]
    readonly property var enhancedSystem: [{
        title: "RENDERING & SYSTEM",
        rows: [
            { label: "GPU render (Kodi)", info: prop("DV.GPURender"), bar: true,
              when: "String.IsEqual(Window(playerprocessinfo).Property(DV.GPUAvailable),true)" },
            { label: "CPU", info: prop("DV.CPU") },
            { label: "Temperature", info: "$INFO[System.CPUTemperature]" },
            { label: "Memory", info: "$INFO[System.Memory(used.percent)]" },
            { label: "Drop / skip", info: prop("DV.DroppedSkipped") },
            { label: "Player cache", info: "$INFO[Player.CacheLevel,, %]" },
            { label: "Video queue / data", info: "$INFO[Player.Process(videoqueuelevel),, %]$INFO[Player.Process(videoqueuedatalevel), / , %]" },
            { label: "Audio queue / data", info: "$INFO[Player.Process(audioqueuelevel),, %]$INFO[Player.Process(audioqueuedatalevel), / , %]", when: hasAudio }
        ]
    }]

    function localized(id) {
        return Kodi.localize(id)
    }
    readonly property var pages: ({
        5551: [[{ rows: [
            { label: localized(19099), info: "$INFO[PVR.ActStreamServiceName]" },
            { label: localized(19101), info: "$INFO[PVR.ActStreamProviderName]" },
            { label: localized(19012), info: "$INFO[PVR.ActStreamClient]" },
            { label: localized(19006), info: "$INFO[PVR.ActStreamDevice]" },
            { label: localized(19007), info: "$INFO[PVR.ActStreamStatus]" },
            { label: localized(19015), info: "$INFO[PVR.ActStreamEncryptionName]" }
        ] }], [{ rows: [
            { label: localized(19010), info: "$INFO[PVR.ActStreamBer]" },
            { label: localized(19011), info: "$INFO[PVR.ActStreamUnc]" },
            { label: localized(19100), info: "$INFO[PVR.ActStreamMux]" },
            { label: localized(19008), info: "$INFO[PVR.ActStreamSignal]", bar: true },
            { label: localized(19009), info: "$INFO[PVR.ActStreamSNR]", bar: true }
        ] }]],
        5552: [[{ rows: [
            { label: localized(31600), info: "$VAR[VideoCodecVar]" },
            { label: localized(31601), info: "$INFO[VideoPlayer.VideoResolution]$VAR[VideoResolutionTypeVar, ]" },
            { label: localized(20474), info: "$VAR[VideoHDRTypeVar]$INFO[VideoPlayer.HdrDetail, P]", when: "!String.IsEmpty(VideoPlayer.HdrType)" },
            { label: localized(31602), info: "$INFO[VideoPlayer.VideoAspect,,:1]" },
            { label: localized(31603), info: "$INFO[VideoPlayer.VideoBitrate,, kb/s]" }
        ] }], [{ rows: [
            { label: localized(31604), info: "$VAR[AudioCodecVar]", when: "!String.IsEmpty(VideoPlayer.AudioCodec)" },
            { label: localized(31605), info: "$INFO[VideoPlayer.AudioChannels]" },
            { label: localized(31606), info: "$INFO[VideoPlayer.AudioBitrate,, kb/s]" },
            { label: localized(21447), info: "$INFO[VideoPlayer.AudioLanguage]" }
        ] }], [{ rows: [
            { label: localized(31614), info: "$INFO[VideoPlayer.SubtitleCodec]", when: subtitlesOn },
            { label: localized(31615), info: "$INFO[VideoPlayer.SubtitlesLanguage]", when: subtitlesOn }
        ] }]],
        5553: [[{ rows: [
            { label: localized(31139), info: "$INFO[Player.Process(videodecoder)]$VAR[VideoHWDecoder, (,)]" },
            { label: localized(31140), info: "$INFO[Player.Process(pixformat)]" },
            { label: localized(16038), info: "$INFO[Player.Process(deintmethod)]" },
            { label: localized(38031), info: "$INFO[Player.Process(videowidth),,x]$INFO[Player.Process(videoheight)]$INFO[Player.Process(videoscantype)]$INFO[Player.Process(videodar),$COMMA , AR]$INFO[Player.Process(videofps),$COMMA , FPS]" },
            { label: localized(31598), info: "$INFO[Player.CacheLevel,,%]" }
        ] }], [{ rows: [
            { label: localized(31599), info: "$INFO[Player.Process(audiodecoder)]" },
            { label: localized(31605), info: "$INFO[Player.Process(audiochannels)]" },
            { label: localized(460), info: "$INFO[Player.Process(audiobitspersample),, bits]$INFO[Player.Process(audiosamplerate),$COMMA , Hz]" }
        ] }], [{ rows: [
            { label: localized(31613), info: "$INFO[Player.Process(subtitledecoder)]", when: subtitlesOn }
        ] }]],
        5554: [[{ rows: [
            { label: localized(31607), info: "$INFO[System.ScreenResolution]" },
            { label: localized(31608), info: "$INFO[System.FPS,, fps]" },
            { label: localized(31609), info: "$INFO[System.CpuUsage]", when: "System.SupportsCPUUsage" },
            { label: localized(31030), info: "$INFO[System.Memory(used.percent)]" },
            { label: localized(22011).replace(/:$/, ""), info: "$INFO[System.CPUTemperature]" }
        ] }]]
    })

    InfoBool { id: dolbyVision; expression: dialog.dvTitle }
    readonly property var columns: paged ? (pages[pageId] || [])
                                         : dolbyVision.value
                                           ? [enhancedVideo, enhancedAudio, enhancedDolbyVision, enhancedSystem]
                                           : [enhancedVideo, enhancedAudio, enhancedSystem]

    component Value: Item {
        id: row

        required property var spec
        readonly property bool shown: on && text !== "" && text !== "N/A"
        property bool on: cond.value
        property string text: Style.plainLabel(live.value).trim()

        width: parent.width
        height: shown ? (spec.bar ? 40 : 30) : 0
        visible: shown

        InfoLabel { id: live; text: row.spec.info; interval: 500 }
        InfoBool { id: cond; expression: row.spec.when || "true" }
        Connections {
            target: dialog
            function onHold() {
                row.on = cond.value
                row.text = Style.plainLabel(live.value).trim()
            }
        }

        Text {
            id: name
            width: parent.width - shownValue.width - 12
            height: 30
            verticalAlignment: Text.AlignVCenter
            text: row.spec.label
            elide: Text.ElideRight
            font.family: Style.font
            font.pixelSize: 21
            color: Style.dimText
        }
        Text {
            id: shownValue
            anchors.right: parent.right
            width: Math.min(implicitWidth, parent.width - 120)
            height: 30
            verticalAlignment: Text.AlignVCenter
            horizontalAlignment: Text.AlignRight
            text: row.text
            elide: Text.ElideRight
            font.family: Style.font
            font.pixelSize: 21
            color: Style.text
        }
        Rectangle {
            visible: !!row.spec.bar
            y: 31
            width: parent.width
            height: 4
            color: "#33ffffff"
            Rectangle {
                width: parent.width * Math.max(0, Math.min(parseFloat(row.text) || 0, 100)) / 100
                height: parent.height
                color: Style.accent
            }
        }
    }

    Item {
        id: panel

        readonly property real pad: 28
        readonly property real headerHeight: 76

        x: 40
        width: dialog.width - 80
        height: headerHeight + body.height + pad
        y: dialog.height - 40 - height + (1 - dialog.appear) * 24
        opacity: dialog.appear

        Rectangle {
            anchors.fill: parent
            color: "#e6101418"
        }

        // heading: the pages, or the enhanced view's title and how the picture is played
        Row {
            visible: dialog.paged
            x: panel.pad
            height: panel.headerHeight
            spacing: 36
            Repeater {
                model: dialog.pageIds
                Text {
                    required property int modelData
                    readonly property bool current: modelData === dialog.pageId
                    height: panel.headerHeight
                    verticalAlignment: Text.AlignVCenter
                    text: Kodi.localize({ 5551: 31137, 5552: 31610, 5553: 31138, 5554: 31611 }[modelData])
                    font.family: Style.font
                    font.pixelSize: 28
                    color: current ? Style.text : Style.dimText
                    Rectangle {
                        visible: parent.current
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 12
                        width: parent.width
                        height: 3
                        color: Style.accent
                    }
                }
            }
        }
        Text {
            visible: !dialog.paged
            x: panel.pad
            height: panel.headerHeight
            verticalAlignment: Text.AlignVCenter
            text: Kodi.localize(40818)
            font.family: Style.font
            font.pixelSize: 30
            color: Style.text
        }
        Loader {
            active: !dialog.paged && (dialog.open || dialog.busy)
            anchors.right: parent.right
            anchors.rightMargin: panel.pad
            width: panel.width * 0.6
            y: (panel.headerHeight - height) / 2
            sourceComponent: Column {
                Value { id: mode; spec: ({ label: "", info: "$VAR[DVPanelMode]" }); visible: false }
                Value { id: signal; spec: ({ label: "", info: dialog.prop("DV.Transport") }); visible: false }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignRight
                    text: mode.text
                    elide: Text.ElideRight
                    font.family: Style.font
                    font.pixelSize: 22
                    color: Style.accent
                }
                Text {
                    width: parent.width
                    visible: signal.shown
                    horizontalAlignment: Text.AlignRight
                    text: signal.text
                    elide: Text.ElideRight
                    font.family: Style.font
                    font.pixelSize: 19
                    color: Style.dimText
                }
            }
        }
        Rectangle {
            x: panel.pad
            y: panel.headerHeight - 1
            width: panel.width - 2 * panel.pad
            height: 1
            color: "#28ffffff"
        }

        Loader {
            id: body
            active: dialog.open || dialog.busy
            x: panel.pad
            y: panel.headerHeight + 12
            width: panel.width - 2 * panel.pad
            sourceComponent: Row {
                id: grid
                readonly property int slots: dialog.paged ? 3 : dialog.columns.length
                spacing: 48
                width: body.width
                Repeater {
                    model: dialog.columns
                    Column {
                        required property var modelData
                        width: (grid.width - (grid.slots - 1) * grid.spacing) / grid.slots
                        Repeater {
                            model: parent.modelData
                            Column {
                                id: section
                                required property var modelData
                                required property int index
                                width: parent.width
                                Item {
                                    width: parent.width
                                    height: section.modelData.title && rows.height > 0 ? (section.index > 0 ? 52 : 36) : 0
                                    visible: height > 0
                                    Text {
                                        anchors.bottom: parent.bottom
                                        anchors.bottomMargin: 6
                                        text: section.modelData.title || ""
                                        font.family: Style.boldFont
                                        font.pixelSize: 17
                                        font.letterSpacing: 1.5
                                        color: Style.accent
                                    }
                                }
                                Column {
                                    id: rows
                                    width: parent.width
                                    Repeater {
                                        model: section.modelData.rows
                                        Value { required property var modelData; spec: modelData }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    Keys.onPressed: event => {
        if (!open) {
            event.accepted = event.key !== Qt.Key_Back
            return
        }
        if (!paged) {
            event.accepted = false
            return
        }
        switch (event.key) {
        case Qt.Key_Left:
        case Qt.Key_Right: {
            const at = pageIds.indexOf(pageId)
            const next = pageIds[Math.max(0, Math.min(at + (event.key === Qt.Key_Left ? -1 : 1),
                                                      pageIds.length - 1))]
            if (next !== pageId)
                pageButtons[next].act("noop")
            event.accepted = true
            break
        }
        case Qt.Key_Up:
        case Qt.Key_Down:
            // the skin's buttons close it on Up and Down
            Kodi.execute("Dialog.Close(playerprocessinfo)")
            event.accepted = true
            break
        default:
            event.accepted = false
        }
    }
}

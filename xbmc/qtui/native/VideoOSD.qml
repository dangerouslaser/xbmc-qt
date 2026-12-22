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

// The video OSD, for films, episodes and live TV, but for recordings,
// which keep the converted one. CGUIDialogVideoOSD stays its controller: Kodi opens and
// closes it (Back, the OSD key, the DVD menu) and closes its settings
// dialogs with it. This draws it and plays the player through Kodi.player,
// whose commands Kodi applies on its main loop; the dialogs it opens (audio,
// subtitle and video settings, bookmarks, process info) are opened by
// built-ins and stay converted, and give the keys back to it when they
// close.
FocusScope {
    id: osd

    property bool open
    property bool busy
    // Hidden, not destroyed, when the window closes.
    property bool keepAlive: true

    readonly property var player: Kodi.player

    width: 1920
    height: 1080
    focus: true

    // Open and close transition, 0..1.
    property real appear: 0

    // the dialogs the skin hides its bar under, opened from the OSD or over it;
    // the subtitle settings are ours: the bar would sit over the subtitles being set
    InfoBool {
        id: standDown
        expression: "Window.IsVisible(SliderDialog) | Window.IsVisible(1110) | Window.IsVisible(osdaudiosettings) | Window.IsVisible(osdvideosettings) | Window.IsVisible(VideoBookmarks) | Window.IsVisible(playerprocessinfo) | Window.IsVisible(osdcmssettings) | Window.IsVisible(PVROSDChannels) | Window.IsVisible(pvrchannelguide)"
                    + " | Window.IsVisible(osdsubtitlesettings)"
    }
    readonly property bool shown: open && !standDown.value

    onOpenChanged: {
        if (open) {
            region = "buttons"
            button = buttons.indexOf(buttons.includes("play") && (live || player.canPause) ? "play" : "stop")
            picker = ""
            scrub = -1
            chaptersShown = false
        }
    }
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
        target: osd
        property: "appear"
        to: 1
        duration: Style.move
        easing.type: Easing.OutCubic
        onFinished: osd.busy = false
    }
    NumberAnimation {
        id: leaving
        target: osd
        property: "appear"
        to: 0
        duration: Style.quick
        easing.type: Easing.InCubic
        onFinished: osd.busy = false
    }

    // What has focus: "chapters" (or for live TV "channels"), "bar" or
    // "buttons", or nothing ("info") after a channel switch; `button` is the focused button, `picker` the stream list
    // open over one ("audio", "subtitle"), `chapterRow` the focused chapter,
    // `channelRow` the focused channel.
    property string region: "buttons"
    property int button: 0
    property string picker: ""
    property int pickerRow: 0
    property int chapterRow: 0
    property int channelRow: 0
    readonly property bool live: panel.live
    // The group the playing channel plays from: its directory.
    readonly property string channelGroup: {
        const path = player.live.channelPath || ""
        return path.substring(0, path.lastIndexOf("/") + 1)
    }
    readonly property Item channelStrip: channelLoader.item
    property bool channelsFast: false
    function openChannels() {
        const strip = channelStrip
        if (!strip || strip.channels.count === 0)
            return
        commitScrub()
        channelRow = Math.max(strip.playingRow, 0)
        region = "channels"
    }
    // A switch from the strip leaves the channel's information alone on screen,
    // where the seek bar shows it after a switch made with the OSD closed, for
    // as long as Kodi shows that (pvrmenu.displaychannelinfo); then the OSD
    // closes.
    readonly property int channelInfoSeconds: Kodi.settings.setting("pvrmenu.displaychannelinfo").value || 0
    property bool infoShown: false
    function switchChannel(row) {
        channelStrip.channels.play(row)
        if (channelInfoSeconds <= 0) {
            Kodi.execute("Dialog.Close(VideoOSD)")
            return
        }
        infoShown = player.showInfo
        region = "info"
        // in case Kodi's information never comes
        switchGuard.interval = (channelInfoSeconds + 5) * 1000
        switchGuard.restart()
    }
    function closeAfterSwitch() {
        switchGuard.stop()
        Kodi.execute("Dialog.Close(VideoOSD)")
    }
    Connections {
        target: osd.player
        function onShowInfoChanged() {
            if (osd.player.showInfo)
                osd.infoShown = true
            else if (osd.region === "info" && osd.infoShown)
                osd.closeAfterSwitch()
        }
    }
    Delay {
        id: switchGuard
        onTriggered: if (osd.region === "info") osd.closeAfterSwitch()
    }

    // Live TV can be paused and wound only in a timeshift buffer, or a stream that seeks.
    readonly property bool shifts: live && (player.canSeek || player.canPause)
    // The chapters have been shown since the OSD opened: kept to fade out.
    property bool chaptersShown: false

    // A seek being chosen on the bar, in ms, or -1; it is made once the keys
    // rest, or at once by Select.
    property real scrub: -1

    function stepScrub(direction) {
        const duration = player.duration
        if (scrub < 0)
            scrub = player.position
        // A press steps 10 s; held, the step grows with the hold, up to a
        // fortieth of the whole (a minute at least).
        const hold = Kodi.holdTime
        const cap = Math.max(60000, duration / 40)
        const step = hold > 0 ? Math.min(cap, 10000 * Math.pow(1.6, hold / 1000)) : 10000
        // live TV: within the timeshift buffer
        const first = live ? player.bufferStart : 0
        scrub = Math.min(Math.max(scrub + direction * step, first), duration > 0 ? duration : scrub + step)
        commit.restart()
    }
    function commitScrub() {
        commit.stop()
        if (scrub >= 0)
            player.seekTo(Math.round(scrub))
        scrub = -1
    }
    function skipChapter(direction) {
        const chapters = player.chapters
        if (chapters.length === 0)
            return false
        const at = panel.chapter
        // back to this chapter's start unless it has only just begun
        const back = at >= 0 && player.position - chapters[at].start > 3000 ? at : at - 1
        const index = direction > 0 ? at + 1 : back
        if (index >= 0 && index < chapters.length)
            player.playChapter(index)
        else if (direction < 0)
            player.seekTo(0)
        return true
    }
    Delay {
        id: commit
        interval: 900
        onTriggered: osd.commitScrub()
    }

    readonly property var fastSpeeds: [2, 4, 8, 16, 32]
    function faster(direction) {
        const speed = player.speed * direction
        const next = fastSpeeds.find(s => s > speed)
        player.setSpeed(direction * (next || 1))
    }

    // The buttons by key; what they show and do is below. Live TV's
    // previous and next change the channel, and it has only the buttons the
    // stream and the client can do.
    readonly property var transport: !live ? ["previous", "rewind", "play", "stop", "forward", "next"]
                                           : ["channeldown"].concat(shifts ? ["rewind", "play"] : [], ["stop"],
                                                                    shifts ? ["forward"] : [], ["channelup"],
                                                                    player.live.canRecord ? ["record"] : [])
    readonly property var tools: !live ? ["subtitle", "audio", "bookmarks", "settings", "info"]
                                       : ["channels", "guide"].concat(player.live.hasTeletext ? ["teletext"] : [],
                                                                      ["subtitle", "audio", "settings", "info"])
    readonly property var buttons: transport.concat(tools)
    onButtonsChanged: button = Math.min(button, buttons.length - 1)

    // The stream lists: Kodi's streams, the current one marked, then the
    // settings dialog for the rest.
    readonly property var pickerRows: {
        if (picker === "audio")
            return player.audioStreams.map(s => ({ label: streamLabel(s), detail: streamDetail(s),
                                                   current: s.id === player.audioStream,
                                                   run: () => player.setAudioStream(s.id) }))
                   .concat([{ label: Kodi.localize(13396), detail: "", current: false,
                              run: () => Kodi.execute("ActivateWindow(osdaudiosettings)") }])
        if (picker === "subtitle")
            return [{ label: Kodi.localize(351), detail: "", current: !player.subtitlesOn,
                      run: () => player.setSubtitle(-1) }]
                   .concat(player.subtitleStreams.map(s => ({ label: streamLabel(s), detail: streamDetail(s),
                                                             current: player.subtitlesOn && s.id === player.subtitleStream,
                                                             run: () => player.setSubtitle(s.id) })))
                   .concat([{ label: Kodi.localize(24133), detail: "", current: false,
                              run: () => Kodi.execute("ActivateWindow(osdsubtitlesettings)") }])
        return []
    }
    function streamLabel(stream) {
        return stream.language || stream.name || Kodi.localize(13205)
    }
    // The stream's name, then its codec, channels and flags where the name
    // does not already say them.
    function streamDetail(stream) {
        const channels = { 1: "1.0", 2: "2.0", 6: "5.1", 8: "7.1" }
        const name = stream.language && stream.name !== stream.language ? stream.name : ""
        const said = name.toLowerCase().split(/[\s()]+/)
        return [name, stream.codec.toUpperCase(), channels[stream.channels] || "",
                stream.forced ? Kodi.localize(39106) : "", stream.external ? Kodi.localize(21602) : ""]
               .filter((part, i) => part && (i === 0 || !said.includes(part.toLowerCase())))
               .join("  \u00b7  ")
    }
    function openPicker(kind) {
        picker = kind
        const rows = pickerRows
        pickerRow = Math.max(rows.findIndex(r => r.current), 0)
    }

    // The bottom of the video darkened under the panel, from just above the
    // panel where it rests; nothing above it holds any alpha, which on a
    // Dolby Vision picture the engine would blend.
    Rectangle {
        id: fade
        anchors.bottom: parent.bottom
        width: parent.width
        height: parent.height - (panel.y + panel.coverTop) + 30
        opacity: osd.appear
        visible: opacity > 0
        gradient: Gradient {
            GradientStop { position: 0; color: "#00000000" }
            GradientStop { position: 1 / fade.height; color: "#08000000" }
            GradientStop { position: 165 / fade.height; color: "#b3000000" }
            GradientStop { position: 1; color: "#eb000000" }
        }
    }
    Item {
        id: content
        x: 96
        y: 40 * (1 - osd.appear)
        width: parent.width - 192
        height: parent.height
        opacity: osd.appear
        visible: opacity > 0

        // The chapters' names stand on as much darkness as the title block,
        // from the top of the tiles over them.
        Rectangle {
            id: stripScrim
            readonly property real ramp: Math.max(strip.item ? strip.item.labelsTop : 0, 60)
            x: -content.x
            readonly property Loader strip: osd.live ? channelLoader : chapterLoader
            y: strip.y + (strip.item ? strip.item.labelsTop : 0) - ramp
            width: osd.width
            height: content.height - y
            opacity: strip.opacity
            visible: opacity > 0
            gradient: Gradient {
                GradientStop { position: 0; color: "#00000000" }
                GradientStop { position: stripScrim.ramp / stripScrim.height; color: "#80000000" }
                GradientStop { position: 1; color: "#80000000" }
            }
        }

        PlayerPanel {
            id: panel
            y: (osd.region === "info" ? content.height - 80 : transportRow.y - 36) - height
            Behavior on y { enabled: osd.region === "info"; NumberAnimation { duration: Style.move; easing.type: Easing.OutCubic } }
            // at rest, not where the arrival slide has it
            Binding {
                target: SubtitleRoom
                property: "osd"
                value: !osd.open ? -1
                       : osd.region === "chapters" ? chapterLoader.y - 16
                       : osd.region === "channels" ? channelLoader.y - 16
                       : panel.y + panel.coverTop - 16
            }
            width: parent.width
            following: osd.visible && osd.appear > 0
            // the focused chapter's start, while the chapters have focus
            scrubTarget: osd.region === "chapters" && osd.chapterRow < player.chapters.length
                         ? player.chapters[osd.chapterRow].start : osd.scrub
            barLit: osd.region === "bar"
            quiet: osd.picker !== ""
            cleared: osd.region === "chapters" || osd.region === "channels"
            // the focused tile says it
            targetNamed: osd.region !== "chapters"
        }

        // Over the bar, in place of the title and what it is.
        Loader {
            id: chapterLoader
            active: osd.chaptersShown
            width: parent.width
            // its bottom clear of the seek's callout over the bar
            y: panel.y + 186 - height
            height: item ? item.height : 0
            opacity: osd.region === "chapters" ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Style.quick } }
            sourceComponent: ChapterStrip {
                chapters: player.chapters
                current: panel.chapter
                focused: osd.chapterRow
                position: panel.position
                duration: player.duration
                bleed: content.x
                open: osd.open && osd.region === "chapters"
            }
        }

        // Over the bar, in place of the channel and what is on.
        Loader {
            id: channelLoader
            active: osd.live
            width: parent.width
            y: panel.y + 186 - height
            height: item ? item.height : 0
            opacity: osd.region === "channels" ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Style.quick } }
            sourceComponent: ChannelStrip {
                path: osd.channelGroup
                playing: player.live.channelPath || ""
                focused: osd.channelRow
                bleed: content.x
                open: osd.open
                fast: osd.channelsFast
            }
        }
        Row {
            id: transportRow
            // the captions under the buttons end 48 px above the bottom
            y: parent.height - 48 - 30 - 10 - 84
            opacity: osd.region === "info" ? 0 : 1
            Behavior on opacity { NumberAnimation { duration: Style.quick } }
            spacing: 18
            Repeater {
                id: transportButtons
                model: osd.transport
                OsdButton {
                    required property string modelData
                    required property int index
                    icon: osd.buttonIcon(modelData)
                    on: osd.buttonOn(modelData)
                    enabled: osd.buttonEnabled(modelData)
                    lit: osd.region === "buttons" && osd.button === index
                }
            }
        }
        Row {
            id: toolRow
            anchors.right: parent.right
            y: transportRow.y
            opacity: transportRow.opacity
            spacing: 18
            Repeater {
                id: toolButtons
                model: osd.tools
                OsdButton {
                    required property string modelData
                    required property int index
                    icon: osd.buttonIcon(modelData)
                    on: osd.buttonOn(modelData)
                    lit: osd.region === "buttons" && osd.button === osd.transport.length + index
                }
            }
        }

        // What the focused button does.
        Text {
            readonly property var focused: osd.region === "buttons" ? osd.buttons[osd.button] : null
            readonly property Item from: !focused ? null
                                         : osd.button < osd.transport.length ? transportButtons.itemAt(osd.button)
                                         : toolButtons.itemAt(osd.button - osd.transport.length)
            visible: from !== null && osd.picker === ""
            x: from ? Math.min(Math.max(from.mapToItem(content, 0, 0).x + from.width / 2 - implicitWidth / 2, 0),
                               content.width - implicitWidth) : 0
            y: transportRow.y + 84 + 10
            text: !focused ? "" : osd.buttonLabel(focused)
            font.family: Style.font
            font.pixelSize: 22
            color: Style.dimText
        }
    }

    readonly property bool playing: !player.paused && player.speed === 1
    function buttonIcon(key) {
        switch (key) {
        case "play": return playing ? "pause" : "play"
        case "channeldown": return "previous"
        case "channelup": return "next"
        case "subtitle": return "settings-subtitle"
        case "info": return "processinfo"
        }
        return key
    }
    function buttonOn(key) {
        return key === "subtitle" && player.subtitlesOn || key === "record" && player.live.recording
    }
    function buttonEnabled(key) {
        switch (key) {
        case "rewind":
        case "forward": return player.canSeek
        case "play": return live ? shifts : player.canPause
        }
        return true
    }
    function press(key) {
        switch (key) {
        case "previous": skipChapter(-1) || player.previous(); break
        case "next": skipChapter(1) || player.next(); break
        case "rewind": faster(-1); break
        case "forward": faster(1); break
        case "play": player.speed !== 1 && !player.paused ? player.setSpeed(1) : player.playPause(); break
        case "stop": player.stop(); break
        case "channeldown": Kodi.execute("Action(ChannelDown)"); break
        case "channelup": Kodi.execute("Action(ChannelUp)"); break
        case "record": Kodi.execute("PVR.ToggleRecordPlayingChannel"); break
        case "channels": Kodi.execute("Dialog.Close(VideoOSD)"); Kodi.execute("ActivateWindow(PVROSDChannels)"); break
        case "guide": Kodi.execute("Dialog.Close(VideoOSD)"); Kodi.execute("ActivateWindow(PVROSDGuide)"); break
        case "teletext": Kodi.execute("Dialog.Close(VideoOSD)"); Kodi.execute("ActivateWindow(Teletext)"); break
        case "subtitle":
        case "audio": openPicker(key); break
        case "bookmarks": Kodi.execute("ActivateWindow(videobookmarks)"); break
        case "settings": Kodi.execute("ActivateWindow(osdvideosettings)"); break
        case "info": Kodi.execute("ActivateWindow(playerprocessinfo)"); break
        }
    }

    // Captions for the tools; the player's own buttons are known by their icons.
    function buttonLabel(key) {
        switch (key) {
        case "subtitle": return Kodi.localize(287)
        case "audio": return Kodi.localize(292)
        case "bookmarks": return Kodi.localize(298)
        case "settings": return Kodi.localize(13395)
        case "info": return Kodi.localize(31597)
        case "channeldown": return Kodi.localize(19029) + " \u2212"
        case "channelup": return Kodi.localize(19029) + " +"
        case "record": return Kodi.localize(264)
        case "channels": return Kodi.localize(19019)
        case "guide": return Kodi.localize(19222)
        case "teletext": return Kodi.localize(31106)
        }
        return ""
    }

    // The stream list, over its button.
    Rectangle {
        id: pickerPanel
        readonly property Item from: osd.picker === "" ? null
                                     : toolButtons.itemAt(osd.tools.indexOf(osd.picker))
        visible: from !== null
        width: 560
        height: list.height + 24
        x: from ? Math.min(content.x + from.mapToItem(content, 0, 0).x + from.width - width, osd.width - 96 - width) : 0
        y: content.y + transportRow.y - height - 18
        color: Style.dialog
        opacity: osd.appear

        Column {
            id: list
            y: 12
            width: parent.width
            Repeater {
                model: osd.pickerRows
                Rectangle {
                    required property var modelData
                    required property int index
                    readonly property bool lit: index === osd.pickerRow
                    width: list.width
                    height: modelData.detail ? 76 : 60
                    color: lit ? Style.accent : "transparent"

                    Text {
                        x: 56
                        y: parent.modelData.detail ? 8 : (parent.height - height) / 2
                        width: parent.width - 80
                        text: parent.modelData.label
                        elide: Text.ElideRight
                        font.family: Style.font
                        font.pixelSize: 27
                        color: Style.text
                    }
                    Text {
                        x: 56
                        y: 42
                        width: parent.width - 80
                        visible: text !== ""
                        text: parent.modelData.detail
                        elide: Text.ElideRight
                        font.family: Style.font
                        font.pixelSize: 21
                        color: parent.lit ? Style.text : Style.dimText
                    }
                    // The one in use.
                    Rectangle {
                        x: 22
                        anchors.verticalCenter: parent.verticalCenter
                        width: 12
                        height: 12
                        radius: 6
                        visible: parent.modelData.current
                        color: parent.lit ? Style.text : Style.accent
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
        event.accepted = picker !== "" ? pickerKey(event.key)
                         : region === "chapters" ? chapterKey(event.key)
                         : region === "channels" ? channelKey(event)
                         : region === "bar" ? barKey(event.key)
                         : region === "info" ? infoKey(event.key)
                         : buttonKey(event.key)
    }

    // Back closes the OSD; any other key brings its controls back.
    function infoKey(key) {
        if (key === Qt.Key_Back)
            return false
        switchGuard.stop()
        region = "buttons"
        return true
    }

    function pickerKey(key) {
        const rows = pickerRows
        switch (key) {
        case Qt.Key_Up:
        case Qt.Key_Down:
            pickerRow = Math.min(Math.max(pickerRow + (key === Qt.Key_Down ? 1 : -1), 0), rows.length - 1)
            return true
        case Qt.Key_Return:
        case Qt.Key_Enter:
            if (pickerRow < rows.length)
                rows[pickerRow].run()
            picker = ""
            return true
        case Qt.Key_Back:
        case Qt.Key_Left:
        case Qt.Key_Right:
            picker = ""
            return true
        }
        return false
    }

    function barKey(key) {
        switch (key) {
        case Qt.Key_Left:
        case Qt.Key_Right:
            stepScrub(key === Qt.Key_Right ? 1 : -1)
            return true
        case Qt.Key_Return:
        case Qt.Key_Enter:
            if (scrub >= 0)
                commitScrub()
            else
                player.playPause()
            return true
        case Qt.Key_Down:
            commitScrub()
            region = "buttons"
            return true
        case Qt.Key_Up:
            if (live)
                openChannels()
            else if (player.chapters.length > 1) {
                commitScrub()
                chapterRow = Math.max(panel.chapter, 0)
                chaptersShown = true
                region = "chapters"
            }
            return true
        case Qt.Key_Back:
            if (scrub < 0)
                return false
            commit.stop()
            scrub = -1
            return true
        case Qt.Key_PageUp:
        case Qt.Key_PageDown:
            return skipChapter(key === Qt.Key_PageUp ? 1 : -1)
        }
        return false
    }

    function chapterKey(key) {
        switch (key) {
        case Qt.Key_Left:
        case Qt.Key_Right:
            chapterRow = Math.min(Math.max(chapterRow + (key === Qt.Key_Right ? 1 : -1), 0),
                                  player.chapters.length - 1)
            return true
        case Qt.Key_Return:
        case Qt.Key_Enter:
            player.playChapter(chapterRow)
            region = "bar"
            return true
        case Qt.Key_Down:
        case Qt.Key_Back:
            region = "bar"
            return true
        case Qt.Key_Up:
            return true
        }
        return false
    }

    // Channels a held Left or Right moves by: from 10 a second to 30 over
    // three seconds held, as the wall's rows.
    property int lastHold: 0
    property real heldChannels: 0
    function channelSteps(event) {
        const hold = Kodi.holdTime
        if (!event.isAutoRepeat || hold <= 100) {
            lastHold = hold
            heldChannels = 0
            return 1
        }
        channelsFast = true
        channelsRest.restart()
        const duration = Math.min(Math.max(0, hold - lastHold), 50)
        lastHold = hold
        heldChannels += duration * (0.01 + 0.02 * Math.min(1, (hold - 100) / 2900))
        const steps = Math.floor(heldChannels)
        heldChannels -= steps
        return steps
    }
    Delay {
        id: channelsRest
        interval: 250
        onTriggered: osd.channelsFast = false
    }
    function channelKey(event) {
        const strip = channelStrip
        switch (event.key) {
        case Qt.Key_Left:
        case Qt.Key_Right:
            if (strip)
                channelRow = Math.min(Math.max(channelRow + (event.key === Qt.Key_Right ? 1 : -1) * channelSteps(event), 0),
                                      strip.channels.count - 1)
            return true
        case Qt.Key_Return:
        case Qt.Key_Enter:
            if (strip && channelRow !== strip.playingRow) {
                switchChannel(channelRow)
                return true
            }
            region = player.canSeek && player.duration > 0 ? "bar" : "buttons"
            return true
        case Qt.Key_Down:
        case Qt.Key_Back:
            region = player.canSeek && player.duration > 0 ? "bar" : "buttons"
            return true
        case Qt.Key_Up:
            return true
        }
        return false
    }

    function buttonKey(key) {
        switch (key) {
        case Qt.Key_Left:
        case Qt.Key_Right:
            button = Math.min(Math.max(button + (key === Qt.Key_Right ? 1 : -1), 0), buttons.length - 1)
            return true
        case Qt.Key_Up:
            if (player.canSeek && player.duration > 0)
                region = "bar"
            else if (live)
                openChannels()
            return true
        case Qt.Key_Down:
            return true
        case Qt.Key_Return:
        case Qt.Key_Enter:
            if (buttonEnabled(buttons[button]))
                press(buttons[button])
            return true
        case Qt.Key_PageUp:
        case Qt.Key_PageDown:
            return skipChapter(key === Qt.Key_PageUp ? 1 : -1)
        }
        return false
    }
}

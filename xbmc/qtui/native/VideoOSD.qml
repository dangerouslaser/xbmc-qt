import QtQuick
import Kodi

// The video OSD. CGUIDialogVideoOSD stays its controller: Kodi opens and
// closes it (Back, the OSD key, the DVD menu) and closes its settings
// dialogs with it. This draws it and plays the player through Kodi.player,
// whose commands Kodi applies on its main loop; the dialogs it opens (audio,
// subtitle and video settings, bookmarks, process info) are opened by
// built-ins and stay converted.
FocusScope {
    id: osd

    property bool open
    property bool busy
    // Hidden, not destroyed, when the window closes.
    property bool keepAlive: true

    readonly property var player: Kodi.player
    readonly property bool live: player.isLive

    width: 1920
    height: 1080
    focus: true

    // Open and close transition, 0..1.
    property real appear: 0

    onOpenChanged: {
        busy = true
        if (open) {
            region = "buttons"
            button = buttons.indexOf(player.canPause ? "play" : "stop")
            picker = ""
            scrub = -1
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

    // What has focus: "bar" or "buttons"; `button` is the focused button,
    // `picker` the stream list open over one ("audio", "subtitle").
    property string region: "buttons"
    property int button: 0
    property string picker: ""
    property int pickerRow: 0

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
        scrub = Math.min(Math.max(scrub + direction * step, 0), duration > 0 ? duration : scrub + step)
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

    // The buttons by key; what they show and do is below, so the rows are
    // made again only when a live programme's buttons come or go.
    readonly property var transport: ["previous", "rewind", "play", "stop", "forward", "next"]
                                     .concat(live && player.live.canRecord ? ["record"] : [])
    readonly property var tools: (live ? ["channels", "guide"] : [])
                                 .concat(["subtitle", "audio", "bookmarks", "settings", "info"])
    readonly property var buttons: transport.concat(tools)

    // The stream lists: Kodi's streams, the current one marked, then the
    // settings dialog for the rest.
    readonly property var pickerRows: {
        if (picker === "audio")
            return player.audioStreams.map(s => ({ label: streamLabel(s), detail: streamDetail(s),
                                                   current: s.id === player.audioStream,
                                                   run: () => player.setAudioStream(s.id) }))
                   .concat([{ label: "Audio settings\u2026", detail: "", current: false,
                              run: () => Kodi.execute("ActivateWindow(osdaudiosettings)") }])
        if (picker === "subtitle")
            return [{ label: "Off", detail: "", current: !player.subtitlesOn,
                      run: () => player.setSubtitle(-1) }]
                   .concat(player.subtitleStreams.map(s => ({ label: streamLabel(s), detail: streamDetail(s),
                                                             current: player.subtitlesOn && s.id === player.subtitleStream,
                                                             run: () => player.setSubtitle(s.id) })))
                   .concat([{ label: "Subtitle settings\u2026", detail: "", current: false,
                              run: () => Kodi.execute("ActivateWindow(osdsubtitlesettings)") }])
        return []
    }
    function streamLabel(stream) {
        return stream.language || stream.name || "Unknown"
    }
    function streamDetail(stream) {
        const channels = { 1: "mono", 2: "stereo", 6: "5.1", 8: "7.1" }
        return [stream.language && stream.name !== stream.language ? stream.name : "",
                stream.codec.toUpperCase(), channels[stream.channels] || "",
                stream.forced ? "forced" : "", stream.external ? "external" : ""]
               .filter((part, i, parts) => part && parts.findIndex(p => p.toLowerCase() === part.toLowerCase()) === i)
               .join("  \u00b7  ")
    }
    function openPicker(kind) {
        picker = kind
        const rows = pickerRows
        pickerRow = Math.max(rows.findIndex(r => r.current), 0)
    }

    // The bottom of the video darkened under the panel, the top under the clock.
    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 620
        opacity: osd.appear
        gradient: Gradient {
            GradientStop { position: 0; color: "#00000000" }
            GradientStop { position: 0.45; color: "#b3000000" }
            GradientStop { position: 1; color: "#eb000000" }
        }
    }
    Rectangle {
        width: parent.width
        height: 220
        opacity: osd.appear
        gradient: Gradient {
            GradientStop { position: 0; color: "#99000000" }
            GradientStop { position: 1; color: "#00000000" }
        }
    }

    Text {
        anchors.right: parent.right
        anchors.rightMargin: 96
        y: 48
        opacity: osd.appear
        text: Kodi.clock.time
        font.family: Style.font
        font.pixelSize: 44
        color: Style.text
    }

    Item {
        id: content
        x: 96
        y: 40 * (1 - osd.appear)
        width: parent.width - 192
        height: parent.height
        opacity: osd.appear

        PlayerPanel {
            id: panel
            y: parent.height - 172 - height
            width: parent.width
            following: osd.visible && osd.appear > 0
            scrubTarget: osd.scrub
            barLit: osd.region === "bar"
        }

        Row {
            id: transportRow
            y: parent.height - 136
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
        case "subtitle": return "settings-subtitle"
        case "audio": return "streams"
        case "info": return "information"
        }
        return key
    }
    function buttonOn(key) {
        return key === "subtitle" ? player.subtitlesOn : key === "record" ? !!player.live.recording : false
    }
    function buttonEnabled(key) {
        switch (key) {
        case "rewind":
        case "forward": return player.canSeek
        case "play": return player.canPause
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
        case "record": Kodi.execute("PlayerControl(Record)"); break
        case "channels": Kodi.execute("ActivateWindow(pvrosdchannels)"); break
        case "guide": Kodi.execute("ActivateWindow(pvrchannelguide)"); break
        case "subtitle":
        case "audio": openPicker(key); break
        case "bookmarks": Kodi.execute("ActivateWindow(videobookmarks)"); break
        case "settings": Kodi.execute("ActivateWindow(osdvideosettings)"); break
        case "info": Kodi.execute("ActivateWindow(playerprocessinfo)"); break
        }
    }

    function buttonLabel(key) {
        switch (key) {
        case "previous": return player.chapters.length > 0 ? "Previous chapter" : "Previous"
        case "next": return player.chapters.length > 0 ? "Next chapter" : "Next"
        case "rewind": return "Rewind"
        case "forward": return "Fast forward"
        case "play": return playing ? "Pause" : "Play"
        case "stop": return "Stop"
        case "record": return "Record"
        case "channels": return "Channels"
        case "guide": return "Guide"
        case "subtitle": return "Subtitles"
        case "audio": return "Audio"
        case "bookmarks": return "Bookmarks"
        case "settings": return "Video settings"
        case "info": return "Player info"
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
                         : region === "bar" ? barKey(event.key)
                         : buttonKey(event.key)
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

    function buttonKey(key) {
        switch (key) {
        case Qt.Key_Left:
        case Qt.Key_Right:
            button = Math.min(Math.max(button + (key === Qt.Key_Right ? 1 : -1), 0), buttons.length - 1)
            return true
        case Qt.Key_Up:
            if (player.canSeek && player.duration > 0)
                region = "bar"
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

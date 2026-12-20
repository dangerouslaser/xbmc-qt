// qtui-when: !VideoPlayer.Content(LiveTV) + !PVR.IsPlayingRecording
import QtQuick
import Kodi

// The video OSD, but for live TV and recordings, which keep the converted
// one. CGUIDialogVideoOSD stays its controller: Kodi opens and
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

    onOpenChanged: {
        busy = true
        if (open) {
            region = "buttons"
            button = buttons.indexOf(player.canPause ? "play" : "stop")
            picker = ""
            scrub = -1
            chaptersShown = false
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

    // What has focus: "chapters", "bar" or "buttons"; `button` is the
    // focused button, `picker` the stream list open over one ("audio",
    // "subtitle"), `chapterRow` the focused chapter.
    property string region: "buttons"
    property int button: 0
    property string picker: ""
    property int pickerRow: 0
    property int chapterRow: 0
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

    // The buttons by key; what they show and do is below.
    readonly property var transport: ["previous", "rewind", "play", "stop", "forward", "next"]
    readonly property var tools: ["subtitle", "audio", "bookmarks", "settings", "info"]
    readonly property var buttons: transport.concat(tools)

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

    // The bottom of the video darkened under the panel.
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
    Item {
        id: content
        x: 96
        y: 40 * (1 - osd.appear)
        width: parent.width - 192
        height: parent.height
        opacity: osd.appear

        // The chapters' names stand on as much darkness as the title block.
        Rectangle {
            id: stripScrim
            readonly property real ramp: 220
            x: -content.x
            y: chapterLoader.y + (chapterLoader.item ? chapterLoader.item.labelsTop : 0) - ramp
            width: osd.width
            height: content.height - y
            opacity: chapterLoader.opacity
            visible: opacity > 0
            gradient: Gradient {
                GradientStop { position: 0; color: "#00000000" }
                GradientStop { position: stripScrim.ramp / stripScrim.height; color: "#80000000" }
                GradientStop { position: 1; color: "#80000000" }
            }
        }

        PlayerPanel {
            id: panel
            y: transportRow.y - 36 - height
            // at rest, not where the arrival slide has it
            Binding {
                target: SubtitleRoom
                property: "osd"
                value: !osd.open ? -1
                       : osd.region === "chapters" ? chapterLoader.y - 16
                       : panel.y + panel.coverTop - 16
            }
            width: parent.width
            following: osd.visible && osd.appear > 0
            // the focused chapter's start, while the chapters have focus
            scrubTarget: osd.region === "chapters" && osd.chapterRow < player.chapters.length
                         ? player.chapters[osd.chapterRow].start : osd.scrub
            barLit: osd.region === "bar"
            quiet: osd.picker !== ""
            cleared: osd.region === "chapters"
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

        Row {
            id: transportRow
            // the captions under the buttons end 48 px above the bottom
            y: parent.height - 48 - 30 - 10 - 84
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
        case "info": return "processinfo"
        }
        return key
    }
    function buttonOn(key) {
        return key === "subtitle" && player.subtitlesOn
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
            if (player.chapters.length > 1) {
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

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// qtui-when: !String.IsEqual(ListItem.DBType,musicvideo)
import QtQuick
import Kodi

// The information of a film, a show, a season, an episode or a set, or of
// a video outside the library: its poster (an episode's or a video's
// still), what it is, its plot and credits, what can be done with it, and
// its cast (a set's films) along the bottom. Kodi's
// dialog stays the controller: the item is its own, the cast its container
// 50 (WindowItems), and each action a click on the control it would click
// or the built-ins Estuary's buttons run. Opened over the native library,
// the focused poster flies in from it and back, and the library's backdrop
// carries on behind (Handoff); opened from anywhere else, it slides in over
// a backdrop of its own.
FocusScope {
    id: dialog

    property bool open
    property bool busy
    // Hidden, not destroyed, when the window closes; it lets go of its item
    // once its close transition is over.
    property bool keepAlive: true
    // Its key handler answers moves ahead of Kodi's main loop.
    readonly property bool earlyKeys: true

    width: 1920
    height: 1080
    focus: true

    WindowItems {
        id: shown
        active: dialog.open || dialog.started
    }
    WindowItems {
        id: castList
        control: 50
        active: (dialog.open || dialog.started) && dialog.stage >= 4
    }

    // The content is made over the first frames of the entrance, a part a
    // frame, as no frame may take long: 0 the poster and title, 1 the facts,
    // 2 the plot and credits, 3 the actions, 4 the cast.
    property int stage: 0
    FrameAnimation {
        running: dialog.started && dialog.stage < 4
        onTriggered: dialog.stage++
    }

    readonly property var item: shown.item
    // Listed by a trailer add-on: no trailer action.
    InfoBool {
        id: inTrailers
        expression: "String.StartsWith(Container.FolderPath,plugin://) + String.Contains(Container.FolderPath,trailer)"
    }
    readonly property bool ready: shown.count > 0
    readonly property string mediaType: item.mediaType || ""
    readonly property bool isSet: mediaType === "set"
    readonly property bool still: mediaType === "episode"
                                  || ["video", ""].includes(mediaType) && !!art.thumb && art.thumb !== art.poster
    readonly property var art: item.art || ({})
    readonly property string image: still ? art.thumb || art.landscape || art.fanart || ""
                                          : art.poster || art.thumb || ""
    readonly property string fanart: art.fanart || art.landscape || ""

    // Where the poster or still rests, and the text column beside it.
    readonly property rect box: still ? Qt.rect(96, 96, 480, 270) : Qt.rect(96, 96, 360, 540)
    readonly property real textX: box.x + box.width + 56
    readonly property real textRight: 1440
    readonly property rect textArea: Qt.rect(0, 0, textRight / width, (box.y + 560) / height)

    // The controls of Kodi's dialog whose state the actions follow.
    ControlState { id: refreshControl; controlId: 6 }
    ControlState { id: ratingControl; controlId: 7 }
    ControlState { id: artControl; controlId: 10 }

    // Entrance and exit: the content, 0..1; the poster from where the
    // library showed it (0) to its box (1).
    property real appear: 0
    property real travel: 1
    property bool started: false
    // The library's poster was handed over: it flies.
    property bool handed: false
    property rect from
    // Over the native library, whose backdrop shows through.
    property bool overLibrary: false
    property bool flyBack: false

    onOpenChanged: open ? begin() : end()
    // Kodi shows another item in the open dialog (a set's film)
    readonly property string itemKey: item.key
    onItemKeyChanged: if (started) {
        stage = 0
        home()
    }
    onReadyChanged: if (ready && open && !started) begin()
    onFanartChanged: if (started && handed) Handoff.fanart = fanart
    onTextAreaChanged: if (started) Handoff.textArea = textArea
    Component.onDestruction: {
        if (Handoff.covering)
            Handoff.giveBack()
        if (handed)
            Handoff.landed()
    }

    function begin() {
        // it shows nothing until the dialog's item is there
        if (!ready)
            return
        const again = started
        started = true
        stage = 0
        busy = true
        leaving.stop()
        overLibrary = Handoff.lends
        handed = Handoff.take(item.key)
        if (handed) {
            from = Handoff.rect
            Handoff.fanart = fanart
            Handoff.textArea = textArea
            if (!again)
                travel = 0
        } else {
            travel = 1
        }
        home()
        arrival.restart()
    }

    function home() {
        section = "actions"
        actions.litId = ""
        actions.currentIndex = 0
        if (castRow.item)
            castRow.item.currentIndex = 0
        panel = ""
    }

    function end() {
        arrival.stop()
        if (!started) {
            busy = false
            return
        }
        busy = true
        Handoff.giveBack()
        flyBack = handed && Handoff.key === item.key
        leaving.restart()
    }

    ParallelAnimation {
        id: arrival
        SequentialAnimation {
            // over the library, once its content is mostly gone
            PauseAnimation { duration: dialog.overLibrary ? 120 : 0 }
            NumberAnimation { target: dialog; property: "appear"; to: 1; duration: 320; easing.type: Easing.OutCubic }
        }
        NumberAnimation { target: dialog; property: "travel"; to: 1; duration: 440; easing.type: Easing.InOutCubic }
        onFinished: dialog.busy = false
    }

    ParallelAnimation {
        id: leaving
        NumberAnimation { target: dialog; property: "appear"; to: 0; duration: 220; easing.type: Easing.InCubic }
        NumberAnimation {
            target: dialog
            property: "travel"
            to: dialog.flyBack ? 0 : 1
            duration: dialog.flyBack ? 380 : 0
            easing.type: Easing.InOutCubic
        }
        onFinished: {
            dialog.stage = 0
            dialog.started = false
            if (dialog.handed) {
                Handoff.landed()
                dialog.handed = false
            }
            dialog.busy = false
        }
    }

    // What has focus: "plot", "actions" or "cast"; and an open panel:
    // "plot" (all of it), "details" (its streams) or "fanart".
    property string section: "actions"
    property string panel: ""

    // Opened from anywhere but the library: a backdrop of its own.
    Loader {
        anchors.fill: parent
        active: dialog.started && !dialog.overLibrary && dialog.stage >= 1
        opacity: dialog.appear
        sourceComponent: Backdrop {
            fanart: dialog.fanart
            textArea: dialog.textArea
        }
    }

    // "Show fanart": the fanart alone, the whole screen.
    Image {
        anchors.fill: parent
        opacity: dialog.panel === "fanart" ? 1 : 0
        visible: opacity > 0
        fillMode: Image.PreserveAspectCrop
        sourceSize.height: height
        source: visible && dialog.fanart ? Kodi.image(dialog.fanart) : ""
        Behavior on opacity { NumberAnimation { duration: Style.move; easing.type: Easing.InOutSine } }
    }

    // Everything but the backdrop, faded for the fanart.
    Item {
        id: content
        anchors.fill: parent
        opacity: dialog.panel === "fanart" ? 0 : 1
        Behavior on opacity { NumberAnimation { duration: Style.move; easing.type: Easing.InOutSine } }

        // The poster or still: from where the library showed it, or sliding
        // in with the rest.
        Item {
            id: poster

            readonly property rect start: dialog.handed ? dialog.from : dialog.box
            readonly property real t: dialog.travel

            x: start.x + (dialog.box.x - start.x) * t + (dialog.handed ? 0 : -60 * (1 - dialog.appear))
            y: start.y + (dialog.box.y - start.y) * t
            width: start.width + (dialog.box.width - start.width) * t
            height: start.height + (dialog.box.height - start.height) * t
            opacity: dialog.handed ? 1 : dialog.appear
            visible: dialog.started

            Rectangle {
                anchors.fill: parent
                color: "#26ffffff"
            }
            // As the library decoded it: there at once, while the sharp one loads.
            Image {
                anchors.fill: parent
                visible: dialog.handed && sharp.status !== Image.Ready
                fillMode: Image.PreserveAspectCrop
                verticalAlignment: Image.AlignTop
                sourceSize: Handoff.sourceSize
                source: visible && Handoff.image ? Kodi.image(Handoff.image) : ""
            }
            Image {
                id: sharp
                anchors.fill: parent
                fillMode: Image.PreserveAspectCrop
                verticalAlignment: dialog.still ? Image.AlignVCenter : Image.AlignTop
                sourceSize: Qt.size(dialog.box.width, dialog.box.height)
                source: dialog.image ? Kodi.image(dialog.image) : ""
                opacity: status === Image.Ready ? 1 : 0
                Behavior on opacity {
                    enabled: !dialog.handed
                    NumberAnimation { duration: Style.quick }
                }
            }
            Image {
                anchors.centerIn: parent
                readonly property real size: Math.round(Math.min(parent.width, parent.height) * 0.34)
                width: size
                height: size
                visible: !dialog.image || sharp.status === Image.Error
                opacity: 0.55
                fillMode: Image.PreserveAspectFit
                sourceSize: Qt.size(128, 128)
                source: visible ? Kodi.image(Style.typeIcon(dialog.mediaType, dialog.art)) : ""
            }
            // how far through it is: a resume point, or the episodes or films watched
            Rectangle {
                anchors.bottom: parent.bottom
                height: 6
                width: parent.width * dialog.progress
                visible: dialog.progress > 0 && dialog.progress < 1
                color: Style.accent
            }
        }

        // What it is, its plot and credits.
        Column {
            id: textColumn

            x: dialog.textX
            y: dialog.box.y
            width: dialog.textRight - dialog.textX
            spacing: 12
            opacity: dialog.appear * (dialog.panel === "" ? 1 : 0)
            transform: Translate { y: 24 * (1 - dialog.appear) }
            Behavior on opacity { enabled: dialog.appear === 1; NumberAnimation { duration: Style.quick } }

            Text {
                id: overlineText
                width: parent.width
                visible: text !== ""
                text: dialog.overline
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 28
                color: Style.dimText
            }

            Item {
                id: titleBox
                width: parent.width
                height: logo.visible ? Math.min(130, logo.paintedHeight) : title.height

                Image {
                    id: logo
                    width: Math.min(560, parent.width)
                    height: 130
                    visible: dialog.logo !== "" && status === Image.Ready
                    fillMode: Image.PreserveAspectFit
                    horizontalAlignment: Image.AlignLeft
                    verticalAlignment: Image.AlignTop
                    sourceSize: Qt.size(560, 130)
                    source: dialog.logo ? Kodi.image(dialog.logo) : ""
                }
                Text {
                    id: title
                    width: parent.width
                    visible: !logo.visible
                    text: dialog.titleText
                    wrapMode: Text.WordWrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    font.family: Style.boldFont
                    font.bold: true
                    font.pixelSize: 58
                    lineHeight: 0.92
                    color: Style.text
                }
            }

            Row {
                id: factsRow
                height: 40
                spacing: 16
                visible: dialog.facts.length > 0
                Repeater {
                    model: dialog.facts
                    Row {
                        required property var modelData
                        required property int index
                        spacing: 16
                        anchors.verticalCenter: parent.verticalCenter
                        Rectangle {
                            visible: index > 0
                            anchors.verticalCenter: parent.verticalCenter
                            width: 5
                            height: 5
                            radius: 2.5
                            color: Style.dimText
                        }
                        Star {
                            visible: modelData.star === true
                            anchors.verticalCenter: parent.verticalCenter
                            size: 24
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.text
                            font.family: Style.font
                            font.pixelSize: 28
                            color: index === 0 ? Style.text : "#d8f0f0f0"
                        }
                    }
                }
            }

            Text {
                id: genreText
                width: parent.width
                visible: text !== ""
                text: dialog.stage >= 1 && (dialog.mediaType === "movie" || dialog.mediaType === "tvshow") ? dialog.item.genre || "" : ""
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 26
                color: Style.dimText
            }

            Text {
                id: taglineText
                width: parent.width
                visible: text !== ""
                text: dialog.stage >= 1 ? dialog.item.tagline || "" : ""
                elide: Text.ElideRight
                font.family: Style.font
                font.italic: true
                font.pixelSize: 27
                color: "#d8f0f0f0"
            }

            // Up from the actions; select shows all of it.
            Item {
                width: parent.width
                height: plot.height
                visible: plot.text !== ""

                Rectangle {
                    x: -14
                    y: -10
                    width: parent.width + 28
                    height: parent.height + 20
                    color: "transparent"
                    border.width: 3
                    border.color: Style.accent
                    visible: dialog.section === "plot"
                }
                Text {
                    id: plot
                    width: parent.width
                    text: dialog.stage >= 2 ? dialog.item.plot || "" : ""
                    wrapMode: Text.WordWrap
                    maximumLineCount: dialog.plotLines
                    elide: Text.ElideRight
                    font.family: Style.font
                    font.pixelSize: 28
                    lineHeight: 1.12
                    color: Style.text
                }
            }

            Grid {
                id: creditsGrid
                columns: 2
                columnSpacing: 20
                rowSpacing: 6
                visible: dialog.credits.length > 0
                Repeater {
                    model: dialog.credits.length * 2
                    Text {
                        required property int index
                        readonly property var credit: dialog.credits[Math.floor(index / 2)]
                        width: index % 2 === 0 ? implicitWidth : textColumn.width - 200
                        text: index % 2 === 0 ? credit.label : credit.value
                        elide: Text.ElideRight
                        font.family: Style.font
                        font.pixelSize: 25
                        color: index % 2 === 0 ? Style.dimText : "#d8f0f0f0"
                    }
                }
            }
        }

        // A panel in the text column's place: the whole plot, or the streams.
        Item {
            id: panelArea
            x: dialog.textX
            y: dialog.box.y
            width: dialog.textRight - dialog.textX
            height: 560
            opacity: dialog.panel === "plot" || dialog.panel === "details" ? dialog.appear : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Style.quick } }

            Text {
                id: panelTitle
                text: dialog.panel === "details" ? Kodi.localize(31124) : Kodi.localize(207)
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 40
                color: Style.text
            }

            Flickable {
                id: fullPlot
                y: panelTitle.height + 20
                width: parent.width
                height: parent.height - y
                visible: dialog.panel === "plot"
                clip: true
                contentHeight: fullPlotText.height
                interactive: false
                Behavior on contentY { NumberAnimation { duration: Style.quick; easing.type: Easing.OutCubic } }

                Text {
                    id: fullPlotText
                    width: parent.width
                    text: dialog.panel === "plot" ? dialog.item.plot || "" : ""
                    wrapMode: Text.WordWrap
                    font.family: Style.font
                    font.pixelSize: 28
                    lineHeight: 1.12
                    color: Style.text
                }
            }

            Column {
                y: panelTitle.height + 20
                width: parent.width
                spacing: 18
                visible: dialog.panel === "details"

                Repeater {
                    model: dialog.panel === "details" ? dialog.streamLines : []
                    Column {
                        required property var modelData
                        width: parent.width
                        spacing: 4
                        Text {
                            text: modelData.label
                            font.family: Style.font
                            font.pixelSize: 24
                            color: Style.dimText
                        }
                        Repeater {
                            model: modelData.lines
                            Text {
                                required property string modelData
                                width: parent.width
                                text: modelData
                                elide: Text.ElideRight
                                font.family: Style.font
                                font.pixelSize: 28
                                color: Style.text
                            }
                        }
                    }
                }
            }
        }

        // What can be done with it, as Estuary's dialog offers it.
        ListView {
            id: actions

            x: 96
            y: dialog.box.y + 580
            width: dialog.width - 192
            height: 76
            clip: true
            orientation: ListView.Horizontal
            spacing: 12
            interactive: false
            highlightFollowsCurrentItem: false
            visible: dialog.stage >= 3
            opacity: dialog.appear
            transform: Translate { y: 30 * (1 - dialog.appear) }
            model: actionModel
            onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
            // the button that was lit stays lit when the buttons change (a rating set)
            property string litId

            delegate: Rectangle {
                id: button
                required property string label
                required property string icon
                required property int index
                readonly property bool lit: dialog.section === "actions" && index === actions.currentIndex

                width: buttonRow.implicitWidth + 52
                height: 76
                color: lit ? Style.accent : "#cc101a1e"

                Row {
                    id: buttonRow
                    anchors.centerIn: parent
                    spacing: 14
                    Image {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 34
                        height: 34
                        visible: !!button.icon
                        fillMode: Image.PreserveAspectFit
                        sourceSize: Qt.size(34, 34)
                        source: visible ? Kodi.image(button.icon) : ""
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: button.label
                        font.family: Style.font
                        font.pixelSize: 27
                        color: Style.text
                    }
                }
            }
        }

        Text {
            x: 96
            y: castRow.y - 40
            visible: castList.count > 0
            opacity: dialog.appear
            text: Kodi.localize(dialog.isSet ? 20342 : 206)
            font.family: Style.font
            font.pixelSize: 26
            color: Style.dimText
        }

        // The cast, or a set's films: the picture, and under it the name in
        // up to two lines. Made by the incubator once the cast is there, so
        // that its first delegates are made over frames, not in one.
        Loader {
            id: castRow

            x: 96
            y: actions.y + actions.height + 56
            width: dialog.width - 96
            height: 242
            asynchronous: true
            active: dialog.stage >= 4 && castList.count > 0
            opacity: dialog.appear
            transform: Translate { y: 40 * (1 - dialog.appear) }

            sourceComponent: ListView {
                id: cast

                orientation: ListView.Horizontal
                spacing: 16
                interactive: false
                highlightFollowsCurrentItem: false
                cacheBuffer: 320
                model: castList
                onCurrentIndexChanged: glide.schedule()

                Glide {
                    id: glide
                    view: cast
                    before: 0
                    after: 96
                }

            delegate: Item {
                id: member

                required property int index
                required property string label
                required property string label2
                required property string title
                required property int year
                required property var art

                readonly property bool lit: dialog.section === "cast" && index === cast.currentIndex
                readonly property string image: dialog.isSet ? art.poster || art.thumb || "" : art.thumb || ""
                // ImageAdmission's, the nearest to focus first
                property bool admitted: false
                property var admittedFor
                readonly property real priority: Math.abs(index - cast.currentIndex)
                function admits() {
                    return admitted && (admittedFor === undefined || admittedFor === image)
                }
                onImageChanged: if (image) images.request(member)
                Component.onCompleted: if (image) images.request(member)
                Component.onDestruction: images.release(member)

                // A film's whole poster; an actor's photo from the top.
                width: dialog.isSet ? 120 : 140
                height: cast.height

                Item {
                    id: picture
                    width: parent.width
                    height: dialog.isSet ? 180 : 152

                    Rectangle {
                        anchors.fill: parent
                        color: "#26ffffff"
                    }
                    Image {
                        anchors.centerIn: parent
                        width: 64
                        height: 64
                        visible: !photo.visible
                        opacity: 0.5
                        sourceSize: Qt.size(64, 64)
                        source: visible ? Kodi.image(dialog.isSet ? "DefaultMovies.png" : "DefaultActor.png") : ""
                    }
                    Image {
                        id: photo
                        anchors.fill: parent
                        visible: status === Image.Ready
                        fillMode: Image.PreserveAspectCrop
                        verticalAlignment: Image.AlignTop
                        sourceSize: Qt.size(width, height)
                        source: member.image && member.admits() ? Kodi.image(member.image) : ""
                    }
                    Rectangle {
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        width: yearText.implicitWidth + 12
                        height: yearText.implicitHeight + 2
                        visible: dialog.isSet && member.year > 0
                        color: "#e6101418"
                        Text {
                            id: yearText
                            anchors.centerIn: parent
                            text: member.year > 0 ? String(member.year) : ""
                            font.family: Style.font
                            font.pixelSize: 17
                            color: Style.text
                        }
                    }
                }
                Rectangle {
                    anchors.top: picture.bottom
                    anchors.bottom: parent.bottom
                    width: parent.width
                    color: member.lit ? Style.accent : "#e6101418"

                    Column {
                        x: 7
                        y: 5
                        width: parent.width - 14
                        Text {
                            width: parent.width
                            text: dialog.isSet ? member.title || member.label : member.label
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                            horizontalAlignment: Text.AlignHCenter
                            font.family: Style.font
                            font.pixelSize: 20
                            lineHeight: 0.95
                            color: Style.text
                        }
                        Text {
                            width: parent.width
                            text: dialog.isSet ? "" : member.label2
                            visible: text !== ""
                            elide: Text.ElideRight
                            horizontalAlignment: Text.AlignHCenter
                            font.family: Style.font
                            font.pixelSize: 17
                            color: member.lit ? Style.text : Style.dimText
                        }
                    }
                }
                Rectangle {
                    anchors.fill: parent
                    color: "transparent"
                    border.width: 4
                    border.color: Style.accent
                    visible: member.lit
                }
            }
            }
        }
    }

    ImageAdmission {
        id: images
        limit: 4
    }

    // How far through it is, 0..1: its resume point, or how many of its
    // episodes or films are watched.
    readonly property real progress: item.resumePercent > 0 ? item.resumePercent / 100
                                     : item.totalEpisodes > 0 ? item.watchedEpisodes / item.totalEpisodes : 0

    readonly property string overline: mediaType === "episode" || mediaType === "season" ? item.tvShowTitle || "" : ""
    readonly property string titleText: mediaType === "season" ? Style.plainLabel(item.label || "")
                                        : item.title || item.label || ""
    // A film's, show's or set's logo stands for its title.
    readonly property string logo: mediaType === "movie" || mediaType === "tvshow" || mediaType === "set"
                                   ? art.clearlogo || "" : ""

    // As many lines of the plot as there is room for above the actions.
    FontMetrics {
        id: plotMetrics
        font: plot.font
    }
    readonly property int plotLines: {
        if (stage < 2)
            return 2
        const parts = [overlineText, titleBox, factsRow, genreText, taglineText, creditsGrid].filter(p => p.visible)
        const used = parts.reduce((sum, p) => sum + p.height, 0) + parts.length * textColumn.spacing
        const room = actions.y - 24 - textColumn.y - used
        return Math.max(2, Math.min(7, Math.floor(room / (plotMetrics.height * plot.lineHeight))))
    }

    function duration(seconds) {
        const minutes = Math.round(seconds / 60)
        if (minutes <= 0)
            return ""
        return minutes >= 60 ? Math.floor(minutes / 60) + " h " + (minutes % 60) + " min" : minutes + " min"
    }

    function count(n, singular, plural) {
        return n + " " + (n === 1 ? singular : plural)
    }

    // The facts line: { text, star }.
    readonly property var facts: {
        const it = item
        const out = []
        if (stage < 1)
            return out
        const add = (text, star) => { if (text) out.push({ text: String(text), star: !!star }) }
        const rating = it.rating > 0 ? Number(it.rating).toFixed(1) : ""
        switch (mediaType) {
        case "movie":
            add(it.year > 0 ? it.year : "")
            add(duration(it.duration))
            add(it.mpaa)
            add(rating, true)
            break
        case "tvshow":
            add(it.year > 0 ? it.year : "")
            add(it.totalEpisodes > 0 ? count(it.totalEpisodes, "episode", Kodi.localize(20453)) : "")
            add(it.mpaa)
            add(rating, true)
            break
        case "season":
            add(it.totalEpisodes > 0 ? count(it.totalEpisodes, "episode", Kodi.localize(20453)) : "")
            add(it.watchedEpisodes > 0 ? it.watchedEpisodes + " watched" : "")
            break
        case "episode":
            add(it.season >= 0 && it.episode >= 0 ? "S" + it.season + " · E" + it.episode : "")
            add(it.premiered)
            add(duration(it.duration))
            add(rating, true)
            break
        case "set": {
            add(it.totalEpisodes > 0 ? count(it.totalEpisodes, "film", "films") : "")
            castList.count
            const years = []
            for (let i = 0; i < castList.count; ++i) {
                const y = castList.get(i).year
                if (y > 0)
                    years.push(y)
            }
            if (years.length > 0) {
                const first = Math.min(...years), last = Math.max(...years)
                add(first === last ? first : first + "–" + last)
            }
            break
        }
        default:
            add(it.year > 0 ? it.year : "")
            add(duration(it.duration))
            add(rating, true)
        }
        return out
    }

    // The credits under the plot: { label, value }.
    readonly property var credits: {
        const it = item
        const out = []
        if (stage < 2)
            return out
        const add = (id, value) => { if (value) out.push({ label: Kodi.localize(id), value: value }) }
        switch (mediaType) {
        case "movie":
            add(20339, it.director)
            add(20417, it.writer)
            add(572, it.studio)
            add(21875, it.country)
            add(20457, it.set)
            break
        case "tvshow":
            add(572, it.studio)
            add(20416, it.premiered)
            it.key
            // asked without waiting: the entrance's stages run this again on frames
            add(126, shown.infoRevision >= 0 ? shown.infoLater(0, "ListItem.Status") : "")
            break
        case "episode":
            add(20339, it.director)
            add(20417, it.writer)
            break
        }
        return out.slice(0, 3)
    }

    // The media details panel: video, audio and subtitles, a line a stream.
    readonly property var streamLines: {
        const streams = panel === "details" ? item.streams : null
        if (!streams)
            return []
        const out = []
        const video = (streams.video || []).map(s => [
            s.width > 0 ? s.width + "×" + s.height : "", (s.codec || "").toUpperCase(), s.hdrType || "",
            s.aspect > 0 ? Number(s.aspect).toFixed(2) + ":1" : ""].filter(p => p).join("  ·  "))
        const audio = (streams.audio || []).map(s => [
            (s.codec || "").toUpperCase(), s.channels > 0 ? s.channels + " ch" : "", s.language || ""]
            .filter(p => p).join("  ·  "))
        const subtitles = (streams.subtitles || []).map(s => s.language).filter(l => l)
        if (video.length)
            out.push({ label: "Video", lines: video })
        if (audio.length)
            out.push({ label: "Audio", lines: audio })
        if (subtitles.length)
            out.push({ label: "Subtitles", lines: [subtitles.join(", ")] })
        return out
    }

    function executeAll(builtins) {
        for (const builtin of builtins)
            Kodi.execute(builtin)
    }

    // Estuary's buttons for the item, each with what it runs.
    // The buttons are kept from one item and one open to the next where they
    // stay the same: making them all takes most of a frame.
    ListModel { id: actionModel }
    onActionListChanged: {
        if (stage < 3)
            return
        const list = actionList
        let i = 0
        for (; i < list.length && i < actionModel.count && actionModel.get(i).key === list[i].id; ++i) {
            if (actionModel.get(i).label !== list[i].label)
                actionModel.setProperty(i, "label", list[i].label)
        }
        if (actionModel.count > i)
            actionModel.remove(i, actionModel.count - i)
        for (; i < list.length; ++i)
            actionModel.append({ key: list[i].id, label: list[i].label, icon: list[i].icon })
        const at = list.findIndex(a => a.id === actions.litId)
        actions.currentIndex = at >= 0 ? at : 0
    }

    readonly property var actionList: {
        const it = item
        const t = mediaType
        const out = []
        if (stage < 3)
            return out
        const add = (label, icon, run) => out.push({
            label: label, icon: icon, run: run, id: icon + out.filter(a => a.icon === icon).length })
        const addon = id => Kodi.addons.status(id).enabled
        if (t === "tvshow" || t === "season" || t === "set") {
            add(Kodi.localize(1024), "icons/filemanager.png", () => shown.click(8))
        } else {
            if (it.resumePercent > 0)
                add(Kodi.localize(13404), "icons/infodialogs/play.png", () => shown.click(9))
            add(Kodi.localize(208), "icons/infodialogs/play.png", () => shown.click(8))
        }
        it.key
        if (it.trailer && !inTrailers.value)
            add(Kodi.localize(20410), "icons/infodialogs/trailer.png", () => shown.click(11))
        if (t === "movie" || t === "episode")
            add(Kodi.localize(31124), "icons/infodialogs/media_details.png", () => {
                dialog.item.loadDetails()
                dialog.panel = "details"
            })
        if (addon("script.cinemavision") && ["movie", "tvshow", "season", "episode"].includes(t))
            add(Kodi.localize(31003), "icons/infodialogs/cinema.png",
                () => executeAll(["Dialog.Close(MovieInformation)", "RunScript(script.cinemavision,experience)"]))
        if (ratingControl.exists && ratingControl.enabled)
            add(Kodi.localize(31033) + (it.userRating > 0 ? "  " + it.userRating : ""), "icons/infodialogs/rating.png",
                () => shown.click(7))
        if (addon("script.embuary.info") && it.dbId >= 0 && ["movie", "tvshow", "episode"].includes(t)) {
            const call = t === "movie" ? "RunScript(script.embuary.info,call=movie,dbid=" + it.dbId + ")"
                       : t === "tvshow" ? "RunScript(script.embuary.info,call=tv,dbid=" + it.dbId + ")"
                       : "RunScript(script.embuary.info,call=tv,query='" + it.tvShowTitle.replace(/'/g, "\\'")
                         + "',year=" + it.year + ")"
            add(Kodi.localize(31034), "icons/infodialogs/info.png", () => Kodi.execute(call))
        }
        if (dialog.fanart)
            add(Kodi.localize(31028), "icons/infodialogs/image.png", () => dialog.panel = "fanart")
        if (it.director)
            add(Kodi.localize(31123), "icons/infodialogs/director.png", () => shown.click(13))
        if (t === "movie") {
            add(Kodi.localize(40000), "icons/infodialogs/versions.png", () => shown.click(14))
            add(Kodi.localize(40211), "icons/infodialogs/extras.png", () => shown.click(15))
        }
        const setId = it.set && shown.infoRevision >= 0 ? shown.infoLater(0, "ListItem.SetID") : ""
        if (setId)
            add(Kodi.localize(20457), "icons/infodialogs/set.png", () => executeAll([
                "Dialog.Close(all,true)",
                "ActivateWindow(Videos,videodb://movies/sets/" + setId + "/?setid=" + setId + ")"]))
        if (artControl.exists && artControl.enabled)
            add(Kodi.localize(13511), "icons/infodialogs/choose_image.png", () => shown.click(10))
        if (refreshControl.exists && refreshControl.enabled)
            add(Kodi.localize(184), "icons/infodialogs/update.png", () => shown.click(6))
        return out
    }

    function step(view, by) {
        const to = Math.max(0, Math.min(view.count - 1, view.currentIndex + by))
        view.currentIndex = to
        if (view === actions && to < actionList.length)
            actions.litId = actionList[to].id
    }

    Keys.onPressed: event => {
        if (!started || leaving.running) {
            event.accepted = event.key !== Qt.Key_Back
            return
        }
        if (panel !== "") {
            // Back and select close a panel; up and down scroll the plot
            switch (event.key) {
            case Qt.Key_Back:
            case Qt.Key_Return:
            case Qt.Key_Enter:
                panel = ""
                event.accepted = true
                return
            case Qt.Key_Up:
            case Qt.Key_Down:
                if (panel === "plot") {
                    const max = Math.max(0, fullPlot.contentHeight - fullPlot.height)
                    fullPlot.contentY = Math.max(0, Math.min(max, fullPlot.contentY + (event.key === Qt.Key_Down ? 140 : -140)))
                }
                event.accepted = true
                return
            default:
                event.accepted = [Qt.Key_Left, Qt.Key_Right].includes(event.key)
                return
            }
        }
        switch (event.key) {
        case Qt.Key_Left:
        case Qt.Key_Right:
            event.accepted = true
            if (section === "actions")
                step(actions, event.key === Qt.Key_Left ? -1 : 1)
            else if (section === "cast" && castRow.item)
                step(castRow.item, event.key === Qt.Key_Left ? -1 : 1)
            break
        case Qt.Key_Up:
            event.accepted = true
            if (section === "cast")
                section = "actions"
            else if (section === "actions" && plot.text !== "")
                section = "plot"
            break
        case Qt.Key_Down:
            event.accepted = true
            if (section === "plot")
                section = "actions"
            else if (section === "actions" && castList.count > 0)
                section = "cast"
            break
        case Qt.Key_Return:
        case Qt.Key_Enter:
            event.accepted = true
            if (section === "plot") {
                fullPlot.contentY = 0
                panel = "plot"
            } else if (section === "actions" && actions.currentIndex >= 0 && actions.currentIndex < actionList.length) {
                actionList[actions.currentIndex].run()
            } else if (section === "cast" && castRow.item) {
                castList.act(castRow.item.currentIndex, "select")
            }
            break
        default:
            // Back, info and the rest are the dialog's
            event.accepted = false
        }
    }
}

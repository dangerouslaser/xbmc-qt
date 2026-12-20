import QtQuick
import Kodi

// The list of the PVR windows (search, recordings, timers): a media window's
// rows on the left, the focused one on the right. Rows of programmes show
// their image, or else their channel's logo on a plate.
Item {
    id: list

    required property MediaWindow media
    // rows at the top that are Kodi's own entries, not shown
    property int skip: 0
    // the focused row is lit
    property bool focused
    readonly property real now: Kodi.clock.now.getTime()
    readonly property int count: Math.max(media.count - skip, 0)
    readonly property var item: media.current

    width: 1760
    height: 856

    function step(steps) {
        if (count > 0)
            media.currentIndex = Math.min(Math.max(media.currentIndex + steps, skip), media.count - 1)
    }

    // "Tonight 21:00", "Tomorrow 12:00", "Fri 18 Dec 20:00"
    function dayOf(ms) {
        const day = new Date(ms), today = new Date(now)
        day.setHours(0, 0, 0, 0)
        today.setHours(0, 0, 0, 0)
        const n = Math.round((day - today) / 86400000)
        if (n === 0) return Kodi.localize(33006)
        if (n === 1) return Kodi.localize(33007)
        if (n === -1) return Kodi.localize(35346)
        return Style.dateOf(ms, false)
    }
    function whenOf(row) {
        return dayOf(row.startTime) + " " + Style.clockOf(row.startTime)
    }
    // a row's state as Estuary's icon for it, or ""
    function iconOf(row) {
        if (row.timerState === "recording") return "windows/pvr/record.png"
        if (row.timerState !== "") return "windows/pvr/timer.png"
        if (row.isPlayable && row.endTime < now) return "windows/pvr/archive.png"
        return ""
    }

    ListView {
        id: view
        width: 1040
        height: parent.height
        clip: true
        model: list.media.level
        currentIndex: list.media.currentIndex
        highlightFollowsCurrentItem: false
        highlightRangeMode: ListView.ApplyRange
        preferredHighlightBegin: 2 * 112
        preferredHighlightEnd: height - 2 * 112
        boundsBehavior: Flickable.StopAtBounds

        delegate: Item {
            id: row
            required property int index
            required property var model
            readonly property bool shown: index >= list.skip
            readonly property bool lit: ListView.isCurrentItem && list.focused
            readonly property string picture: model.art.thumb || ""
            readonly property string icon: list.iconOf(model)
            width: view.width
            height: shown ? 112 : 0
            visible: shown

            Rectangle {
                width: parent.width
                height: 108
                color: row.lit ? Style.accent : "#b0182226"
            }
            Item {
                x: 12
                y: 10
                width: 156
                height: 88
                Image {
                    anchors.fill: parent
                    visible: row.picture !== ""
                    source: row.picture ? Kodi.image(row.picture) : ""
                    sourceSize: Qt.size(156, 88)
                    fillMode: Image.PreserveAspectCrop
                }
                // none for a row of no programme, such as a saved search
                TvLogo {
                    anchors.fill: parent
                    visible: row.picture === "" && row.model.channelName !== ""
                    source: row.model.art.channellogo || ""
                    name: row.model.channelName
                }
            }
            Column {
                x: 196
                y: 54 - height / 2
                width: 560
                spacing: 4
                Row {
                    spacing: 14
                    Text {
                        width: Math.min(implicitWidth, 560 - (row.icon ? 46 : 0) - (row.model.isNew ? newBox.width + 14 : 0))
                        text: row.model.title || row.model.label
                        elide: Text.ElideRight
                        font.family: Style.font
                        font.pixelSize: 32
                        color: Style.text
                    }
                    Image {
                        visible: row.icon !== ""
                        anchors.verticalCenter: parent.verticalCenter
                        width: 32
                        height: 32
                        source: row.icon ? Kodi.image(row.icon) : ""
                        sourceSize: Qt.size(32, 32)
                        // a timer that will not record
                        opacity: row.model.timerState === "disabled" ? 0.4 : 1
                    }
                    Rectangle {
                        id: newBox
                        visible: row.model.isNew
                        anchors.verticalCenter: parent.verticalCenter
                        width: newText.width + 16
                        height: 30
                        color: "#2a9d5a"
                        Text {
                            id: newText
                            anchors.centerIn: parent
                            text: Kodi.localize(842).toUpperCase()
                            font.family: Style.boldFont
                            font.bold: true
                            font.pixelSize: 18
                            color: "white"
                        }
                    }
                }
                Text {
                    width: 560
                    elide: Text.ElideRight
                    text: [row.model.episodeName, row.model.channelName].filter(s => s).join(" · ")
                    font.family: Style.font
                    font.pixelSize: 24
                    color: row.lit ? Style.text : Style.dimText
                }
            }
            Column {
                visible: row.model.startTime > 0
                anchors.right: parent.right
                anchors.rightMargin: 24
                y: 54 - height / 2
                spacing: 4
                Text {
                    anchors.right: parent.right
                    text: row.model.startTime > 0 ? list.whenOf(row.model) : ""
                    font.family: Style.font
                    font.pixelSize: 26
                    color: Style.text
                }
                Text {
                    anchors.right: parent.right
                    text: Style.minutes(row.model.endTime - row.model.startTime)
                    font.family: Style.font
                    font.pixelSize: 22
                    color: row.lit ? Style.text : Style.dimText
                }
            }
        }
    }

    // The focused row
    Column {
        id: pane
        readonly property var item: list.item
        readonly property string picture: item && item.art ? item.art.thumb || "" : ""
        visible: list.count > 0 && list.media.currentIndex >= list.skip
        x: 1120
        width: 640
        spacing: 20

        // without an image, the logo plate of the channels window's pane; the text moves up
        TvLogo {
            visible: pane.picture === "" && pane.item !== null && pane.item.channelName !== ""
            width: 256
            height: 160
            source: pane.item && pane.item.art ? pane.item.art.channellogo || "" : ""
            name: pane.item ? pane.item.channelName : ""
        }
        Image {
            visible: pane.picture !== ""
            width: 640
            height: 360
            source: pane.picture ? Kodi.image(pane.picture) : ""
            sourceSize: Qt.size(640, 360)
            fillMode: Image.PreserveAspectCrop
        }
        Text {
            width: 640
            text: pane.item ? pane.item.title || pane.item.label : ""
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            elide: Text.ElideRight
            font.family: Style.font
            font.pixelSize: 42
            color: Style.text
        }
        Text {
            width: 640
            visible: text !== ""
            text: pane.item ? pane.item.episodeName : ""
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            elide: Text.ElideRight
            font.family: Style.font
            font.pixelSize: 30
            color: Style.text
        }
        Column {
            visible: pane.item !== null && pane.item.startTime > 0
            Text {
                text: pane.item ? pane.item.channelName : ""
                width: 640
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 26
                color: Style.text
            }
            Text {
                text: pane.item && pane.item.startTime > 0
                      ? list.dayOf(pane.item.startTime) + ", " + Style.clockOf(pane.item.startTime) + " – " +
                        Style.clockOf(pane.item.endTime) + " · " + Style.minutes(pane.item.endTime - pane.item.startTime)
                      : ""
                font.family: Style.font
                font.pixelSize: 24
                color: Style.dimText
            }
        }
        // its timer's state in Kodi's words
        Text {
            readonly property var spec: {
                const it = pane.item
                if (!it)
                    return ["", Style.text]
                if (it.timerState === "recording")
                    return [Kodi.localize(19162) + " · " + Style.minutes(it.endTime - list.now), "#ff6a5c"]
                if (it.timerState === "conflict")
                    return [Kodi.localize(19276), "#f0a83a"]
                if (it.timerState === "scheduled")
                    return [Kodi.localize(305), Style.text]
                if (it.timerState === "disabled")
                    return [Kodi.localize(13106), Style.dimText]
                return ["", Style.text]
            }
            visible: spec[0] !== ""
            width: 640
            wrapMode: Text.WordWrap
            text: spec[0]
            font.family: Style.font
            font.pixelSize: 26
            color: spec[1]
        }
        Text {
            width: 640
            visible: text !== ""
            text: pane.item ? pane.item.plot : ""
            wrapMode: Text.WordWrap
            maximumLineCount: 6
            elide: Text.ElideRight
            lineHeight: 1.15
            font.family: Style.font
            font.pixelSize: 26
            color: Style.dimText
        }
    }
}

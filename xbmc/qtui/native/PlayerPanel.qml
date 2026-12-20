import QtQuick
import Kodi

// What is playing, over the bottom of the video: its logo or title, what
// it is, its stream badges, the clock, the times and the bar. The OSD and
// the seek bar dialog share it. It follows the player's time only while `following`,
// so a closed window costs nothing per frame.
Item {
    id: panel

    property bool following
    // A seek the owner is choosing, in ms, or -1: shown in place of Kodi's.
    property real scrubTarget: -1
    property bool barLit: false
    // Something is open over the panel (a stream list): it steps back.
    property bool quiet: false
    // Something takes the place of what it shows above the times (the
    // chapters): it clears it.
    property bool cleared: false
    // The seek's callout names its chapter.
    property bool targetNamed: true
    readonly property alias bar: bar
    // The top of what it shows, from its own top: the kicker rises above it.
    readonly property real coverTop: kickerRow.visible ? kickerRow.y : 0

    readonly property var player: Kodi.player
    readonly property var item: player.item
    readonly property var art: item && item.art ? item.art : ({})
    readonly property bool episode: item !== null && item.mediaType === "episode"
    readonly property string logo: art.clearlogo || art["tvshow.clearlogo"] || ""
    readonly property string title: !item ? ""
                                    : episode && item.tvShowTitle ? item.tvShowTitle
                                    : item.title || item.label

    readonly property real duration: player.duration
    readonly property real position: following ? player.position : 0
    readonly property real target: scrubTarget >= 0 ? scrubTarget : following ? player.seekTarget : -1
    readonly property int chapter: bar.chapterAt(position)
    readonly property bool paused: player.paused && !player.caching
    readonly property string kicker: player.caching ? Kodi.localize(15107) + "  " + player.cacheLevel + "%"
                                     : paused ? Kodi.localize(112)
                                     : player.speed > 1 ? Kodi.localize(31039) + "  \u00d7" + player.speed
                                     : player.speed < 0 ? Kodi.localize(31038) + "  \u00d7" + (-player.speed)
                                     : ""

    readonly property var badges: {
        const v = player.video
        return Style.streamBadges(v.width, v.height, v.hdrType, v.audioCodec, v.audioChannels)
    }
    readonly property string facts: {
        if (!item)
            return ""
        const parts = []
        if (episode) {
            if (item.season >= 0 && item.episode >= 0)
                parts.push("S" + item.season + " E" + item.episode)
            if (item.title)
                parts.push(item.title)
        } else {
            if (item.year > 0)
                parts.push(item.year)
            if (item.genre)
                parts.push(item.genre.split(" / ").slice(0, 2).join(", "))
        }
        if (chapter >= 0 && player.chapters[chapter].name)
            parts.push(player.chapters[chapter].name)
        return parts.join("  \u00b7  ")
    }

    // Whole seconds, so that the times change together, once a second.
    readonly property real seconds: following ? player.seconds : 0

    height: 300

    // Buffering, paused, or winding and how fast.
    Row {
        id: kickerRow
        y: -height - 20
        spacing: 14
        visible: panel.kicker !== "" && !panel.cleared

        Row {
            anchors.verticalCenter: parent.verticalCenter
            visible: panel.paused
            spacing: 6
            Rectangle { width: 7; height: 22; color: Style.accent }
            Rectangle { width: 7; height: 22; color: Style.accent }
        }
        Text {
            text: panel.kicker
            font.capitalization: Font.AllUppercase
            font.family: Style.boldFont
            font.bold: true
            font.pixelSize: 22
            font.letterSpacing: 2
            color: Style.accent
        }
    }

    // The title block: a clearlogo, or the title set large.
    Item {
        id: heading
        width: Math.min(720, parent.width)
        height: 130
        opacity: panel.cleared ? 0 : panel.quiet ? 0.4 : 1
        Behavior on opacity { NumberAnimation { duration: Style.quick } }

        Image {
            id: logoImage
            anchors.bottom: parent.bottom
            width: 520
            height: parent.height
            fillMode: Image.PreserveAspectFit
            horizontalAlignment: Image.AlignLeft
            verticalAlignment: Image.AlignBottom
            sourceSize: Qt.size(520, 130)
            source: panel.visible && panel.logo ? Kodi.image(panel.logo) : ""
            visible: false
            mipmap: true
        }
        ShaderEffect {
            y: logoImage.height - height
            width: logoImage.paintedWidth
            height: logoImage.paintedHeight
            visible: logoImage.status === Image.Ready
            property var source: logoImage
            fragmentShader: "shaders/logo.frag.qsb"
        }
        Text {
            anchors.bottom: parent.bottom
            width: parent.width
            visible: !panel.logo || logoImage.status === Image.Error
            text: panel.title
            font.family: Style.boldFont
            font.bold: true
            font.pixelSize: text.length > 30 ? 50 : 64
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: 34
            maximumLineCount: 2
            wrapMode: Text.WordWrap
            elide: Text.ElideRight
            lineHeight: 0.92
            color: Style.text
        }
    }

    // What it is, and its badges.
    Row {
        id: factRow
        y: heading.height + 18
        height: 32
        spacing: 22
        opacity: panel.quiet || panel.cleared ? 0 : 1
        Behavior on opacity { NumberAnimation { duration: Style.quick } }

        Text {
            anchors.verticalCenter: parent.verticalCenter
            visible: text !== ""
            text: panel.facts
            width: Math.min(implicitWidth, 1100)
            elide: Text.ElideRight
            font.family: Style.font
            font.pixelSize: 26
            color: Style.text
        }
        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10
            Repeater {
                model: panel.badges
                Badge { required property string modelData; text: modelData }
            }
        }
    }

    Text {
        anchors.right: parent.right
        anchors.verticalCenter: factRow.verticalCenter
        opacity: factRow.opacity
        text: Kodi.clock.time
        font.family: Style.font
        font.pixelSize: 30
        color: Style.text
    }

    // The times: where it is, and how long is left with when it ends. A seek
    // being chosen shows its own above the bar instead.
    Item {
        id: times
        anchors.bottom: bar.top
        anchors.bottomMargin: 2
        width: parent.width
        height: positionText.height
        opacity: panel.target >= 0 || panel.quiet ? 0 : 1
        Behavior on opacity { NumberAnimation { duration: Style.quick } }

        Text {
            id: positionText
            text: Style.playTime(panel.seconds * 1000, panel.duration)
            font.family: Style.boldFont
            font.bold: true
            font.pixelSize: 30
            color: Style.text
        }
        Text {
            anchors.left: positionText.right
            anchors.baseline: positionText.baseline
            text: "  /  " + Style.playTime(panel.duration, panel.duration)
            font.family: Style.font
            font.pixelSize: 24
            color: Style.dimText
        }
        Text {
            anchors.right: parent.right
            anchors.baseline: positionText.baseline
            text: (panel.following ? "\u2212" + Style.playTime(Math.max(panel.duration - panel.seconds * 1000, 0),
                                                                 panel.duration) : "")
                  + (panel.player.endTime ? "    " + Kodi.localize(31080) + " " + panel.player.endTime : "")
            font.family: Style.font
            font.pixelSize: 26
            color: Style.text
        }
    }

    SeekBar {
        id: bar
        y: parent.height - height
        width: parent.width
        position: panel.position
        duration: panel.duration
        cached: panel.following ? panel.player.cached : 0
        chapters: panel.player.chapters
        target: panel.target
        namesChapter: panel.targetNamed
        lit: panel.barLit
    }
}

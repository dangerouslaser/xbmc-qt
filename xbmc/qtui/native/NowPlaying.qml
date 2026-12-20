import QtQuick
import Kodi

// What is playing, as a frosted card: its artwork, title, how far it is
// and the time left, and whether it is paused. Select returns to it in
// full screen. It takes no room from anything else: it fades in and out
// where it stands. Time is read once a second while `following`, and the
// bar moves only when its end has gone half a pixel further.
FocusScope {
    id: card

    // The Backdrop the card is frosted over.
    property Item backdrop
    property bool following
    readonly property bool shown: player.active && (player.hasVideo || player.hasAudio || player.hasGame)

    readonly property var player: Kodi.player
    readonly property var item: player.item
    readonly property var art: item && item.art ? item.art : ({})
    readonly property bool episode: item !== null && item.mediaType === "episode"
    readonly property bool song: item !== null && item.mediaType === "song"
    readonly property real total: following ? player.duration / 1000 : 0
    readonly property real done: total > 0 ? Math.min(1, player.seconds / total) : 0
    readonly property int minutesLeft: total > 0 ? Math.ceil(Math.max(0, total - player.seconds) / 60) : 0

    property real presence: shown ? 1 : 0
    Behavior on presence { NumberAnimation { duration: Style.move; easing.type: Easing.OutCubic } }

    width: 560
    height: 112
    visible: presence > 0
    opacity: presence
    transform: Translate { y: (card.presence - 1) * 24 }

    function open() {
        Kodi.execute(player.hasVideo ? "ActivateWindow(fullscreenvideo)"
                     : player.hasGame ? "ActivateWindow(fullscreengame)"
                     : "ActivateWindow(visualisation)")
    }

    Keys.onReturnPressed: open()
    Keys.onEnterPressed: open()

    FrostedPanel {
        anchors.fill: parent
        backdrop: card.backdrop
        origin: Qt.point(card.x, card.y)
        tint: "#b80b1418"
        edge: 0
        radius: Style.radius
    }

    Rectangle {
        anchors.fill: parent
        anchors.margins: -4
        radius: Style.radius > 0 ? Style.radius + 4 : 0
        color: "transparent"
        border.color: Style.accent
        border.width: 3
        opacity: card.activeFocus ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Style.quick } }
    }

    Artwork {
        id: artwork

        x: 12
        y: 12
        width: 157
        height: 88
        shadow: 0
        source: card.episode ? card.art.thumb || card.art.landscape || card.art.fanart || ""
                             : card.art.landscape || card.art.fanart || card.art.thumb || card.art.poster || ""
        fallbackIcon: card.item ? Style.typeIcon(card.item.mediaType, card.art) : ""
        opacity: card.player.paused ? 0.6 : 1
        Behavior on opacity { NumberAnimation { duration: Style.quick } }
    }

    // Paused: two bars over the artwork.
    Row {
        anchors.centerIn: artwork
        spacing: 8
        opacity: card.player.paused ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Style.quick } }

        Rectangle { width: 9; height: 30; radius: Math.min(Style.radius, 2); color: Style.text }
        Rectangle { width: 9; height: 30; radius: Math.min(Style.radius, 2); color: Style.text }
    }

    Item {
        x: artwork.x + artwork.width + 18
        y: 12
        width: card.width - x - 18
        height: card.height - 24

        Text {
            id: kicker
            text: card.player.paused ? "PAUSED" : "NOW PLAYING"
            font.family: Style.boldFont
            font.bold: true
            font.pixelSize: 16
            font.letterSpacing: 1.6
            color: card.player.paused ? Style.text : Style.accent
        }

        Text {
            anchors.right: parent.right
            anchors.baseline: kicker.baseline
            text: card.minutesLeft > 0 ? card.minutesLeft + " min left" : ""
            font.family: Style.font
            font.pixelSize: 19
            color: "#d8f0f0f0"
        }

        Text {
            y: 22
            width: parent.width
            text: !card.item ? ""
                  : card.episode && card.item.tvShowTitle ? card.item.tvShowTitle
                  : card.item.title || card.item.label
            font.family: Style.font
            font.pixelSize: 26
            elide: Text.ElideRight
            color: Style.text
        }

        Text {
            y: 54
            width: parent.width
            text: {
                const it = card.item
                if (!it)
                    return ""
                if (card.episode)
                    return (it.season >= 0 && it.episode >= 0 ? "S" + it.season + " E" + it.episode + "  " : "") + it.title
                if (card.song)
                    return [it.artist, it.album].filter(part => part).join("  ·  ")
                return it.year > 0 ? String(it.year) : ""
            }
            font.family: Style.font
            font.pixelSize: 19
            elide: Text.ElideRight
            color: "#d8f0f0f0"
        }

        Rectangle {
            id: track
            anchors.bottom: parent.bottom
            width: parent.width
            height: 5
            radius: Math.min(Style.radius, height / 2)
            color: "#38ffffff"

            Rectangle {
                width: Math.round(track.width * card.done * 2) / 2
                height: parent.height
                radius: parent.radius
                color: card.player.paused ? Style.text : Style.accent
            }
        }
    }
}

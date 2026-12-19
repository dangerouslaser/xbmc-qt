import QtQuick
import Kodi

// A poster, with its resume point along the bottom; its kind and title on a
// plain card when it has none. A show or season carries how many of its
// episodes are left, or a check once all are watched, and how far through
// it is along the bottom; a film its check once watched.
Item {
    id: tile

    required property int index
    required property string label
    required property var art
    required property real resumePercent
    required property string mediaType
    required property int playCount
    required property int totalEpisodes
    required property int watchedEpisodes

    readonly property Item row: ListView.view ? ListView.view.row : null
    property bool lit: ListView.isCurrentItem && row !== null && row.lit
    readonly property string image: art.poster || art.thumb || ""
    // Whether its image may be loaded: without, the card shows its fill.
    property bool admitted: true
    // The image it was admitted for, if admitted by ImageAdmission: a row
    // that takes the tile over waits for its own.
    property var admittedFor
    // a function, not a property: read in the binding that uses it, with the
    // image it is for
    function admits() {
        return admitted && (admittedFor === undefined || admittedFor === image)
    }
    readonly property alias artwork: artwork
    readonly property bool hasEpisodes: totalEpisodes > 0
    readonly property bool watched: hasEpisodes ? watchedEpisodes >= totalEpisodes
                                                : playCount > 0 && resumePercent <= 0

    width: row ? row.tileSize.width : 200
    height: row ? row.tileSize.height : 300

    Item {
        id: body

        readonly property real enter: tile.row ? tile.row.tileEnter(tile.index - Math.floor(tile.ListView.view.contentX / (tile.width + Style.gap))) : 1

        anchors.fill: parent
        opacity: tile.row ? enter * tile.row.edge(tile.x, tile.row.tileSize.width) : 1
        transform: Translate { x: (1 - body.enter) * 90 }

        Artwork {
            id: artwork

            anchors.fill: parent
            source: tile.admits() ? tile.image : ""
            alignY: 0
            lit: tile.lit ? 1 : 0
            progress: tile.resumePercent > 0 ? tile.resumePercent / 100
                      : tile.hasEpisodes && tile.watchedEpisodes > 0 && !tile.watched
                        ? tile.watchedEpisodes / tile.totalEpisodes : -1
            scale: tile.lit ? 1.06 : 1

            fallbackIcon: tile.admits() ? Style.typeIcon(tile.mediaType, tile.art) : ""
            fallbackTitle: tile.admits() ? tile.label : ""

            // Estuary's watched overlay, and the count of episodes left in
            // its accent
            Rectangle {
                anchors.right: parent.right
                width: tile.watched ? 38 : Math.max(38, episodesLeft.implicitWidth + 18)
                height: 38
                visible: tile.watched || tile.hasEpisodes
                color: tile.watched ? "#c0101418" : Style.accent

                Image {
                    anchors.centerIn: parent
                    width: 26
                    height: 26
                    visible: tile.watched
                    sourceSize: Qt.size(26, 26)
                    source: visible ? Kodi.image("OverlayWatched.png") : ""
                }
                Text {
                    id: episodesLeft
                    anchors.centerIn: parent
                    visible: !tile.watched
                    text: tile.totalEpisodes - tile.watchedEpisodes
                    font.family: Style.boldFont
                    font.bold: true
                    font.pixelSize: 22
                    color: Style.text
                }
            }

            Behavior on lit { enabled: !tile.row || !tile.row.repeating; NumberAnimation { duration: Style.quick } }
            Behavior on scale { SpringAnimation { spring: 4.5; damping: 0.32; epsilon: 0.002 } }
        }
    }
}

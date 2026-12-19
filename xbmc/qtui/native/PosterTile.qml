import QtQuick
import Kodi

// A poster, with its resume point along the bottom; its kind and title on a
// plain card when it has none. A show or season carries how many of its
// episodes are left, or a check once all are watched, and how far through
// it is along the bottom; a film its check once watched. A set shows the
// edges of two more posters behind its own, and carries its films as a show
// its episodes.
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
    // Without a poster of its own, other posters to show instead, up to four
    // (a show's "All seasons", or its poster for a season), under its label.
    property var mosaic: []
    readonly property bool tiled: mosaic.length > 0 && image === ""
    // A line under the poster.
    property string caption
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
            progress: tile.tiled ? -1
                      : tile.resumePercent > 0 ? tile.resumePercent / 100
                      : tile.hasEpisodes && tile.watchedEpisodes > 0 && !tile.watched
                        ? tile.watchedEpisodes / tile.totalEpisodes : -1
            scale: tile.lit ? 1.06 : 1

            fallbackIcon: tile.admits() && !tile.tiled ? Style.typeIcon(tile.mediaType, tile.art) : ""
            fallbackTitle: tile.admits() && !tile.tiled ? Style.plainLabel(tile.label) : ""

            Repeater {
                model: tile.mediaType === "set" ? 2 : 0
                Rectangle {
                    required property int index
                    // the furthest first
                    readonly property real step: 9 * (2 - index)
                    x: step
                    y: -step
                    z: -1
                    width: parent.width
                    height: parent.height
                    color: index === 0 ? "#5e6a6e" : "#9aa6aa"
                }
            }

            Loader {
                // inside the focus frame
                anchors.fill: parent
                anchors.margins: 5 * artwork.lit
                active: tile.tiled
                sourceComponent: Item {
                    id: tiles
                    readonly property real band: 64

                    Grid {
                        readonly property int count: Math.min(4, tile.mosaic.length)
                        columns: count > 1 ? 2 : 1
                        spacing: 2
                        Repeater {
                            model: parent.count === 3 ? 4 : parent.count
                            Image {
                                required property int index
                                width: parent.count > 1 ? (tiles.width - 2) / 2 : tiles.width
                                height: parent.count > 2 ? (tiles.height - tiles.band - 2) / 2 : tiles.height - tiles.band
                                fillMode: Image.PreserveAspectCrop
                                verticalAlignment: Image.AlignTop
                                // not the size it is drawn at, which the focus frame changes
                                sourceSize: Qt.size(parent.count > 1 ? tile.width / 2 : tile.width, parent.count > 2 ? tile.height / 2 : tile.height)
                                source: tile.admits() ? Kodi.image(tile.mosaic[index % tile.mosaic.length]) : ""
                            }
                        }
                    }
                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: parent.band
                        color: "#f0101418"

                        Text {
                            anchors.centerIn: parent
                            anchors.verticalCenterOffset: -3
                            text: Style.plainLabel(tile.label).toUpperCase()
                            font.family: Style.boldFont
                            font.bold: true
                            font.pixelSize: 21
                            font.letterSpacing: 1.5
                            color: Style.text
                        }
                        Rectangle {
                            anchors.bottom: parent.bottom
                            width: parent.width * (tile.hasEpisodes ? tile.watchedEpisodes / tile.totalEpisodes : 0)
                            height: 5
                            visible: width > 0 && !tile.watched
                            color: Style.accent
                        }
                    }
                }
            }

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

        Text {
            y: parent.height + 12
            width: parent.width
            visible: tile.caption !== ""
            text: tile.caption
            horizontalAlignment: Text.AlignHCenter
            font.family: Style.font
            font.pixelSize: 22
            color: tile.lit ? Style.text : Style.dimText
        }
    }
}

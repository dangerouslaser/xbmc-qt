import QtQuick
import QtQuick.Shapes

// A poster. When focus rests on it, it widens into a card with the item's
// details; the rest of the row makes room.
Item {
    id: tile

    required property int index
    required property string label
    required property string title
    required property string mediaType
    required property var art
    required property int year
    required property real rating
    required property int duration
    required property string plot
    required property real resumePercent

    readonly property Item row: ListView.view ? ListView.view.row : null
    readonly property bool current: ListView.isCurrentItem
    readonly property bool lit: current && row !== null && row.lit
    readonly property bool hasDetails: plot !== ""
    readonly property alias artwork: artwork
    readonly property real detailWidth: 600

    property real expand: lit && row.rested && hasDetails ? 1 : 0
    Behavior on expand { NumberAnimation { duration: tile.expand > 0.5 ? 240 : 420; easing.type: Easing.OutCubic } }

    width: artwork.width + expand * detailWidth
    height: row ? row.tileSize.height : 345

    Item {
        id: body

        readonly property real enter: tile.row ? tile.row.tileEnter(tile.index - Math.floor(tile.ListView.view.contentX / (tile.artwork.width + Style.gap))) : 1

        width: tile.width
        height: tile.height
        opacity: tile.row ? enter * tile.row.edge(tile.x, tile.row.tileSize.width) : 1
        transform: Translate { x: (1 - body.enter) * 90 }

        Artwork {
            id: details
            visible: tile.expand > 0
            width: tile.width
            height: tile.height
            fill: Style.card
            shadow: tile.expand
            opacity: Math.min(1, tile.expand * 2)
        }

        Loader {
            x: tile.artwork.width + 36
            y: 30
            width: tile.detailWidth - 72
            height: tile.height - 60
            active: tile.expand > 0
            opacity: Math.max(0, tile.expand * 2 - 1)
            sourceComponent: Column {
                spacing: 14

                Text {
                    width: parent.width
                    text: tile.title || tile.label
                    font.family: Style.boldFont
                    font.bold: true
                    font.pixelSize: 36
                    color: Style.text
                    elide: Text.ElideRight
                }

                Row {
                    spacing: 22
                    height: 30

                    Text {
                        visible: tile.year > 0
                        text: tile.year
                        font.family: Style.font
                        font.pixelSize: 24
                        color: Style.dimText
                    }
                    Row {
                        visible: tile.rating > 0
                        spacing: 6
                        Star { y: 4; size: 22 }
                        Text {
                            text: tile.rating.toFixed(1)
                            font.family: Style.font
                            font.pixelSize: 24
                            color: Style.dimText
                        }
                    }
                    Text {
                        visible: tile.duration > 0
                        text: {
                            const minutes = Math.round(tile.duration / 60)
                            return minutes >= 60 ? Math.floor(minutes / 60) + " h " + (minutes % 60) + " min"
                                                 : minutes + " min"
                        }
                        font.family: Style.font
                        font.pixelSize: 24
                        color: Style.dimText
                    }
                    Text {
                        text: tile.row ? tile.row.items.info(tile.index, "ListItem.Genre") : ""
                        font.family: Style.font
                        font.pixelSize: 24
                        color: Style.dimText
                    }
                }

                Row {
                    visible: tile.resumePercent > 0
                    spacing: 12
                    height: 34
                    ProgressRing {
                        size: 30
                        value: tile.resumePercent / 100
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: Math.round(tile.resumePercent) + "%"
                        font.family: Style.font
                        font.pixelSize: 22
                        color: Style.text
                    }
                }

                Text {
                    width: parent.width
                    text: tile.plot
                    font.family: Style.font
                    font.pixelSize: 24
                    lineHeight: 1.15
                    color: Style.text
                    opacity: 0.85
                    wrapMode: Text.WordWrap
                    maximumLineCount: tile.resumePercent > 0 ? 5 : 6
                    elide: Text.ElideRight
                }
            }
        }

        Artwork {
            id: artwork

            width: tile.row ? tile.row.tileSize.width : 230
            height: tile.height
            source: tile.art.poster || tile.art.thumb || ""
            alignY: 0
            lit: tile.lit ? 1 : 0
            progress: tile.resumePercent > 0 && tile.expand === 0 ? tile.resumePercent / 100 : -1
            scale: tile.lit && tile.expand === 0 ? 1.06 : 1

            Behavior on lit { enabled: !tile.row || !tile.row.repeating; NumberAnimation { duration: Style.quick } }
            Behavior on scale { SpringAnimation { spring: 4.5; damping: 0.32; epsilon: 0.002 } }
        }
    }
}

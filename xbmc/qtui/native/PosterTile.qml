import QtQuick

// A poster, with its resume point along the bottom; its kind and title on a
// plain card when it has none.
Item {
    id: tile

    required property int index
    required property string label
    required property var art
    required property real resumePercent
    required property string mediaType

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
            progress: tile.resumePercent > 0 ? tile.resumePercent / 100 : -1
            scale: tile.lit ? 1.06 : 1

            fallbackIcon: tile.admits() ? Style.typeIcon(tile.mediaType, tile.art) : ""
            fallbackTitle: tile.admits() ? tile.label : ""

            Behavior on lit { enabled: !tile.row || !tile.row.repeating; NumberAnimation { duration: Style.quick } }
            Behavior on scale { SpringAnimation { spring: 4.5; damping: 0.32; epsilon: 0.002 } }
        }
    }
}

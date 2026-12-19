import QtQuick

// A poster, with its resume point along the bottom; its title on a plain
// card when it has none.
Item {
    id: tile

    required property int index
    required property string label
    required property var art
    required property real resumePercent

    readonly property Item row: ListView.view ? ListView.view.row : null
    readonly property bool lit: ListView.isCurrentItem && row !== null && row.lit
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
            source: tile.art.poster || tile.art.thumb || ""
            alignY: 0
            lit: tile.lit ? 1 : 0
            progress: tile.resumePercent > 0 ? tile.resumePercent / 100 : -1
            scale: tile.lit ? 1.06 : 1

            Behavior on lit { enabled: !tile.row || !tile.row.repeating; NumberAnimation { duration: Style.quick } }
            Behavior on scale { SpringAnimation { spring: 4.5; damping: 0.32; epsilon: 0.002 } }

            Text {
                anchors.fill: parent
                anchors.margins: 20
                visible: artwork.source === "" || artwork.image.status === Image.Error
                text: tile.label
                font.family: Style.font
                font.pixelSize: 27
                wrapMode: Text.WordWrap
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                color: Style.text
            }
        }
    }
}

import QtQuick
import Kodi

// A widget: a header over a horizontal list of a DirectoryModel's items.
// Holding a direction glides the list; resting on a poster opens its details
// in place.
FocusScope {
    id: row

    // An entry of HomeData's rows
    property var spec
    property DirectoryModel items
    // Entrance, 0..1, played when the section is shown.
    property real enter: 1
    readonly property alias list: list
    readonly property bool lit: activeFocus
    // Focus has rested on the current item.
    property bool rested: false
    // A key is held: focus changes show at once instead of fading.
    property bool repeating: false

    readonly property var tileSizes: ({
        poster: Qt.size(230, 345),
        episode: Qt.size(384, 216),
        square: Qt.size(250, 250),
        category: Qt.size(300, 170),
        channel: Qt.size(380, 214),
    })
    readonly property size tileSize: tileSizes[spec.kind] || tileSizes.square
    // Room under the card for labels.
    readonly property real captionHeight: spec.kind === "episode" || spec.kind === "square" ? 76 : 0
    readonly property real headerHeight: 58

    // Entrance of the tile at visible position i, 0..1.
    function tileEnter(i) {
        const t = Math.max(0, Math.min(1, enter * 1.7 - i * 0.12))
        return 1 - Math.pow(1 - t, 3)
    }

    // Opacity of a tile at x, fading as it scrolls out past the left edge.
    function edge(x, width) {
        const past = list.contentX - x
        return past <= 0 ? 1 : Math.max(0, 1 - past / (width * 0.6))
    }

    implicitHeight: headerHeight + tileSize.height + captionHeight + 52

    Text {
        id: header
        y: 6
        text: Kodi.localize(row.spec.header)
        font.family: Style.font
        font.pixelSize: 30
        color: Style.text
        opacity: (row.lit ? 1 : 0.75) * row.enter
        transform: Translate { x: (1 - row.enter) * 60 }
    }

    Text {
        anchors.baseline: header.baseline
        anchors.right: parent.right
        anchors.rightMargin: 60
        text: (list.currentIndex + 1) + " / " + list.count
        font.family: Style.font
        font.pixelSize: 24
        color: Style.dimText
        opacity: row.lit ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Style.quick } }
    }

    ListView {
        id: list

        readonly property Item row: row

        y: row.headerHeight
        width: row.width
        height: row.tileSize.height + row.captionHeight
        orientation: ListView.Horizontal
        spacing: Style.gap
        focus: true
        model: row.items
        reuseItems: true
        cacheBuffer: 2 * (row.tileSize.width + Style.gap)
        boundsBehavior: Flickable.StopAtBounds
        keyNavigationEnabled: true
        highlightRangeMode: ListView.NoHighlightRange
        // Glide scrolls; the view's own highlight animations are not used.
        highlightFollowsCurrentItem: false

        delegate: {
            switch (row.spec.kind) {
            case "poster": return posterTile
            case "episode": return episodeTile
            case "category": return categoryTile
            case "channel": return channelTile
            default: return squareTile
            }
        }

        onCurrentIndexChanged: {
            row.rested = false
            rest.restart()
        }

        add: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Style.move }
            NumberAnimation { property: "scale"; from: 0.85; to: 1; duration: Style.move; easing.type: Easing.OutBack }
        }
        remove: Transition {
            NumberAnimation { property: "opacity"; to: 0; duration: Style.quick }
            NumberAnimation { property: "scale"; to: 0.85; duration: Style.quick }
        }
        displaced: Transition {
            NumberAnimation { properties: "x"; duration: Style.move; easing.type: Easing.OutCubic }
            NumberAnimation { property: "opacity"; to: 1; duration: Style.quick }
            NumberAnimation { property: "scale"; to: 1; duration: Style.quick }
        }

        Keys.onReturnPressed: row.items.activate(currentIndex)
        Keys.onEnterPressed: row.items.activate(currentIndex)
        Keys.onMenuPressed: row.items.contextMenu(currentIndex)
        Keys.onPressed: event => {
            row.repeating = event.isAutoRepeat
            switch (event.key) {
            case Qt.Key_Info:
                row.items.showInfo(currentIndex)
                break
            case Qt.Key_MediaPlay:
            case Qt.Key_MediaTogglePlayPause:
                row.items.play(currentIndex)
                break
            case Qt.Key_Home:
                currentIndex = 0
                break
            case Qt.Key_End:
                currentIndex = count - 1
                break
            case Qt.Key_Back:
                if (currentIndex === 0)
                    return
                currentIndex = 0
                break
            default:
                return
            }
            event.accepted = true
        }
    }

    Glide {
        view: list
        after: 140
    }

    // The light the focused artwork casts, behind every tile.
    Glow {
        parent: list.contentItem
        z: -1
        artwork: list.currentItem ? list.currentItem.artwork : null
        x: list.currentItem ? list.currentItem.x - spread : 0
        y: -spread
        strength: row.lit ? 0.75 : 0
        Behavior on strength { NumberAnimation { duration: Style.move } }
    }

    Delay {
        id: rest
        interval: 700
        onTriggered: {
            row.rested = true
            row.repeating = false
        }
    }

    Component { id: posterTile; PosterTile {} }
    Component { id: episodeTile; EpisodeTile {} }
    Component { id: squareTile; SquareTile {} }
    Component { id: categoryTile; CategoryTile {} }
    Component { id: channelTile; ChannelTile {} }
}

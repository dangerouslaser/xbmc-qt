pragma Singleton
import QtQuick
import Kodi

// The skin's colours and fonts, and the measures and motion every native
// piece shares. Lengths are in a 1920x1080 canvas.
QtObject {
    readonly property color accent: Kodi.color("button_focus")
    readonly property color text: Kodi.color("white")
    readonly property color dimText: "#9cf0f0f0"
    readonly property color grey: Kodi.color("grey")
    readonly property color background: Kodi.color("primary_background")
    readonly property color card: "#d0182226"
    // A dialog's panel, which nothing behind should show through.
    readonly property color dialog: "#182226"
    readonly property color glass: "#800b1418"

    readonly property string font: Kodi.fontFamily("NotoSans-Regular.ttf")
    readonly property string boldFont: Kodi.fontFamily("NotoSans-Regular.bold.ttf")
    readonly property string thinFont: Kodi.fontFamily("Roboto-Thin.ttf")

    // Corners of cards, tiles, panels and bars; 0 is square, as Estuary's.
    // What is round by nature stays round: the progress ring, the menu's
    // round buttons, dots.
    readonly property real radius: 0
    // The shadow under resting cards and panels, and the contact shadow
    // under a focused one, 0..1.
    readonly property real shadow: 0
    readonly property real focusShadow: 0
    // The light a focused artwork casts around it (Glow), 0..1.
    readonly property real glow: 0
    readonly property real gap: 28
    // Where the focused row starts; the hero is above it.
    readonly property real rowsTop: 588

    // A widget row's cards by its kind, the room under them for labels and
    // the whole row's height (WidgetRow).
    readonly property var tileSizes: ({
        poster: Qt.size(200, 300),
        episode: Qt.size(368, 207),
        square: Qt.size(224, 224),
        category: Qt.size(280, 158),
        channel: Qt.size(368, 207),
    })
    function tileSize(kind) { return tileSizes[kind] || tileSizes.square }
    function captionHeight(kind) { return kind === "episode" || kind === "square" ? 72 : 0 }
    function rowHeight(kind) { return 52 + tileSize(kind).height + captionHeight(kind) + 44 }

    // Durations in ms.
    readonly property int quick: 180
    readonly property int move: 320
    readonly property int slow: 520

    // Kodi's label without the mark it gives an "all" item ("* All seasons").
    function plainLabel(label) {
        return label.replace(/^\* +/, "")
    }

    // The skin's icon for a kind of item, for when it has no art of its own.
    function typeIcon(mediaType, art) {
        switch (mediaType) {
        case "movie": return "DefaultMovies.png"
        case "set": return "DefaultSets.png"
        case "tvshow":
        case "season":
        case "episode": return "DefaultTVShows.png"
        case "musicvideo": return "DefaultMusicVideos.png"
        case "video": return "DefaultVideo.png"
        }
        return art && art.icon ? art.icon : "DefaultFolder.png"
    }
}

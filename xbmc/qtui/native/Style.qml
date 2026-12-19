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
    readonly property color glass: "#800b1418"

    readonly property string font: Kodi.fontFamily("NotoSans-Regular.ttf")
    readonly property string boldFont: Kodi.fontFamily("NotoSans-Regular.bold.ttf")
    readonly property string thinFont: Kodi.fontFamily("Roboto-Thin.ttf")

    readonly property real radius: 12
    readonly property real gap: 28
    // Where the focused row starts; the hero is above it.
    readonly property real rowsTop: 588

    // Durations in ms.
    readonly property int quick: 180
    readonly property int move: 320
    readonly property int slow: 520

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

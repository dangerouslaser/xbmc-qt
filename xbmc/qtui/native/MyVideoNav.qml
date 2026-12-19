// qtui-when: Container.Content(movies)
import QtQuick
import Kodi

// The video library's movie lists as a showcase: the focused film large at the
// top over its fanart, the poster wall below, its focused row always the first
// one under the hero. Kodi's media window stays the controller: it lists,
// sorts and filters, opens, plays and goes back; this shows its items and
// moves its selection.
FocusScope {
    id: nav

    property bool open
    property bool busy
    // Open and close transition, 0..1.
    property real reveal: 0

    width: 1920
    height: 1080
    focus: true

    onOpenChanged: {
        busy = true
        revealAnimation.stop()
        revealAnimation.to = open ? 1 : 0
        revealAnimation.duration = open ? 480 : 240
        revealAnimation.easing.type = open ? Easing.OutCubic : Easing.InCubic
        revealAnimation.start()
    }

    NumberAnimation {
        id: revealAnimation
        target: nav
        property: "reveal"
        onFinished: nav.busy = false
    }

    MediaWindow {
        id: media

        // The window's own choices (a new list, a restored item) are not moves
        // the user should see.
        onWindowSelected: wall.place(true)
    }

    readonly property int columns: 8
    readonly property size tileSize: Qt.size(192, 288)
    readonly property real wallTop: 452
    readonly property real rowHeight: tileSize.height + 30

    // Where focus moved to, for the hero: x -1 left, 1 right; y -1 up, 1 down.
    property point direction: Qt.point(1, 0)
    property bool repeating: false

    function move(to, towards, event) {
        to = Math.max(0, Math.min(media.count - 1, to))
        if (to === media.currentIndex)
            return
        direction = towards
        repeating = event.isAutoRepeat
        if (repeating)
            repeatEnd.restart()
        media.currentIndex = to
        wall.place(false)
    }

    Delay {
        id: repeatEnd
        interval: 250
        onTriggered: nav.repeating = false
    }

    // What the stream details say, as Estuary's flags do.
    function badges(item) {
        if (!item.detailsLoaded)
            return []
        const video = item.streams.video.length > 0 ? item.streams.video[0] : null
        const audio = item.streams.audio.length > 0 ? item.streams.audio[0] : null
        const list = []
        if (video) {
            if (video.width >= 3200 || video.height >= 2000)
                list.push("4K")
            else if (video.width >= 1280 || video.height >= 720)
                list.push("HD")
            const hdr = { dolbyvision: "DOLBY VISION", hdr10: "HDR10", hdr10plus: "HDR10+", hlg: "HLG" }
            if (hdr[video.hdrType])
                list.push(hdr[video.hdrType])
        }
        if (audio) {
            const codecs = { truehd: "TrueHD", eac3: "DD+", ac3: "DD", dtshd_ma: "DTS-HD MA",
                             dtshd_hra: "DTS-HD", dca: "DTS", dts: "DTS", flac: "FLAC" }
            if (codecs[audio.codec])
                list.push(codecs[audio.codec])
            const channels = { 8: "7.1", 7: "6.1", 6: "5.1", 2: "STEREO" }
            if (channels[audio.channels])
                list.push(channels[audio.channels])
        }
        return list
    }

    readonly property var heroItem: {
        const it = media.current
        if (!media.ready || media.currentIndex < 0 || !it.key || it.isParentFolder)
            return null
        return {
            key: it.key, kind: "poster", mediaType: it.mediaType, label: it.label,
            label2: it.label2, title: it.title, tvShowTitle: it.tvShowTitle, season: it.season,
            episode: it.episode, art: it.art, year: it.year, rating: it.rating,
            duration: it.duration, genre: it.genre, mpaa: it.mpaa, plot: it.plot,
            resumePercent: it.resumePercent, badges: badges(it)
        }
    }

    // Details (streams) are read once focus rests on an item.
    readonly property string currentKey: media.current.key || ""
    onCurrentKeyChanged: details.restart()
    Delay {
        id: details
        interval: 350
        onTriggered: media.current.loadDetails()
    }

    Backdrop {
        id: backdrop
        anchors.fill: parent
        fanart: nav.heroItem ? nav.heroItem.art.fanart || nav.heroItem.art.landscape || "" : ""
        opacity: 0.35 + 0.65 * nav.reveal
    }

    Text {
        x: 96
        y: 22
        opacity: nav.reveal
        text: media.label + (media.count > 0 ? "  ·  " + media.count : "")
        font.family: Style.font
        font.pixelSize: 26
        color: Style.dimText
    }

    Text {
        id: clock
        anchors.right: parent.right
        anchors.rightMargin: 60
        y: 10
        opacity: nav.reveal
        text: Kodi.clock.time
        font.family: Style.thinFont
        font.pixelSize: 56
        color: Style.text
    }

    Hero {
        x: 96
        y: 60
        width: 1040
        height: nav.wallTop - 28 - y
        opacity: nav.reveal
        item: nav.heroItem
        direction: nav.direction
        repeating: nav.repeating
    }

    GridView {
        id: wall

        // The row above the focused one scrolls up beneath the hero and fades.
        x: (nav.width - nav.columns * cellWidth + Style.gap) / 2
        y: nav.wallTop - nav.rowHeight
        width: nav.columns * cellWidth
        height: nav.height - y
        opacity: nav.reveal
        transform: Translate { y: (1 - nav.reveal) * 60 }

        cellWidth: nav.tileSize.width + Style.gap
        cellHeight: nav.rowHeight
        topMargin: nav.rowHeight
        bottomMargin: height
        interactive: false
        reuseItems: true
        cacheBuffer: nav.rowHeight
        highlightFollowsCurrentItem: false
        currentIndex: -1
        keyNavigationEnabled: false
        model: media

        // Where contentY is headed: the focused row a row below the top.
        property real scroll: -nav.rowHeight
        onScrollChanged: contentY = scroll

        function place(instant) {
            const row = Math.floor(Math.max(0, media.currentIndex) / nav.columns)
            const to = (row - 1) * nav.rowHeight
            scrollBehavior.enabled = !instant
            scroll = to
            scrollBehavior.enabled = true
            // the view moves itself back to its start when its rows are reset
            if (instant)
                contentY = to
        }

        Connections {
            target: media
            function onModelReset() { wall.place(true) }
        }

        Behavior on scroll {
            id: scrollBehavior
            SpringAnimation { spring: 3.2; damping: 0.42; epsilon: 0.25 }
        }

        delegate: PosterTile {
            id: tile

            // Up to the hero's edge it shows whole; beneath it, it fades.
            readonly property real rowTop: y - wall.contentY

            width: nav.tileSize.width
            height: nav.tileSize.height
            lit: index === media.currentIndex && nav.activeFocus
            opacity: Math.max(0, Math.min(1, (rowTop - 40) / (nav.rowHeight - 40)))
            visible: opacity > 0
        }
    }

    Keys.onPressed: event => {
        const at = Math.max(0, media.currentIndex)
        const column = at % columns
        switch (event.key) {
        case Qt.Key_Left:
            event.accepted = column > 0
            if (event.accepted)
                move(at - 1, Qt.point(-1, 0), event)
            break
        case Qt.Key_Right:
            event.accepted = column < columns - 1 && at < media.count - 1
            if (event.accepted)
                move(at + 1, Qt.point(1, 0), event)
            break
        case Qt.Key_Up:
            event.accepted = at >= columns
            if (event.accepted)
                move(at - columns, Qt.point(0, -1), event)
            break
        case Qt.Key_Down:
            // to the row below, or to its last item
            event.accepted = Math.floor(at / columns) < Math.floor((media.count - 1) / columns)
            if (event.accepted)
                move(at + columns, Qt.point(0, 1), event)
            break
        case Qt.Key_PageUp:
            move(at - 2 * columns, Qt.point(0, -1), event)
            event.accepted = true
            break
        case Qt.Key_PageDown:
            move(at + 2 * columns, Qt.point(0, 1), event)
            event.accepted = true
            break
        case Qt.Key_Home:
            move(0, Qt.point(0, -1), event)
            event.accepted = true
            break
        case Qt.Key_End:
            move(media.count - 1, Qt.point(0, 1), event)
            event.accepted = true
            break
        case Qt.Key_Return:
        case Qt.Key_Enter:
            event.accepted = media.count > 0 && media.activate(at)
            break
        case Qt.Key_Menu:
            event.accepted = media.count > 0 && media.contextMenu(at)
            break
        case Qt.Key_Info:
            event.accepted = media.count > 0 && media.showInfo(at)
            break
        case Qt.Key_MediaPlay:
            // Kodi resumes or changes speed with it while video plays paused or fast
            event.accepted = media.count > 0 && !(Kodi.player.hasVideo
                             && (Kodi.player.paused || Kodi.player.speed !== 1))
                             && media.play(at)
            break
        default:
            // Back and the rest are the window's
            event.accepted = false
        }
    }
}

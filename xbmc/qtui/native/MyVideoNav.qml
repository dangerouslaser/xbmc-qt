// qtui-when: Container.Content(movies) | Container.Content(tvshows) | Container.Content(seasons) | Container.Content(episodes) | String.StartsWith(Container.FolderPath,videodb://movies/) | String.StartsWith(Container.FolderPath,library://video/movies/) | String.StartsWith(Container.FolderPath,videodb://tvshows/) | String.StartsWith(Container.FolderPath,library://video/tvshows/)
import QtQuick
import Kodi

// The video library's movie and TV levels. Films, sets, shows and seasons
// as a showcase: the focused one large at the top over its fanart, the
// poster wall below, its focused row always the first one under the hero;
// or as a wall of posters, dense, the focused one named above it. A
// season's episodes as a list of rows beside its poster. Going into a show
// or a season and back, its poster flies to where the next level shows it.
// Other levels (the library's nodes, genres, years, actors) as cards under
// the focused one's name. Kodi's media window
// stays the controller: it lists, sorts and filters, opens, plays and goes
// back; this shows its items, moves its selection, and offers its options
// in a blade from the left.
FocusScope {
    id: nav

    property bool open
    property bool busy
    // Open and close transition, 0..1.
    property real reveal: 0
    // Kodi's info dialog over the library: the library steps back for it,
    // as Estuary's windows do, and only the backdrop stays, as the dialog's
    // background. The native dialog takes the focused poster over (Handoff)
    // and has the backdrop show its fanart under its text; the library
    // comes back as soon as it starts to close.
    WindowStatus {
        id: infoDialog
        window: "movieinformation"
    }
    readonly property bool lent: infoDialog.active && Handoff.covering
    property real uncovered: infoDialog.active && !Handoff.returning ? 0 : 1
    Behavior on uncovered { NumberAnimation { duration: 200; easing.type: Easing.InOutSine } }
    // How much of the library is shown, but for its backdrop.
    readonly property real shown: reveal * uncovered
    // Hidden, not destroyed, when the window closes; its images are released.
    property bool keepAlive: true

    Binding {
        target: Handoff
        property: "lends"
        value: nav.visible && nav.open
    }

    // Offers the focused item to a window opened over the library.
    function offerFocused() {
        const child = wall.itemAtIndex(media.currentIndex)
        const art = child ? (nav.episodes ? child.still : child.artwork) : null
        if (!art || !child.image)
            return
        Handoff.offer(child.key, child.image, art.mapToItem(null, 0, 0, art.width, art.height),
                      Qt.size(art.width, art.height))
    }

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

    // The rows of a previous visit are not shown again: the window gives
    // its list anew when it opens.
    property bool stale: false
    onVisibleChanged: {
        if (!visible) {
            stale = true
            options.open = false
        }
    }

    NumberAnimation {
        id: revealAnimation
        target: nav
        property: "reveal"
        onFinished: nav.busy = false
    }

    MediaWindow {
        id: media

        // The window's own choices (a new list, a restored item, a letter
        // jump) are not moves the user should see.
        onWindowSelected: {
            nav.stale = false
            if (!nav.rearranging)
                wall.place(true)
            if (nav.jumping) {
                nav.jumping = false
                jumpIn.restart()
            }
        }
        onNavigating: navigation => nav.leave(navigation)
        onRearranging: {
            nav.flipBefore = nav.tilesOnScreen()
            nav.rearranging = true
            // its tiles wait for their new rows in the pool
            wall.filled = 0
            wall.forceLayout()
        }
        onRearranged: nav.rearrange()
        onLoadingChanged: {
            if (loading) {
                dimDelay.restart()
                progressDelay.restart()
            } else {
                dimDelay.stop()
                progressDelay.stop()
                nav.dimmed = false
                nav.progressShown = false
            }
        }
    }

    readonly property bool showcase: ["movies", "sets", "tvshows", "seasons"].includes(media.content)
    readonly property bool episodes: media.content === "episodes"
    // A set's films (videodb://movies/sets/<id>/), under the set's hero.
    readonly property string setId: {
        const id = /^videodb:\/\/movies\/sets\/(\d+)\//.exec(media.path)
        return media.content === "movies" && id ? id[1] : ""
    }
    readonly property bool inSet: setId !== ""
    // Each film's year under it.
    readonly property bool captioned: inSet && !dense

    // The native views of films, sets, shows and seasons, each for the
    // skin's views of its kind: Kodi keeps the one chosen for the content,
    // and with native windows off the skin shows that.
    readonly property var layouts: [
        { name: "Showcase", ids: [54, 51, 53, 501, 502, 50, 55, 504] },
        { name: "Wall", ids: [500, 52] }
    ]
    readonly property string layout: {
        if (episodes)
            return "Episodes"
        if (!showcase)
            return "Cards"
        const id = media.view.id
        const found = layouts.find(l => l.ids.includes(id))
        return found ? found.name : "Showcase"
    }
    readonly property var viewChoices: {
        if (!showcase)
            return []
        const ids = media.views.map(v => v.id)
        const choices = []
        for (const l of layouts) {
            const id = l.ids.find(i => ids.includes(i))
            if (id !== undefined)
                choices.push({ name: l.name, id: id })
        }
        return choices
    }
    readonly property bool dense: layout === "Wall"
    // The rows start at the top, under no hero.
    readonly property bool heroless: dense || episodes
    // Another view of the same rows rises in.
    property string shownLayout
    onLayoutChanged: {
        if (["Showcase", "Wall"].includes(shownLayout) && ["Showcase", "Wall"].includes(layout)) {
            leaving = MediaWindow.Jump
            arrive = 0
            arrival.restart()
        }
        shownLayout = layout
        // once the measures follow the view
        Qt.callLater(wall.place, true)
    }

    readonly property int columns: episodes ? 1 : dense ? 9 : showcase ? 8 : 5
    readonly property size tileSize: episodes ? Qt.size(1180, 184) : dense ? Qt.size(172, 258)
                                     : showcase ? Qt.size(192, 288) : Qt.size(300, 170)
    readonly property real gap: episodes ? 0 : dense ? 20 : Style.gap
    readonly property real episodesTop: 176
    readonly property real wallTop: episodes ? episodesTop : dense ? 156 : 452
    readonly property real rowHeight: tileSize.height + (episodes ? 16 : dense ? 24 : 30) + (captioned ? 34 : 0)
    readonly property int pageRows: Math.max(1, (heroless ? Math.floor : Math.round)((height - wallTop) / rowHeight))

    // Where focus moved to, for the hero: x -1 left, 1 right; y -1 up, 1 down.
    property point direction: Qt.point(1, 0)
    property bool repeating: false
    // Scrolling faster than images should be decoded for (a held key, or
    // the wall gliding over 24 rows a second): none are taken for tiles that
    // come into view, and the hero and backdrop hold still.
    property bool fast: false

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
        onTriggered: {
            nav.repeating = false
            if (!speed.running)
                nav.fast = false
        }
    }

    // Rows a held Up or Down moves by, at guilib's rate (GUIBaseContainer):
    // from 10 a second to 30, or the list in 7 seconds, over 3 seconds held.
    property int lastHold: 0
    property real heldRows: 0
    function stepsHeld(event) {
        const hold = Kodi.holdTime
        if (!event.isAutoRepeat || hold <= 100) {
            lastHold = hold
            heldRows = 0
            return 1
        }
        // held past guilib's start of acceleration: at least 10 rows a second
        fast = true
        repeating = true
        repeatEnd.restart()
        const speed = Math.min(1, (hold - 100) / 2900)
        const duration = Math.min(Math.max(0, hold - lastHold), 50)
        lastHold = hold
        const rows = Math.ceil(media.count / columns)
        const most = Math.max(duration * 0.03, duration * 0.001 * rows / 7)
        heldRows += Math.max(duration * 0.01, speed * most)
        const steps = Math.floor(heldRows)
        heldRows -= steps
        return steps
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

    readonly property var focusedItem: {
        const it = media.current
        if (!media.ready || media.currentIndex < 0 || !it.key)
            return null
        const season = it.mediaType === "season"
        const show = media.properties.showtitle || it.tvShowTitle
        return {
            key: it.key, kind: showcase ? "poster" : "category", mediaType: it.mediaType,
            label: Style.plainLabel(it.label), label2: it.label2,
            // a season under its show's name and logo
            title: season && show ? show : it.title,
            tvShowTitle: it.tvShowTitle, season: it.season, episode: it.episode,
            art: season && !it.art.clearlogo && media.art["tvshow.clearlogo"]
                 ? Object.assign({ clearlogo: media.art["tvshow.clearlogo"] }, it.art) : it.art,
            // a set's is its newest film's
            year: it.mediaType === "set" ? 0 : it.year,
            rating: it.rating, duration: it.duration, genre: it.genre, mpaa: it.mpaa,
            plot: it.plot || (season ? media.properties.showplot || "" : ""),
            resumePercent: it.resumePercent, badges: showcase ? badges(it) : [],
            lead: lead(it), watched: watchedLine(it)
        }
    }

    // What a show or a season holds, before the rest of its facts.
    function lead(it) {
        if (it.mediaType === "tvshow")
            return [it.season > 1 ? it.season + " seasons" : "", episodeCount(it.episode)]
                   .filter(part => part).join("  ·  ")
        if (it.mediaType === "season")
            return Style.plainLabel(it.label) + (it.totalEpisodes > 0 ? "  ·  " + episodeCount(it.totalEpisodes) : "")
        if (it.mediaType === "set")
            return films(it.totalEpisodes)
        return ""
    }
    function films(count) {
        return count > 0 ? count + (count === 1 ? " film" : " films") : ""
    }

    function episodeCount(count) {
        return count > 0 ? count + (count === 1 ? " episode" : " episodes") : ""
    }

    // How far through a show or season is: { share 0..1, text }; null for
    // other items, and those not started.
    function watchedLine(it) {
        if (it.totalEpisodes <= 0 || it.watchedEpisodes <= 0)
            return null
        if (it.watchedEpisodes >= it.totalEpisodes)
            return { share: 1, text: "Watched" }
        return { share: it.watchedEpisodes / it.totalEpisodes,
                 text: it.watchedEpisodes + " of " + it.totalEpisodes + " watched" }
    }
    // Inside a set, the hero shows the set, as its tile did: the overview
    // is the set's tile's, as the films' list does not carry it.
    property var openedSet: null
    property var setState: ({ films: 0, watched: 0, from: 0, to: 0 })
    function collectSet() {
        if (!inSet)
            return
        const state = { films: 0, watched: 0, from: 0, to: 0 }
        for (let i = 0; i < media.count; ++i) {
            const row = media.get(i)
            if (row.mediaType !== "movie")
                continue
            ++state.films
            if (row.playCount > 0)
                ++state.watched
            if (row.year > 0) {
                state.from = state.from > 0 ? Math.min(state.from, row.year) : row.year
                state.to = Math.max(state.to, row.year)
            }
        }
        setState = state
    }
    readonly property var setHero: {
        if (!inSet)
            return null
        const opened = openedSet && openedSet.id === setId ? openedSet : null
        const state = setState
        const years = state.from > 0 ? (state.from === state.to ? String(state.from) : state.from + "–" + state.to) : ""
        const name = Style.plainLabel(media.label)
        return {
            key: "db:set:" + setId, kind: "poster", mediaType: "set", label: name, title: name,
            art: { clearlogo: media.art["set.clearlogo"] || (opened ? opened.clearlogo : ""),
                   fanart: media.art["set.fanart"] || (focusedItem ? focusedItem.art.fanart || "" : "") },
            plot: opened ? opened.plot : "",
            lead: [films(state.films), years].filter(part => part).join("  ·  "),
            watched: watchedLine({ totalEpisodes: state.films, watchedEpisodes: state.watched }),
            year: 0, rating: 0, duration: 0, resumePercent: 0, badges: []
        }
    }
    readonly property var heroSource: inSet ? setHero : focusedItem
    property var heroItem: null
    onHeroSourceChanged: if (!fast) heroItem = heroSource
    onFastChanged: {
        if (!fast) {
            heroItem = heroSource
            railLinger.restart()
        }
    }

    // Details (streams) are read once focus rests on an item.
    readonly property string currentKey: media.current.key || ""
    onCurrentKeyChanged: details.restart()
    Delay {
        id: details
        interval: 350
        onTriggered: if (nav.showcase) media.current.loadDetails()
    }

    Loader {
        id: backdrop
        anchors.fill: parent
        // While the options are open, what is behind them is drawn once: the
        // GPU idles between key presses there, and from idle a whole screen
        // redrawn takes longer than a refresh.
        layer.enabled: options.open
        active: nav.visible
        opacity: 0.35 + 0.65 * nav.reveal
        sourceComponent: Backdrop {
            fanart: nav.stale ? "" : nav.lent && Handoff.fanart ? Handoff.fanart
                                     : nav.heroItem && (nav.heroItem.art.fanart || nav.heroItem.art.landscape)
                                       || media.art["tvshow.fanart"] || ""
            // The heading and the hero's text, the wall's caption or the
            // season's, from the top left; the clock.
            textArea: {
                if (nav.lent)
                    return Handoff.textArea
                if (nav.episodes)
                    return Qt.rect(0, 0, (seasonPanel.x + seasonPanel.width) / width, (seasonPanel.y + seasonPanel.height) / height)
                if (nav.dense) {
                    const right = Math.max(heading.x + heading.contentWidth,
                                           caption.x + captionTitle.contentWidth,
                                           caption.x + captionLine.contentWidth)
                    return Qt.rect(0, 0, right / width, (caption.y + caption.height) / height)
                }
                const hero = heroLoader.item
                if (!hero || hero.textHeight <= 0)
                    return Qt.rect(0, 0, 0, 0)
                const right = Math.max(heroLoader.x + hero.textWidth, heading.x + heading.contentWidth)
                return Qt.rect(0, 0, right / width, (heroLoader.y + heroLoader.height) / height)
            }
            clockArea: Qt.rect(clock.x / width, clock.y / height, clock.width / width, clock.height / height)
            // the episodes' rows
            headerArea: nav.episodes ? Qt.rect(wall.x / width, wall.y / height, wall.width / width, 1 - wall.y / height)
                                     : Qt.rect(0, 0, 0, 0)
        }
    }

    Text {
        id: heading
        x: nav.dense ? wall.x : 96
        y: 22
        opacity: nav.shown
        visible: !nav.stale
        text: Style.plainLabel(media.label) + (media.count > 0 ? "  ·  " + media.count : "")
        font.family: Style.font
        font.pixelSize: 26
        color: "#d8f0f0f0"
    }

    Text {
        id: clock
        anchors.right: parent.right
        anchors.rightMargin: 60
        y: 10
        opacity: nav.shown
        text: Kodi.clock.time
        font.family: Style.thinFont
        font.pixelSize: 56
        color: Style.text
    }

    // The wall's caption: the focused film's name and what it is.
    Column {
        id: caption

        x: wall.x
        y: 62
        width: nav.width - 2 * x
        visible: nav.dense && !nav.stale && nav.heroItem !== null
        opacity: nav.shown

        Text {
            id: captionTitle

            width: parent.width
            text: nav.heroItem ? nav.heroItem.title || nav.heroItem.label : ""
            elide: Text.ElideRight
            font.family: Style.font
            font.pixelSize: 38
            color: Style.text
        }

        Text {
            id: captionLine

            width: parent.width
            text: {
                const it = nav.heroItem
                if (!it)
                    return ""
                const parts = []
                if (it.lead)
                    parts.push(it.lead)
                if (it.watched)
                    parts.push(it.watched.text)
                if (it.year > 0)
                    parts.push(it.year)
                if (it.rating > 0)
                    parts.push(it.rating.toFixed(1))
                if (it.duration > 0)
                    parts.push(Math.floor(it.duration / 3600) > 0
                               ? Math.floor(it.duration / 3600) + "h " + Math.round(it.duration % 3600 / 60) + "m"
                               : Math.round(it.duration / 60) + "m")
                if (it.genre)
                    parts.push(it.genre)
                return parts.join("  ·  ")
            }
            elide: Text.ElideRight
            font.family: Style.font
            font.pixelSize: 22
            color: "#d8f0f0f0"
        }
    }

    Loader {
        id: heroLoader
        x: 96
        y: 60
        width: 1040
        height: nav.wallTop - 28 - y
        // kept where it is not shown: it may have a change of item pending
        active: nav.visible
        visible: !nav.stale && !nav.heroless
        opacity: nav.shown
        sourceComponent: Hero {
            item: nav.heroless ? null : nav.heroItem
            direction: nav.direction
            repeating: nav.repeating || nav.fast
        }
    }

    // A season's episodes: how many are watched, and the one to watch next,
    // the one partly watched or else the first unwatched after the last
    // watched, in the order they aired (next, its index; -1 for none); what
    // the season panel shows. Kept as it was while the episodes leave.
    property var episodeState: ({ watched: 0, total: 0, next: -1, nextRow: null, seasons: 0, season: -1,
                                  shows: 0, poster: "", logo: "", show: "", label: "" })
    function countEpisodes() {
        if (!episodes)
            return
        const state = { watched: 0, total: 0, next: -1, nextRow: null, seasons: 0, season: -1, shows: 0,
                        poster: media.art["season.poster"] || media.art["tvshow.poster"] || "",
                        logo: media.art["tvshow.clearlogo"] || "", show: media.properties.showtitle || "" }
        const seasons = new Set(), shows = new Set()
        let resumed = -1, lastWatched = -1
        const list = []
        for (let i = 0; i < media.count; ++i) {
            const row = media.get(i)
            if (row.mediaType !== "episode")
                continue
            const order = Math.max(0, row.season) * 100000 + row.episode
            ++state.total
            seasons.add(row.season)
            shows.add(row.tvShowTitle)
            if (row.playCount > 0) {
                ++state.watched
                lastWatched = Math.max(lastWatched, order)
            }
            if (row.resumePercent > 0 && (resumed < 0 || order < list[resumed].order))
                resumed = list.length
            list.push({ index: i, order: order, unwatched: row.playCount <= 0 })
        }
        state.seasons = seasons.size
        if (seasons.size === 1)
            state.season = seasons.values().next().value
        state.shows = shows.size
        const first = rows => rows.reduce((best, row) => !best || row.order < best.order ? row : best, null)
        const next = resumed >= 0 ? list[resumed]
                   : first(list.filter(row => row.unwatched && row.order > lastWatched))
                     || first(list.filter(row => row.unwatched))
        state.next = next ? next.index : -1
        state.nextRow = next ? media.get(next.index) : null
        // a show of one season opens on its episodes, under the show's name
        state.label = state.season > 0 && media.label === state.show ? "Season " + state.season : Style.plainLabel(media.label)
        episodeState = state
    }
    // A show's season posters, by season, for its "All seasons" tile when
    // that has none of its own; the show's poster for a season without one.
    property var seasonPosters: []
    readonly property var showPoster: media.art["tvshow.poster"] ? [media.art["tvshow.poster"]] : []
    // The image a tile shows, for the drill.
    function shownImage(tile) {
        return tile.image || (tile.mosaic && tile.mosaic.length === 1 ? tile.mosaic[0] : "")
    }
    function collectSeasons() {
        if (media.content !== "seasons")
            return
        const seasons = []
        for (let i = 0; i < media.count; ++i) {
            const row = media.get(i)
            if (row.mediaType === "season" && row.season >= 0 && row.art.poster)
                seasons.push(row)
        }
        seasons.sort((a, b) => a.season - b.season)
        seasonPosters = seasons.slice(0, 4).map(row => row.art.poster)
    }

    function rowsChanged() {
        Qt.callLater(countEpisodes)
        Qt.callLater(collectSeasons)
        Qt.callLater(collectSet)
    }
    onEpisodesChanged: rowsChanged()
    Connections {
        target: media
        function onLevelChanged() { nav.rowsChanged() }
    }
    onInSetChanged: rowsChanged()
    Connections {
        target: media.level
        function onModelReset() { nav.rowsChanged() }
        function onRowsInserted() { nav.rowsChanged() }
        function onRowsRemoved() { nav.rowsChanged() }
        function onDataChanged() { nav.rowsChanged() }
        function onLayoutChanged() { nav.rowsChanged() }
    }

    // The season the episodes are of: its poster (where the drill lands),
    // its show, how much of it is watched and what is next.
    Column {
        id: seasonPanel

        readonly property string poster: nav.episodeState.poster
        readonly property string logo: nav.episodeState.logo
        readonly property string show: nav.episodeState.show
        readonly property var next: nav.episodeState.nextRow
        // the episodes are leaving
        property bool leaving: false

        x: 96
        y: nav.episodesTop
        width: 500
        spacing: 18
        visible: !nav.stale && (nav.episodes || leaving && ghost.visible)
        opacity: nav.shown * (nav.episodes ? nav.arrive : 1 - ghost.gone)

        Artwork {
            id: seasonPoster
            width: 260
            height: 390
            radius: 0
            source: seasonPanel.poster
            fallbackIcon: Style.typeIcon("season")
            // while it flies
            opacity: nav.drillKey === "season" || drill.from && drill.fromKey === "season" ? 0 : 1
        }

        Item {
            width: parent.width
            height: seasonLogo.status === Image.Ready ? 110 : showName.implicitHeight
            visible: seasonPanel.show !== "" || seasonLogo.status === Image.Ready

            Image {
                id: seasonLogo
                width: Math.min(440, parent.width)
                height: 110
                fillMode: Image.PreserveAspectFit
                horizontalAlignment: Image.AlignLeft
                sourceSize: Qt.size(width, height)
                source: seasonPanel.logo ? Kodi.image(seasonPanel.logo) : ""
            }
            Text {
                id: showName
                width: parent.width
                visible: seasonLogo.status !== Image.Ready
                text: seasonPanel.show
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                elide: Text.ElideRight
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 44
                lineHeight: 0.92
                color: Style.text
            }
        }

        Text {
            width: parent.width
            text: nav.episodeState.label + (nav.episodeState.total > 0 ? "  ·  " + nav.episodeCount(nav.episodeState.total) : "")
            elide: Text.ElideRight
            font.family: Style.font
            font.pixelSize: 27
            color: "#d8f0f0f0"
        }

        Row {
            readonly property var counts: nav.episodeState
            visible: counts.watched > 0
            height: 26
            spacing: 18

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 220
                height: 6
                color: "#38ffffff"

                Rectangle {
                    width: parent.width * parent.parent.counts.watched / Math.max(1, parent.parent.counts.total)
                    height: parent.height
                    color: Style.accent
                }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: parent.counts.watched >= parent.counts.total ? "Watched"
                      : parent.counts.watched + " of " + parent.counts.total + " watched"
                font.family: Style.font
                font.pixelSize: 23
                color: "#d8f0f0f0"
            }
        }

        Text {
            width: parent.width
            visible: seasonPanel.next !== null
            text: !seasonPanel.next ? ""
                  : (seasonPanel.next.resumePercent > 0 ? "Continue  " : "Next up  ")
                    + (nav.episodeState.seasons > 1 ? "S" + seasonPanel.next.season + " " : "")
                    + "E" + seasonPanel.next.episode + "  " + (seasonPanel.next.title || seasonPanel.next.label)
            elide: Text.ElideRight
            font.family: Style.font
            font.pixelSize: 23
            color: Style.accent
        }
    }

    // While Kodi fetches the next level the current one dims, unless it is
    // there within 120 ms (a list refreshed); after 300 ms a line runs under
    // it until the level arrives or Back cancels it.
    property bool dimmed: false
    property real dim: dimmed ? 0.45 : 1
    Behavior on dim { NumberAnimation { duration: Style.quick } }
    Delay {
        id: dimDelay
        interval: 120
        onTriggered: nav.dimmed = true
    }
    property bool progressShown: false
    Delay {
        id: progressDelay
        interval: 300
        onTriggered: nav.progressShown = true
    }

    Item {
        id: progress
        x: 96
        y: nav.wallTop - 18
        width: nav.width - 192
        height: 3
        visible: nav.progressShown
        clip: true

        Rectangle {
            anchors.fill: parent
            color: Style.dimText
            opacity: 0.25
        }

        Rectangle {
            id: runner
            width: progress.width / 4
            height: parent.height
            color: Style.accent

            NumberAnimation on x {
                running: progress.visible
                from: -runner.width
                to: progress.width
                duration: 1100
                easing.type: Easing.InOutSine
                loops: Animation.Infinite
            }
        }
    }

    // Leaving a level: its visible tiles stay as they were while the next
    // level comes in, and fade (going in, receding; going back, sinking).
    property int leaving: MediaWindow.Jump
    property real arrive: 1

    // Each tile on screen, with where it is in the window.
    function forTilesOnScreen(visit) {
        if (stale || wall.opacity <= 0)
            return
        // from the row beneath the hero
        const first = Math.max(0, Math.floor((wall.contentY - wall.originY) / nav.rowHeight)) * columns
        const last = Math.min(media.count, first + (Math.ceil(wall.height / nav.rowHeight) + 1) * columns)
        for (let i = first; i < last; ++i) {
            const child = wall.itemAtIndex(i)
            if (!child)
                continue
            const top = child.y - wall.contentY
            if (top + child.height < 0 || top > wall.height || wall.fade(child) <= 0)
                continue
            visit(child, wall.x + child.x - wall.contentX, wall.y + top)
        }
    }

    function tilesOnScreen() {
        const tiles = []
        forTilesOnScreen((child, x, y) => tiles.push({
            key: child.key, x: x, y: y, width: child.width, height: child.height,
            opacity: wall.fade(child) * wall.opacity,
            kind: nav.episodes ? "episode" : nav.showcase ? "poster" : "category",
            label: child.label, art: child.art, lit: child.lit,
            resumePercent: child.resumePercent || 0, mediaType: child.mediaType || "",
            playCount: child.playCount || 0, totalEpisodes: child.totalEpisodes || 0,
            watchedEpisodes: child.watchedEpisodes || 0, image: child.image || "", mosaic: child.mosaic || [],
            caption: child.caption || "",
            title: child.title || "", tvShowTitle: child.tvShowTitle || "",
            season: child.season === undefined ? -1 : child.season,
            episode: child.episode === undefined ? -1 : child.episode,
            duration: child.duration || 0, rating: child.rating || 0, item: child.item || null,
            nextUp: !!child.nextUp, seasonShown: !!child.seasonShown, showShown: !!child.showShown
        }))
        return tiles
    }

    function leave(navigation) {
        leaving = navigation
        const it = media.current
        if (navigation === MediaWindow.Down && it.mediaType === "set")
            openedSet = { id: String(it.dbId), plot: it.plot || "", clearlogo: it.art.clearlogo || "" }
        const tiles = tilesOnScreen()
        seasonPanel.leaving = episodes
        drill.begin(navigation, tiles)
        ghost.shrink = false
        ghost.tiles = tiles.filter(tile => tile.key !== drill.fromKey)
        departure.duration = 220
        departure.restart()
        arrive = 0
        arrival.restart()
    }

    // The rows rearranged (another sort or order, a filter, an item gone):
    // the tiles that stay on screen move from where they were to where they
    // are, those that leave it shrink and fade, those that come fade in. If
    // fewer than a quarter stay, the rows cross-fade. The wall is laid out
    // once, where the focused row goes; for a cross-fade, a couple of rows a
    // frame while it is out of sight, as a whole screen of new tiles takes
    // longer than a frame to make. With the options open, the wall's layer
    // keeps the rows as they were for the cross-fade: they fade out, then the
    // rows as they are rise in.
    property var flipBefore: []
    property bool rearranging: false
    property bool frozen: false
    property real thaw: 1
    property int flipGeneration: 0
    property real flip: 1
    function rearrange() {
        rearranging = false
        const before = flipBefore
        flipBefore = []
        if (frozen)
            return
        if (before.length === 0) {
            wall.place(true)
            wall.filled = -1
            return
        }
        const was = {}
        for (const tile of before)
            was[tile.key] = tile
        let stay = 0
        const top = wall.placement()
        const first = Math.max(0, Math.floor(top / rowHeight)) * columns
        const last = Math.min(media.count, first + (Math.ceil(wall.height / rowHeight) + 1) * columns)
        for (let i = first; i < last; ++i) {
            const y = Math.floor(i / columns) * rowHeight
            if (was[media.keyAt(i)] && y - top <= wall.height && wall.fade({ y: y - top + wall.contentY }) > 0)
                ++stay
        }
        leaving = MediaWindow.Jump
        ++flipGeneration
        if (stay < before.length / 4) {
            if (wall.layer.enabled) {
                frozen = true
                fadeThrough.restart()
                return
            }
            ghost.shrink = false
            ghost.tiles = before
            departure.duration = 220
            departure.restart()
            arrive = 0
            arrival.restart()
            return
        }
        wall.place(true)
        wall.filled = -1
        wall.forceLayout()
        const stayed = {}
        forTilesOnScreen((child, x, y) => {
            const tile = was[child.key]
            child.flipAt = flipGeneration
            child.fresh = !tile
            child.flipX = tile ? tile.x - x : 0
            child.flipY = tile ? tile.y - y : 0
            if (tile)
                stayed[child.key] = true
        })
        ghost.shrink = true
        ghost.tiles = before.filter(tile => !stayed[tile.key])
        departure.duration = Style.move
        departure.restart()
        flipAnimation.restart()
    }

    SequentialAnimation {
        id: fadeThrough
        NumberAnimation {
            target: nav
            property: "thaw"
            from: 1
            to: 0
            duration: 160
            easing.type: Easing.InCubic
        }
        ScriptAction {
            script: {
                nav.arrive = 0
                nav.frozen = false
                nav.thaw = 1
            }
        }
        NumberAnimation {
            target: nav
            property: "arrive"
            to: 1
            duration: Style.move
            easing.type: Easing.OutCubic
        }
    }

    NumberAnimation {
        id: flipAnimation
        target: nav
        property: "flip"
        from: 0
        to: 1
        duration: 380
        easing.type: Easing.OutCubic
    }

    Item {
        id: ghost

        property var tiles: []
        property real gone: 0
        // each tile shrinks as it fades, where the rows rearrange
        property bool shrink: false

        anchors.fill: parent
        visible: tiles.length > 0
        opacity: 1 - gone
        scale: nav.leaving === MediaWindow.Down ? 1 - 0.04 * gone : 1
        transform: Translate { y: nav.leaving === MediaWindow.Up ? 24 * ghost.gone : 0 }

        Repeater {
            model: ghost.tiles
            delegate: Item {
                id: shadowTile

                required property var modelData

                x: modelData.x
                y: modelData.y
                width: modelData.width
                height: modelData.height
                opacity: modelData.opacity
                scale: ghost.shrink ? 1 - 0.1 * ghost.gone : 1

                Component {
                    id: posterGhost
                    PosterTile {
                        index: 0
                        label: shadowTile.modelData.label
                        art: shadowTile.modelData.art
                        resumePercent: shadowTile.modelData.resumePercent
                        mediaType: shadowTile.modelData.mediaType
                        playCount: shadowTile.modelData.playCount
                        totalEpisodes: shadowTile.modelData.totalEpisodes
                        watchedEpisodes: shadowTile.modelData.watchedEpisodes
                        mosaic: shadowTile.modelData.mosaic
                        caption: shadowTile.modelData.caption
                        lit: shadowTile.modelData.lit
                        width: shadowTile.width
                        height: shadowTile.height
                    }
                }
                Component {
                    id: episodeGhost
                    EpisodeRow {
                        readonly property var tile: shadowTile.modelData
                        index: 0
                        label: tile.label
                        title: tile.title
                        tvShowTitle: tile.tvShowTitle
                        art: tile.art
                        season: tile.season
                        episode: tile.episode
                        duration: tile.duration
                        rating: tile.rating
                        playCount: tile.playCount
                        resumePercent: tile.resumePercent
                        item: tile.item
                        lit: tile.lit
                        nextUp: tile.nextUp
                        seasonShown: tile.seasonShown
                        showShown: tile.showShown
                        width: shadowTile.width
                        height: shadowTile.height
                    }
                }
                Component {
                    id: categoryGhost
                    CategoryTile {
                        index: 0
                        label: shadowTile.modelData.label
                        art: shadowTile.modelData.art
                        lit: shadowTile.modelData.lit
                        width: shadowTile.width
                        height: shadowTile.height
                    }
                }
                Loader {
                    sourceComponent: shadowTile.modelData.kind === "poster" ? posterGhost
                                     : shadowTile.modelData.kind === "episode" ? episodeGhost : categoryGhost
                }
            }
        }

        NumberAnimation {
            id: departure
            target: ghost
            property: "gone"
            from: 0
            to: 1
            duration: 220
            easing.type: Easing.InCubic
            onFinished: ghost.tiles = []
        }
    }

    SequentialAnimation {
        id: arrival
        PauseAnimation { duration: 60 }
        NumberAnimation {
            target: nav
            property: "arrive"
            to: 1
            duration: Style.move
            easing.type: Easing.OutCubic
        }
    }

    // A letter jump: the rows arrive where the letter starts, rising.
    property bool jumping: false
    property real jump: 1
    NumberAnimation {
        id: jumpIn
        target: nav
        property: "jump"
        from: 0
        to: 1
        duration: Style.quick
        easing.type: Easing.OutCubic
    }

    function jumpTo(action) {
        jumping = true
        jumpEnd.restart()
        railLinger.restart()
        media.sendAction(action.id, action.text)
    }

    Delay {
        id: jumpEnd
        interval: 500
        onTriggered: nav.jumping = false
    }

    Connections {
        target: Kodi
        function onActionTriggered(action) {
            if (!nav.activeFocus || !nav.visible || options.open)
                return
            const id = action.id
            // next and previous letter, SMS 2..9, a typed letter
            if (id !== 140 && id !== 141 && (id < 142 || id > 149) && id !== 0xFFFE)
                return
            if (!media.loading && media.count > 0)
                nav.jumpTo(action)
            action.accepted = true
        }
    }

    GridView {
        id: wall
        layer.enabled: options.open
        layer.live: !nav.frozen

        // The row above the focused one scrolls up beneath the hero and fades;
        // in the dense wall it scrolls out at the top.
        x: nav.episodes ? nav.width - 96 - cellWidth : (nav.width - nav.columns * cellWidth + nav.gap) / 2
        y: nav.heroless ? nav.wallTop : nav.wallTop - nav.rowHeight
        width: nav.columns * cellWidth
        height: nav.height - y
        opacity: nav.stale ? 0 : nav.shown * nav.dim * nav.arrive * nav.jump * nav.thaw
        transform: [
            Translate {
                y: (1 - nav.reveal) * 60 + (1 - nav.jump) * 16
                   + (nav.leaving === MediaWindow.Up ? 0 : (1 - nav.arrive) * 24)
            },
            Scale {
                readonly property real s: nav.leaving === MediaWindow.Up ? 0.97 + 0.03 * nav.arrive : 1
                origin.x: wall.width / 2
                origin.y: nav.rowHeight * 2
                xScale: s
                yScale: s
            }
        ]

        cellWidth: nav.tileSize.width + nav.gap
        cellHeight: nav.rowHeight
        topMargin: nav.heroless ? 0 : nav.rowHeight
        bottomMargin: height
        interactive: false
        reuseItems: true
        cacheBuffer: filled < 0 ? nav.rowHeight : 0
        highlightFollowsCurrentItem: false
        currentIndex: -1
        keyNavigationEnabled: false
        model: media.level
        delegate: nav.episodes ? episodeRow : nav.showcase ? poster : category

        // Where contentY is headed, from the first row: the focused row a row
        // below the top. The first row is not always at 0: rows rearranged
        // out of sight move it.
        property real scroll: -nav.rowHeight
        onScrollChanged: {
            contentY = originY + scroll
            if (scrollBehavior.enabled && !speed.running)
                speed.begin()
        }

        // Where scroll goes for the focused row.
        function placement() {
            const row = Math.floor(Math.max(0, media.currentIndex) / nav.columns)
            // the dense wall and the episodes stay full at their end
            const last = Math.floor((media.count - 1) / nav.columns)
            return (nav.heroless ? Math.max(0, Math.min(row - 1, last - nav.pageRows + 1)) : row - 1)
                   * nav.rowHeight
        }

        function place(instant) {
            const to = placement()
            // laid out from the rows it goes to, not from those it was on
            if (instant && media.count > 0) {
                if (to < 0)
                    positionViewAtBeginning()
                else
                    positionViewAtIndex(Math.round(to / nav.rowHeight) * nav.columns, GridView.Beginning)
            }
            scrollBehavior.enabled = !instant
            scroll = to
            scrollBehavior.enabled = true
            // the view moves itself back to its start when its rows are reset
            if (instant)
                contentY = originY + to
        }

        Connections {
            target: media.level
            function onModelReset() {
                if (!nav.rearranging)
                    wall.place(true)
            }
        }

        // How many rows from the top it lays out while it fills in; -1 all.
        // With none it is placed on its first rows.
        property int filled: -1
        // A view keeps the rows that touch where it lays out, and one item at
        // least: for none, where it lays out ends rows before it begins.
        displayMarginBeginning: filled === 0 ? -3 * nav.rowHeight : 0
        displayMarginEnd: filled < 0 ? 0 : filled * nav.rowHeight - height
        FrameAnimation {
            running: wall.filled >= 0 && !nav.rearranging
            onTriggered: {
                const first = wall.filled === 0
                wall.filled += 2
                if (first)
                    wall.place(true)
                if (wall.filled * nav.rowHeight >= wall.height)
                    wall.filled = -1
            }
        }

        Behavior on scroll {
            id: scrollBehavior
            SpringAnimation { spring: 3.2; damping: 0.42; epsilon: 0.25 }
        }

        // How fast the wall moves, in rows a second, while it does, on the
        // animation clock (FrameAnimation's frameTime is the wall clock's).
        NumberAnimation {
            id: speed

            property real now
            property real then
            property real last
            property int still

            function begin() {
                now = then = 0
                last = wall.contentY
                still = 0
                restart()
            }

            target: speed
            property: "now"
            from: 0
            to: 3600000
            duration: 3600000

            onNowChanged: {
                const time = now - then
                if (time <= 0)
                    return
                then = now
                const moved = Math.abs(wall.contentY - last)
                last = wall.contentY
                const rows = moved / time * 1000 / nav.rowHeight
                if (rows > 24)
                    nav.fast = true
                else if (rows < 3 && !nav.repeating)
                    nav.fast = false
                still = moved < 0.01 ? still + 1 : 0
                if (still > 2) {
                    if (!nav.repeating)
                        nav.fast = false
                    stop()
                }
            }
        }

        // Up to the hero's edge a row shows whole; beneath it, it fades. The
        // dense wall's and the episodes' top row fades as it leaves.
        function fade(item) {
            if (nav.heroless)
                return Math.max(0, Math.min(1, 1 + (item.y - contentY) / (nav.rowHeight * 0.3)))
            return Math.max(0, Math.min(1, (item.y - contentY - 40) / (nav.rowHeight - 40)))
        }

        Component {
            id: poster

            PosterTile {
                id: tile

                required property string key
                required property int season
                required property int year

                // Images start a few a frame, the focused row's first, then
                // the nearest; one shown when the wall starts moving fast is
                // kept, and none start while it does.
                property bool taken: false
                readonly property bool wanted: nav.visible && (taken || !nav.fast)
                readonly property real priority: {
                    const at = media.currentIndex
                    const rows = Math.floor(index / nav.columns) - Math.floor(at / nav.columns)
                    return Math.abs(rows) * 16 + (rows < 0 ? 8 : 0) + Math.abs(index % nav.columns - at % nav.columns)
                }
                admitted: false
                mosaic: mediaType !== "season" ? [] : season >= 0 ? nav.showPoster
                        : nav.seasonPosters.length > 0 ? nav.seasonPosters : nav.showPoster
                caption: nav.captioned && year > 0 ? String(year) : ""
                onWantedChanged: wanted ? images.request(tile) : images.release(tile)
                onImageChanged: if (wanted) images.request(tile)
                Component.onCompleted: if (wanted) images.request(tile)
                Connections {
                    target: nav
                    function onFastChanged() { if (nav.fast) tile.taken = nav.visible }
                }
                GridView.onReused: {
                    taken = false
                    wanted ? images.request(tile) : images.release(tile)
                }
                // keeps its image until another row takes it over
                GridView.onPooled: images.withdraw(tile)

                property int flipAt: -1
                property bool fresh: false
                property real flipX: 0
                property real flipY: 0
                readonly property bool flipping: flipAt === nav.flipGeneration

                width: nav.tileSize.width
                height: nav.tileSize.height
                lit: index === media.currentIndex && nav.activeFocus
                opacity: nav.drillKey === key || Handoff.taken && Handoff.key === key ? 0
                         : wall.fade(tile) * (flipping && fresh ? nav.flip : 1)
                visible: opacity > 0
                transform: Translate {
                    x: tile.flipping ? tile.flipX * (1 - nav.flip) : 0
                    y: tile.flipping ? tile.flipY * (1 - nav.flip) : 0
                }
            }
        }

        Component {
            id: episodeRow

            EpisodeRow {
                id: episodeTile

                required property string key

                // as the posters'
                property bool taken: false
                readonly property bool wanted: nav.visible && (taken || !nav.fast)
                readonly property real priority: Math.abs(index - media.currentIndex)
                admitted: false
                onWantedChanged: wanted ? images.request(episodeTile) : images.release(episodeTile)
                onImageChanged: if (wanted) images.request(episodeTile)
                Component.onCompleted: if (wanted) images.request(episodeTile)
                Connections {
                    target: nav
                    function onFastChanged() { if (nav.fast) episodeTile.taken = nav.visible }
                }
                GridView.onReused: {
                    taken = false
                    wanted ? images.request(episodeTile) : images.release(episodeTile)
                }
                GridView.onPooled: images.withdraw(episodeTile)

                property int flipAt: -1
                property bool fresh: false
                property real flipX: 0
                property real flipY: 0
                readonly property bool flipping: flipAt === nav.flipGeneration

                // a re-sort can give this row another item at the same index
                item: { key; return media.itemAt(index) }
                nextUp: index === nav.episodeState.next
                seasonShown: nav.episodeState.seasons > 1
                showShown: nav.episodeState.shows > 1
                width: nav.tileSize.width
                height: nav.tileSize.height
                lit: index === media.currentIndex && nav.activeFocus
                opacity: Handoff.taken && Handoff.key === key ? 0
                         : wall.fade(episodeTile) * (flipping && fresh ? nav.flip : 1)
                visible: opacity > 0
                transform: Translate {
                    x: episodeTile.flipping ? episodeTile.flipX * (1 - nav.flip) : 0
                    y: episodeTile.flipping ? episodeTile.flipY * (1 - nav.flip) : 0
                }
            }
        }

        Component {
            id: category

            CategoryTile {
                id: card

                required property string key

                property int flipAt: -1
                property bool fresh: false
                property real flipX: 0
                property real flipY: 0
                readonly property bool flipping: flipAt === nav.flipGeneration

                width: nav.tileSize.width
                height: nav.tileSize.height
                lit: index === media.currentIndex && nav.activeFocus
                opacity: wall.fade(card) * (flipping && fresh ? nav.flip : 1)
                visible: opacity > 0
                transform: Translate {
                    x: card.flipping ? card.flipX * (1 - nav.flip) : 0
                    y: card.flipping ? card.flipY * (1 - nav.flip) : 0
                }
            }
        }
    }

    // The list's letters, while the wall moves fast and a while after a
    // letter jump; never at rest.
    Delay {
        id: railLinger
        interval: 600
    }

    Item {
        id: rail

        readonly property var letters: media.letters
        readonly property int current: {
            let at = -1
            for (let i = 0; i < letters.length && letters[i].row <= media.currentIndex; ++i)
                at = i
            return at
        }
        readonly property real step: letters.length > 0 ? Math.min(34, height / letters.length) : 0

        x: nav.width - 64
        y: nav.wallTop - 18
        width: 44
        height: nav.height - y - 40
        visible: opacity > 0
        opacity: (nav.fast || railLinger.running) && letters.length > 1 ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Style.quick } }

        Rectangle {
            width: parent.width
            height: rail.step * rail.letters.length
            color: Style.glass
        }

        Rectangle {
            y: rail.current * rail.step
            width: parent.width
            height: rail.step
            visible: rail.current >= 0
            color: Style.accent
        }

        Repeater {
            // by count: letters that change in place keep their delegates
            model: rail.letters.length
            delegate: Text {
                required property int index
                readonly property var modelData: rail.letters[index] || { letter: "", row: 0 }

                y: index * rail.step
                width: rail.width
                height: rail.step
                text: modelData.letter
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                font.family: Style.font
                font.pixelSize: Math.min(22, rail.step * 0.8)
                color: index === rail.current ? Style.text : Style.dimText
            }
        }
    }

    // Going into a show or season, or back out of one: its poster flies
    // from its tile to where the next level shows it (the season's poster
    // beside its episodes, a season's tile, the show's tile), turning into
    // the poster there as it goes. The tile it lands on is hidden until it
    // has.
    property string drillKey: ""
    Item {
        id: drill

        // { x, y, width, height, source, lit }, in the window
        property var from: null
        property var to: null
        property string fromKey
        property real t: 0

        function lerp(a, b) { return a + (b - a) * t }

        // A poster as drawn, a focused one larger by its tile's focus scale.
        function rectOf(x, y, width, height, source, lit) {
            const s = lit ? 1.06 : 1
            return { x: x - width * (s - 1) / 2, y: y - height * (s - 1) / 2,
                     width: width * s, height: height * s, source: source, lit: lit }
        }

        function begin(navigation, tiles) {
            flight.stop()
            vanish.stop()
            opacity = 1
            t = 0
            from = to = null
            fromKey = nav.drillKey = ""
            if (navigation === MediaWindow.Up && nav.episodes) {
                if (!seasonPanel.poster)
                    return
                from = drill.rectOf(seasonPanel.x, seasonPanel.y, seasonPoster.width, seasonPoster.height,
                              seasonPanel.poster, false)
                fromKey = "season"
                landing.restart()
                return
            }
            const it = media.current
            if (!nav.showcase || ![MediaWindow.Down, MediaWindow.Up].includes(navigation)
                || !["tvshow", "season", "set"].includes(it.mediaType) && !(nav.inSet && navigation === MediaWindow.Up))
                return
            const tile = tiles.find(tile => tile.key === it.key)
            if (!tile || !nav.shownImage(tile))
                return
            from = drill.rectOf(tile.x, tile.y, tile.width, tile.height, nav.shownImage(tile), tile.lit)
            fromKey = tile.key
            landing.restart()
        }

        // Once the next level is laid out.
        function land() {
            if (!from || to)
                return
            landing.stop()
            let target = null
            if (nav.episodes && seasonPanel.poster) {
                target = drill.rectOf(seasonPanel.x, seasonPanel.y, seasonPoster.width, seasonPoster.height,
                                seasonPanel.poster, false)
                target.key = "season"
            } else if (nav.showcase && media.currentIndex >= 0) {
                wall.forceLayout()
                const child = wall.itemAtIndex(media.currentIndex)
                if (child && nav.shownImage(child)) {
                    target = drill.rectOf(wall.x + child.x - wall.contentX, wall.y + child.y - wall.contentY,
                                    child.width, child.height, nav.shownImage(child), child.lit)
                    target.key = child.key
                }
            }
            if (!target) {
                vanish.restart()
                return
            }
            to = target
            nav.drillKey = target.key
            flight.restart()
        }

        anchors.fill: parent
        visible: from !== null

        Artwork {
            id: flyingFrom
            readonly property var r: drill.from || { x: 0, y: 0, width: 0, height: 0, source: "", lit: false }
            readonly property var d: drill.to || r
            x: drill.lerp(r.x, d.x)
            y: drill.lerp(r.y, d.y)
            width: r.width
            height: r.height
            transformOrigin: Item.TopLeft
            scale: r.width > 0 ? drill.lerp(1, d.width / r.width) : 1
            radius: 0
            source: r.source
            fill: "transparent"
            fadeIn: false
            lit: r.lit ? 1 - drill.t : 0
        }
        Artwork {
            readonly property var r: drill.to || { x: 0, y: 0, width: 0, height: 0, source: "", lit: false }
            readonly property var s: drill.from || r
            visible: drill.to !== null
            x: drill.lerp(s.x, r.x)
            y: drill.lerp(s.y, r.y)
            width: r.width
            height: r.height
            transformOrigin: Item.TopLeft
            scale: r.width > 0 ? drill.lerp(s.width / r.width, 1) : 1
            radius: 0
            source: r.source
            fill: "transparent"
            fadeIn: false
            lit: r.lit ? drill.t : 0
            opacity: r.source === s.source ? 0 : drill.t
        }

        NumberAnimation {
            id: flight
            target: drill
            property: "t"
            from: 0
            to: 1
            duration: 380
            easing.type: Easing.OutCubic
            onFinished: {
                nav.drillKey = ""
                drill.from = drill.to = null
            }
        }
        // the next level not there in time
        Delay {
            id: landing
            interval: 1500
            onTriggered: if (!drill.to) vanish.restart()
        }
        NumberAnimation {
            id: vanish
            target: drill
            property: "opacity"
            to: 0
            duration: 180
            onFinished: drill.from = null
        }
    }
    Connections {
        target: media
        function onWindowSelected() { Qt.callLater(drill.land) }
    }

    ImageAdmission {
        id: images
        limit: 4
    }

    MediaOptions {
        id: options

        anchors.fill: parent
        focus: open
        media: media
        backdrop: backdrop.item
        views: nav.viewChoices
        viewName: nav.layout
    }

    Keys.onPressed: event => {
        // While the next level loads, Back cancels it and moves wait for it.
        if (media.loading) {
            if (event.key === Qt.Key_Back)
                media.cancelLoad()
            event.accepted = [Qt.Key_Back, Qt.Key_Left, Qt.Key_Right, Qt.Key_Up, Qt.Key_Down,
                              Qt.Key_PageUp, Qt.Key_PageDown, Qt.Key_Home, Qt.Key_End,
                              Qt.Key_Return, Qt.Key_Enter, Qt.Key_Menu, Qt.Key_Info,
                              Qt.Key_MediaPlay].includes(event.key)
            return
        }
        const at = Math.max(0, media.currentIndex)
        const column = at % columns
        const row = Math.floor(at / columns)
        const lastRow = Math.floor((media.count - 1) / columns)
        switch (event.key) {
        case Qt.Key_Left:
            // from the first column, to the options
            event.accepted = true
            if (column > 0)
                move(at - 1, Qt.point(-1, 0), event)
            else if (!event.isAutoRepeat)
                options.open = true
            break
        case Qt.Key_Right:
            event.accepted = column < columns - 1 && at < media.count - 1
            if (event.accepted)
                move(at + 1, Qt.point(1, 0), event)
            break
        case Qt.Key_Up:
            event.accepted = row > 0
            if (event.accepted)
                move(at - Math.min(row, stepsHeld(event)) * columns, Qt.point(0, -1), event)
            break
        case Qt.Key_Down:
            // to a row below, or to its last item
            event.accepted = row < lastRow
            if (event.accepted)
                move(at + Math.min(lastRow - row, stepsHeld(event)) * columns, Qt.point(0, 1), event)
            break
        case Qt.Key_PageUp:
            move(at - pageRows * columns, Qt.point(0, -1), event)
            event.accepted = true
            break
        case Qt.Key_PageDown:
            move(at + pageRows * columns, Qt.point(0, 1), event)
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
            // its Information opens the info dialog
            offerFocused()
            event.accepted = media.count > 0 && media.contextMenu(at)
            break
        case Qt.Key_Info:
            offerFocused()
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

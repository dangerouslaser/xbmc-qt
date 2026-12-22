/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// qtui-when: !Container.Content(musicvideos) + !String.StartsWith(Container.FolderPath,videodb://musicvideos/) + !String.StartsWith(Container.FolderPath,library://video/musicvideos/) | Container.Content(movies) | Container.Content(tvshows) | Container.Content(seasons) | Container.Content(episodes)
import QtQuick
import Kodi

// The video library's movie and TV levels. Films, sets, shows and seasons
// as a showcase: the focused one large at the top over its fanart, the
// poster wall below, its focused row always the first one under the hero;
// or as a wall of posters, dense, the focused one named above it. A
// season's episodes as a list of rows beside its poster. Going into a show
// or a season and back, its poster flies to where the next level shows it.
// Other levels (the library's nodes, genres, years, actors, the Videos
// menu, the sources, the add-ons) as cards under the focused one's name. A
// folder of files as rows of the season's kind, the focused one beside
// them; an add-on's folder, but of films, shows or episodes, as a poster
// wall or as those rows. Kodi's media window
// stays the controller: it lists, sorts and filters, opens, plays and goes
// back; this shows its items, moves its selection, and offers its options
// in a blade from the left.
FocusScope {
    id: nav

    property bool open
    property bool revealing
    // Opening, closing, or changing level while open (Kodi.settling). Kodi
    // waits for a closing window while it is busy: a level change does not
    // hold the close.
    readonly property bool busy: revealing
                                 || open && (departed || arrival.running || fadeThrough.running
                                             || flipAnimation.running)
    // Its key handler answers moves ahead of Kodi's main loop.
    readonly property bool earlyKeys: true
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
        const child = wall ? wall.itemAtIndex(media.currentIndex) : null
        const art = child ? (nav.rows ? child.still : child.artwork) : null
        if (!art || !child.image)
            return
        Handoff.offer(child.key, child.image, art.mapToItem(null, 0, 0, art.width, art.height),
                      Qt.size(art.width, art.height))
    }

    width: 1920
    height: 1080
    focus: true

    onOpenChanged: {
        revealing = true
        revealAnimation.stop()
        revealAnimation.to = open ? 1 : 0
        revealAnimation.duration = open ? 480 : 240
        revealAnimation.easing.type = open ? Easing.OutCubic : Easing.InCubic
        revealAnimation.start()
    }

    // The rows of a previous visit are not shown again: the window gives
    // its list anew when it opens.
    property bool stale: false
    // From when the window is hidden until it has opened again on its items:
    // the hero and backdrop are at the focused item at once, not moving to it.
    property bool opening: true
    function opened() {
        if (!stale && !revealing)
            opening = false
    }
    onVisibleChanged: {
        if (!visible) {
            stale = true
            opening = true
            options.open = false
            repeatEnd.stop()
            repeating = false
            fast = false
        } else {
            releasedTiles = 0
            released = 0
            heroKept = false
        }
    }
    // What the window holds for showing goes after it has been hidden for
    // keepFor ms, or once fullscreen video plays, not in the switch, one part
    // at a time: 1 its levels' images, a few tiles at a time, 2 the backdrop,
    // 3 the hero. Back before then, nothing was let go. Nothing is taken
    // before it is first shown. Under fullscreen video the hero lets go of
    // its images only, so that at the stop it shows its item as it was; it
    // goes keepFor ms after the video, if the window is still hidden.
    property int keepFor: 120000
    property int released: 3
    property bool heroKept: false
    // the kept hero has no images until it has the item Kodi selects
    property bool heroBare: false
    readonly property bool underVideo: Kodi.windows.active === 12005 // fullscreen video
    onUnderVideoChanged: if (underVideo && heroKept) heroBare = true
    // Tiles of each wall, in reading order, that have let go of their images.
    property int releasedTiles: 0
    Component.onCompleted: if (visible) released = 0
    Release {
        pending: !nav.visible && (nav.released < 3 || nav.heroKept && !nav.underVideo)
        delay: nav.keepFor
        now: nav.underVideo
        onStep: nav.releaseStep()
    }

    function releaseStep() {
        if (released === 3) {
            heroKept = false
            heroBare = false
            return
        }
        for (let i = 0; released === 0 && i < levelViews.count; ++i) {
            const view = levelViews.itemAt(i)
            if (view && !view.wall.bare) {
                releasedTiles += 2
                return
            }
        }
        // in this order, so that no tile takes its image back for a moment
        if (released === 2) {
            heroKept = underVideo
            heroBare = underVideo
        }
        ++released
        releasedTiles = 0
    }

    NumberAnimation {
        id: revealAnimation
        target: nav
        property: "reveal"
        onFinished: {
            nav.revealing = false
            nav.opened()
        }
    }

    MediaWindow {
        id: media

        // The window's own choices (a new list, a restored item, a letter
        // jump) are not moves the user should see.
        onWindowSelected: {
            nav.stale = false
            nav.heroBare = false
            nav.opened()
            if (!nav.rearranging && nav.wall)
                nav.wall.place(true)
            if (nav.jumping) {
                nav.jumping = false
                jumpIn.restart()
            }
        }
        // another directory with no fetch before it (a list cached, Home's jump)
        onNavigating: navigation => { if (!nav.departed) nav.depart(navigation) }
        onLevelChanged: nav.arrived()
        onRearranging: {
            nav.flipBefore = nav.tilesOnScreen()
            nav.rearranging = true
            // its tiles wait for their new rows in the pool
            wall.filled = 0
            wall.forceLayout()
        }
        onRearranged: nav.rearrange()
        onLoadingChanged: nav.loadingChanged()
    }

    // Each directory of the window's history has a view of its own (a
    // level), kept as it was while the window is elsewhere: going back, it
    // is there at once, and the rows Kodi gives it change it in place.
    // wall is the live level's, levelView what goes with it.
    property GridView wall: null
    property Item levelView: null
    // The level in front: the live one, or the one the window goes to
    // while it fetches it, if a level has its rows; null while the next
    // level is awaited.
    property QtObject frontLevel: null
    property Item frontView: null
    property bool instant: true
    property bool shownOnce: false
    readonly property QtObject shownLevel: frontLevel || media.level
    readonly property int liveDepth: media.level ? media.level.depth : 0
    // How the level in front came: MediaWindow.Down, Up or Jump.
    property int motion: MediaWindow.Jump
    // The level left is on its way out, from the key press on.
    property bool departed: false
    property int departedTo: MediaWindow.Jump
    // While the next level is awaited: what was drilled into.
    property string awaitedLabel
    property var awaitedShape: null
    readonly property bool awaiting: media.loading && media.loadingPath !== "" && frontLevel === null
    // a folder's rows: they, not the hero, show what is coming
    readonly property bool awaitingRows: awaiting && awaitedShape !== null && awaitedShape.files

    function loadingChanged() {
        if (media.loading) {
            progressDelay.restart()
            // the directory shown, fetched again
            if (media.loadingPath === "") {
                dimDelay.restart()
                return
            }
            depart(media.loadingNavigation)
            bring(media.loadingLevel, media.loadingNavigation)
            return
        }
        dimDelay.stop()
        progressDelay.stop()
        dimmed = false
        progressShown = false
        // cancelled: the level it is on comes back
        if (frontLevel !== media.level) {
            drill.cancel()
            bring(media.level, motion === MediaWindow.Down ? MediaWindow.Up
                               : motion === MediaWindow.Up ? MediaWindow.Down : MediaWindow.Jump)
        }
        departed = false
    }

    function depart(navigation) {
        departed = true
        departedTo = navigation
        const it = media.current
        if (navigation === MediaWindow.Down && it.mediaType === "set")
            openedSet = { id: String(it.dbId), plot: it.plot || "", clearlogo: it.art.clearlogo || "" }
        awaitedLabel = navigation === MediaWindow.Down ? Style.plainLabel(it.label) : ""
        const kinds = { tvshow: "seasons", season: "episodes", set: "movies" }
        awaitedShape = navigation === MediaWindow.Down
                       ? shapeOf(kinds[it.mediaType] || "", 0, kinds[it.mediaType] ? "" : it.path || "",
                                 listings[it.path]) : null
        drill.begin(navigation)
    }

    function arrived() {
        if (frontLevel !== media.level)
            bring(media.level, departed ? departedTo : media.navigation)
        if (!media.loading)
            departed = false
    }

    function bring(level, navigation) {
        // the first level, and one the window shows when it opens again, are just there
        instant = !visible || stale || !shownOnce
        shownOnce = shownOnce || level !== null
        motion = navigation
        frontLevel = level
        // a level there at once: the poster lands on it now
        if (level && level !== media.level)
            Qt.callLater(drill.land)
    }

    // The native views of films, sets, shows and seasons, each for the
    // skin's views of its kind: Kodi keeps the one chosen for the content,
    // and with native windows off the skin shows that.
    readonly property var layouts: [
        { name: "Showcase", ids: [54, 51, 53, 501, 502, 50, 55, 504] },
        { name: "Wall", ids: [500, 52] }
    ]
    readonly property real episodesTop: 176
    // How a plugin directory whose content has no native view is listed, by
    // path: as a poster wall when at least half of its first items have a
    // poster, as rows otherwise. Decided once, when its items are there, so
    // that it does not change while it loads or scrolls.
    property var listings: ({})
    function listingOf(level) {
        const path = level.path
        if (listings[path] === undefined && level.count > 0 && /^plugin:\/\//.test(path)) {
            let items = 0, posters = 0
            for (let i = 0; i < level.count && items < 60; ++i) {
                const row = level.get(i)
                if (row.isParentFolder)
                    continue
                ++items
                if (row.art.poster)
                    ++posters
            }
            listings[path] = items > 0 && posters * 2 >= items ? "Wall" : "Rows"
        }
        return listings[path] || ""
    }
    // Kodi's second label of a file or an add-on's item, but for a running
    // time, which the rows give in minutes.
    function detailOf(label2) {
        return /^\d+(:\d\d)+$/.test(label2) ? "" : label2
    }
    // How a level of that content, view and path is laid out; listing, a
    // plugin directory's, as listingOf() gives it.
    function shapeOf(content, viewId, path, listing) {
        const episodes = content === "episodes"
        const mapped = episodes || ["movies", "sets", "tvshows", "seasons"].includes(content)
        const plugin = !mapped && /^plugin:\/\//.test(path)
        // a folder of files (a source's, even one the library scanned, or a
        // playlist folder's), not the library's or Kodi's own nodes, nor a
        // smart playlist, which lists the library; a plugin's not listed as a wall
        const files = !episodes && path !== "" && !/^(videodb|library|addons|sources|plugin):\/\//.test(path)
                      && !/\.xsp\/?$/i.test(path) || plugin && listing !== "Wall"
        const showcase = !files && (mapped || plugin)
        const rows = episodes || files
        // a set's films (videodb://movies/sets/<id>/), under the set's hero
        const set = /^videodb:\/\/movies\/sets\/(\d+)\//.exec(path)
        const setId = content === "movies" && set ? set[1] : ""
        const found = layouts.find(l => l.ids.includes(viewId))
        const layout = episodes ? "Episodes" : files ? "Rows" : !showcase ? "Cards" : plugin ? "Wall"
                       : found ? found.name : "Showcase"
        const dense = layout === "Wall"
        // each film's year under it
        const captioned = setId !== "" && !dense
        const tileSize = episodes ? Qt.size(1180, 184) : files ? Qt.size(1180, 112) : dense ? Qt.size(172, 258)
                         : showcase ? Qt.size(192, 288) : Qt.size(300, 170)
        return {
            showcase: showcase, episodes: episodes, files: files, rows: rows, plugin: plugin, setId: setId, layout: layout,
            dense: dense, captioned: captioned, heroless: dense || rows, tileSize: tileSize,
            columns: rows ? 1 : dense ? 9 : showcase ? 8 : 5,
            gap: rows ? 0 : dense ? 20 : Style.gap,
            wallTop: rows ? episodesTop : dense ? 156 : 452,
            rowHeight: tileSize.height + (episodes ? 16 : files ? 12 : dense ? 24 : 30) + (captioned ? 34 : 0)
        }
    }
    // The level in front's.
    readonly property var shape: shownLevel ? shapeOf(shownLevel.content, shownLevel.view.id, shownLevel.path,
                                                      listingOf(shownLevel))
                                            : shapeOf("", 0, "")
    readonly property bool showcase: shape.showcase
    readonly property bool episodes: shape.episodes
    readonly property bool rows: shape.rows
    readonly property string setId: shape.setId
    readonly property bool inSet: setId !== ""
    readonly property bool captioned: shape.captioned
    readonly property string layout: shape.layout
    readonly property var viewChoices: {
        if (!showcase || shape.plugin)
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
    readonly property bool dense: shape.dense
    // The rows start at the top, under no hero.
    readonly property bool heroless: shape.heroless
    // Another view of the same rows rises in.
    property string shownLayout
    property QtObject layoutLevel: null
    onShownLevelChanged: {
        Qt.callLater(() => { layoutLevel = shownLevel })
        Qt.callLater(collectSet)
    }
    onLayoutChanged: {
        if (layoutLevel === shownLevel && ["Showcase", "Wall"].includes(shownLayout)
            && ["Showcase", "Wall"].includes(layout)) {
            leaving = MediaWindow.Jump
            arrive = 0
            arrival.restart()
        }
        shownLayout = layout
        // once the measures follow the view
        if (wall)
            Qt.callLater(wall.place, true)
    }

    readonly property int columns: shape.columns
    readonly property size tileSize: shape.tileSize
    readonly property real gap: shape.gap
    readonly property real wallTop: shape.wallTop
    readonly property real rowHeight: shape.rowHeight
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
        opening = false
        direction = towards
        repeating = event.isAutoRepeat
        if (repeating)
            repeatEnd.restart()
        media.currentIndex = to
        if (wall)
            wall.place(false)
    }

    Delay {
        id: repeatEnd
        interval: 250
        onTriggered: {
            nav.repeating = false
            if (!nav.wall || !nav.wall.gliding)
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

    // The focused item of the level in front: the window's, or the one a
    // level shown before it is live was left at.
    readonly property var shownItem: {
        const level = shownLevel
        if (!level || level === media.level)
            return media.current
        return level.itemAt(level.currentIndex)
    }
    readonly property var focusedItem: {
        const it = shownItem
        const level = shownLevel
        if (!media.ready || !level || level.currentIndex < 0 || !it || !it.key)
            return null
        const season = it.mediaType === "season"
        const show = level.properties.showtitle || it.tvShowTitle
        return {
            key: it.key, kind: showcase ? "poster" : "category", mediaType: it.mediaType,
            label: Style.plainLabel(it.label), label2: it.label2,
            // a season under its show's name and logo
            title: season && show ? show : it.title,
            tvShowTitle: it.tvShowTitle, season: it.season, episode: it.episode,
            art: season && !it.art.clearlogo && level.art["tvshow.clearlogo"]
                 ? Object.assign({ clearlogo: level.art["tvshow.clearlogo"] }, it.art) : it.art,
            // a set's is its newest film's
            year: it.mediaType === "set" ? 0 : it.year,
            rating: it.rating, duration: it.duration, genre: it.genre, mpaa: it.mpaa,
            plot: it.plot || (season ? level.properties.showplot || "" : ""),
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
        const level = shownLevel
        if (!inSet || !level)
            return
        const state = { films: 0, watched: 0, from: 0, to: 0 }
        for (let i = 0; i < level.count; ++i) {
            const row = level.get(i)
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
        const level = shownLevel
        const name = Style.plainLabel(level.label)
        return {
            key: "db:set:" + setId, kind: "poster", mediaType: "set", label: name, title: name,
            art: { clearlogo: level.art["set.clearlogo"] || (opened ? opened.clearlogo : ""),
                   fanart: level.art["set.fanart"] || (focusedItem ? focusedItem.art.fanart || "" : "") },
            plot: opened ? opened.plot : "",
            lead: [films(state.films), years].filter(part => part).join("  ·  "),
            watched: watchedLine({ totalEpisodes: state.films, watchedEpisodes: state.watched }),
            year: 0, rating: 0, duration: 0, resumePercent: 0, badges: []
        }
    }
    onInSetChanged: Qt.callLater(collectSet)
    Connections {
        target: nav.inSet ? nav.shownLevel : null
        function onModelReset() { Qt.callLater(nav.collectSet) }
        function onRowsInserted() { Qt.callLater(nav.collectSet) }
        function onRowsRemoved() { Qt.callLater(nav.collectSet) }
        function onDataChanged() { Qt.callLater(nav.collectSet) }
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
        active: nav.released < 2
        opacity: 0.35 + 0.65 * nav.reveal
        sourceComponent: Backdrop {
            instant: nav.opening
            fanart: nav.stale ? "" : nav.lent && Handoff.fanart ? Handoff.fanart
                                     : nav.heroItem && (nav.heroItem.art.fanart || nav.heroItem.art.landscape)
                                       || (nav.shownLevel ? nav.shownLevel.art["tvshow.fanart"] || "" : "")
            // The heading and the hero's text, the wall's caption or the
            // season's, from the top left; the clock.
            textArea: {
                if (nav.lent)
                    return Handoff.textArea
                const panel = nav.frontView ? (nav.episodes ? nav.frontView.seasonPanel : nav.frontView.filePanel) : null
                if (nav.rows && panel)
                    return Qt.rect(0, 0, (panel.x + panel.width) / width, (panel.y + panel.height) / height)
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
            headerArea: nav.rows && nav.frontView
                        ? Qt.rect(nav.frontView.wall.x / width, nav.frontView.wall.y / height,
                                  nav.frontView.wall.width / width, 1 - nav.frontView.wall.y / height)
                        : Qt.rect(0, 0, 0, 0)
        }
    }

    Text {
        id: heading
        x: nav.dense && nav.frontView ? nav.frontView.wall.x : 96
        y: 22
        opacity: nav.shown
        visible: !nav.stale
        text: nav.awaiting ? nav.awaitedLabel
              : !nav.shownLevel ? ""
              : (Style.plainLabel(nav.shownLevel.label) || Kodi.localize(3)) + (nav.shownLevel.count > 0 ? "  ·  " + nav.shownLevel.count : "")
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
        text: visible ? Kodi.clock.time : ""
        font.family: Style.thinFont
        font.pixelSize: 56
        color: Style.text
    }

    // The wall's caption: the focused film's name and what it is.
    Column {
        id: caption

        x: nav.frontView ? nav.frontView.wall.x : 96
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
        active: nav.released < 3 || nav.heroKept
        visible: !nav.stale && !nav.heroless && !nav.awaitingRows
        opacity: nav.shown
        sourceComponent: Hero {
            item: nav.heroless ? null : nav.heroItem
            instant: nav.opening
            direction: nav.direction
            repeating: nav.repeating || nav.fast
            bare: nav.heroBare
        }
    }

    // A list of Kodi's with nothing in it (no video add-ons): that it is empty,
    // where the hero would name the focused one.
    Text {
        x: 96
        y: nav.wallTop - 28 - height
        visible: !nav.stale && !nav.awaiting && !media.loading && !nav.showcase && !nav.rows
                 && nav.shownLevel !== null && nav.shownLevel.count === 0
        opacity: nav.shown
        text: Kodi.localize(504)
        font.family: Style.boldFont
        font.bold: true
        font.pixelSize: 64
        color: Style.dimText
    }

    // The image a tile shows, for the drill.
    function shownImage(tile) {
        return tile.image || (tile.mosaic && tile.mosaic.length === 1 ? tile.mosaic[0] : "")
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
        x: nav.awaitingRows ? nav.width - 96 - nav.awaitedShape.tileSize.width : 96
        y: (nav.awaitingRows ? nav.awaitedShape.wallTop : nav.wallTop) - 18
        width: nav.width - 96 - x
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

    // A level slow to come (a source on the network): its frame, the tiles
    // it will have as placeholders, under what was drilled into.
    Item {
        id: placeholder

        readonly property var shape: nav.awaitedShape || nav.shapeOf("", 0, "")

        anchors.fill: parent
        visible: opacity > 0
        opacity: nav.awaiting && nav.progressShown ? nav.shown : 0
        Behavior on opacity { NumberAnimation { duration: Style.quick } }

        Repeater {
            model: placeholder.visible ? placeholder.shape.columns * (placeholder.shape.rows ? 4 : 2) : 0
            delegate: Rectangle {
                required property int index
                readonly property var shape: placeholder.shape
                readonly property real cell: shape.tileSize.width + shape.gap

                x: (shape.rows ? nav.width - 96 - cell : (nav.width - shape.columns * cell + shape.gap) / 2)
                   + index % shape.columns * cell
                y: shape.wallTop + Math.floor(index / shape.columns) * shape.rowHeight
                width: shape.tileSize.width
                height: shape.tileSize.height
                color: Style.glass
            }
        }
    }

    // Rows rearranged: the tiles that leave stay as they were while the
    // rows come in, and fade.
    property int leaving: MediaWindow.Jump
    property real arrive: 1

    // Each tile on screen, with where it is in the window.
    function forTilesOnScreen(visit) {
        if (stale || !wall || wall.opacity <= 0)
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
            kind: nav.rows ? "episode" : nav.showcase ? "poster" : "category",
            label: child.label, art: child.art, lit: child.lit,
            resumePercent: child.resumePercent || 0, mediaType: child.mediaType || "",
            playCount: child.playCount || 0, totalEpisodes: child.totalEpisodes || 0,
            watchedEpisodes: child.watchedEpisodes || 0, image: child.image || "", mosaic: child.mosaic || [],
            caption: child.caption || "",
            title: child.title || "", tvShowTitle: child.tvShowTitle || "",
            season: child.season === undefined ? -1 : child.season,
            episode: child.episode === undefined ? -1 : child.episode,
            duration: child.duration || 0, rating: child.rating || 0, item: child.item || null,
            nextUp: !!child.nextUp, seasonShown: !!child.seasonShown, showShown: !!child.showShown,
            detail: child.detail || "", icon: child.icon || "", folder: !!child.folder
        }))
        return tiles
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
                        detail: tile.detail
                        icon: tile.icon || Style.typeIcon("episode")
                        folder: tile.folder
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

    ItemActions {
        media: media
        row: Math.max(0, media.currentIndex)
        enabled: nav.activeFocus && nav.visible && !options.open && media.count > 0
        // queue, play next, delete
        clicks: [34, 251, 80]
        jumps: false
    }

    // A level's view: its wall, and beside a season's episodes the season.
    // It comes in when its level is put in front, and goes when another is:
    // going in, the level left recedes and the next rises; going back, the
    // level left sinks and the one before grows back. Only the levels in
    // sight, the live one and the two before it hold their images (a level
    // given its images while hidden uploads them all in the frame it shows);
    // the others keep their delegates.
    Repeater {
        id: levelViews
        model: media.levels
        delegate: Item {
            id: levelView

            required property var level
            readonly property var shape: nav.shapeOf(level.content, level.view.id, level.path, nav.listingOf(level))
            readonly property bool front: nav.frontLevel === level
            readonly property bool imaged: nav.released < 1 && (presence > 0 || level.live
                                                           || level.depth >= 0 && level.depth >= nav.liveDepth - 2)
            // its current tile shows focus: in front, or live while the next is awaited
            readonly property bool focused: nav.activeFocus && (front || level.live && nav.frontLevel === null)
            readonly property alias wall: wall
            readonly property Item seasonPanel: panel.item
            readonly property Item filePanel: filesPanel.item
            // 0..1, how far it is in; how it came or went
            property real presence: 0
            property int motion: MediaWindow.Jump
            property bool arriving: false
            // its first screen is made: the wall filled in, the season panel there
            readonly property bool ready: (wall.filled < 0 || level.count === 0)
                                          && (!shape.episodes || panel.status === Loader.Ready)
            // in front at once, once ready
            property bool held: false
            onReadyChanged: {
                if (!ready)
                    return
                if (held)
                    presence = 1
                else if (comeIn.paused)
                    comeIn.resume()
                held = false
            }

            width: nav.width
            height: nav.height
            visible: presence > 0
            opacity: presence
            transform: [
                Translate {
                    y: levelView.arriving ? (levelView.motion === MediaWindow.Up ? 0 : (1 - levelView.presence) * 24)
                                          : (levelView.motion === MediaWindow.Up ? 24 * (1 - levelView.presence) : 0)
                },
                Scale {
                    readonly property real s: levelView.arriving
                                              ? (levelView.motion === MediaWindow.Up ? 0.97 + 0.03 * levelView.presence : 1)
                                              : (levelView.motion === MediaWindow.Down ? 1 - 0.04 * (1 - levelView.presence) : 1)
                    origin.x: levelView.arriving ? wall.x + wall.width / 2 : levelView.width / 2
                    origin.y: levelView.arriving ? wall.y + levelView.shape.rowHeight * 2 : levelView.height / 2
                    xScale: s
                    yScale: s
                }
            ]

            function present() {
                motion = nav.motion
                arriving = front
                comeIn.stop()
                goOut.stop()
                if (front)
                    nav.frontView = levelView
                held = nav.instant && front && !ready
                if (nav.instant)
                    presence = front && ready ? 1 : 0
                else
                    (front ? comeIn : goOut).restart()
            }
            onFrontChanged: present()
            function adopt() {
                if (!level.live)
                    return
                nav.wall = wall
                nav.levelView = levelView
            }
            Component.onCompleted: {
                adopt()
                if (front)
                    present()
                rowsChanged()
            }
            Connections {
                target: levelView.level
                function onLiveChanged() { levelView.adopt() }
                function onModelReset() { levelView.rowsChanged() }
                function onRowsInserted() { levelView.rowsChanged() }
                function onRowsRemoved() { levelView.rowsChanged() }
                function onDataChanged() { levelView.rowsChanged() }
                function onLayoutChanged() { levelView.rowsChanged() }
                function onDirectoryChanged() { levelView.rowsChanged() }
            }
            function rowsChanged() {
                Qt.callLater(countEpisodes)
                Qt.callLater(collectSeasons)
            }

            SequentialAnimation {
                id: comeIn
                PauseAnimation { duration: 60 }
                // until its first screen is made
                ScriptAction { script: if (!levelView.ready) comeIn.pause() }
                NumberAnimation {
                    target: levelView
                    property: "presence"
                    to: 1
                    duration: Style.move
                    easing.type: Easing.OutCubic
                }
            }
            NumberAnimation {
                id: goOut
                target: levelView
                property: "presence"
                to: 0
                duration: 220
                easing.type: Easing.InCubic
            }

        // A season's episodes: how many are watched, and the one to watch next,
        // the one partly watched or else the first unwatched after the last
        // watched, in the order they aired (next, its index; -1 for none); what
        // the season panel shows.
        property var episodeState: ({ watched: 0, total: 0, next: -1, nextRow: null, seasons: 0, season: -1,
                                      shows: 0, show: "", label: "" })
        function countEpisodes() {
            if (!shape.episodes)
                return
            const state = { watched: 0, total: 0, next: -1, nextRow: null, seasons: 0, season: -1, shows: 0,
                            show: level.properties.showtitle || "" }
            const seasons = new Set(), shows = new Set()
            let resumed = -1, lastWatched = -1
            const list = []
            for (let i = 0; i < level.count; ++i) {
                const row = level.get(i)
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
            state.nextRow = next ? level.get(next.index) : null
            // a show of one season opens on its episodes, under the show's name
            state.label = state.season > 0 && level.label === state.show ? "Season " + state.season : Style.plainLabel(level.label)
            episodeState = state
        }
        // A show's season posters, by season, for its "All seasons" tile when
        // that has none of its own; the show's poster for a season without one.
        property var seasonPosters: []
        readonly property var showPoster: level.art["tvshow.poster"] ? [level.art["tvshow.poster"]] : []
        function collectSeasons() {
            if (level.content !== "seasons")
                return
            const seasons = []
            for (let i = 0; i < level.count; ++i) {
                const row = level.get(i)
                if (row.mediaType === "season" && row.season >= 0 && row.art.poster)
                    seasons.push(row)
            }
            seasons.sort((a, b) => a.season - b.season)
            seasonPosters = seasons.slice(0, 4).map(row => row.art.poster)
        }


        // Beside a folder's rows, the focused one: its picture, its whole name
        // and what Kodi says of it; in an empty folder, that it is empty.
        Loader {
            id: filesPanel
            active: levelView.shape.files
            visible: !nav.stale
            opacity: nav.shown
            sourceComponent: Column {
                readonly property var it: levelView.level.live ? media.current
                                                               : levelView.level.itemAt(levelView.level.currentIndex)
                readonly property bool shown: !!it && !!it.key && levelView.level.currentIndex >= 0
                readonly property bool empty: levelView.level.count === 0

                x: 96
                y: nav.episodesTop
                width: 480
                spacing: 18
                visible: shown || empty

                Artwork {
                    width: 480
                    height: 270
                    radius: 0
                    source: parent.shown ? parent.it.art.thumb || parent.it.art.fanart || "" : ""
                    fallbackIcon: !parent.shown ? "DefaultFolder.png"
                                  : parent.it.art.icon || (parent.it.isFolder ? "DefaultFolder.png" : "DefaultVideo.png")
                    progress: parent.shown && parent.it.resumePercent > 0 ? parent.it.resumePercent / 100 : -1
                }
                Text {
                    width: parent.width
                    text: parent.shown ? Style.plainLabel(parent.it.label) : Kodi.localize(504)
                    wrapMode: Text.Wrap
                    maximumLineCount: 4
                    elide: Text.ElideRight
                    font.family: Style.boldFont
                    font.bold: true
                    font.pixelSize: 34
                    color: Style.text
                }
                Text {
                    width: parent.width
                    visible: text !== ""
                    text: {
                        const it = parent.it
                        if (!it || !parent.shown)
                            return ""
                        const parts = []
                        if (it.duration > 0)
                            parts.push(Math.round(it.duration / 60) + " min")
                        if (nav.detailOf(it.label2))
                            parts.push(nav.detailOf(it.label2))
                        if (it.playCount > 0 && it.resumePercent <= 0)
                            parts.push(Kodi.localize(16102))
                        return parts.join("  ·  ")
                    }
                    elide: Text.ElideRight
                    font.family: Style.font
                    font.pixelSize: 25
                    color: "#d8f0f0f0"
                }
            }
        }

        // The season the episodes are of: its poster (where the drill lands),
        // its show, how much of it is watched and what is next.
        Loader {
            id: panel
            active: levelView.shape.episodes
            asynchronous: true
            onLoaded: if (drill.waiting && levelView.level === nav.frontLevel) drill.land()
            visible: !nav.stale
            opacity: nav.shown
            sourceComponent: Column {
            id: seasonPanel

            // the directory's, there before its rows are counted: the drill lands on it
            readonly property string poster: levelView.level.art["season.poster"]
                                             || levelView.level.art["tvshow.poster"] || ""
            readonly property string logo: levelView.level.art["tvshow.clearlogo"] || ""
            readonly property string show: levelView.level.properties.showtitle || ""
            readonly property var next: levelView.episodeState.nextRow
            readonly property alias seasonPoster: seasonPoster

            x: 96
            y: nav.episodesTop
            width: 500
            spacing: 18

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
                text: levelView.episodeState.label + (levelView.episodeState.total > 0 ? "  ·  " + nav.episodeCount(levelView.episodeState.total) : "")
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 27
                color: "#d8f0f0f0"
            }

            Row {
                readonly property var counts: levelView.episodeState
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
                        + (levelView.episodeState.seasons > 1 ? "S" + seasonPanel.next.season + " " : "")
                        + "E" + seasonPanel.next.episode + "  " + (seasonPanel.next.title || seasonPanel.next.label)
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 23
                color: Style.accent
            }
        }
        }

            GridView {
                id: wall
                layer.enabled: options.open && levelView.level.live
                layer.live: !nav.frozen

                // The row above the focused one scrolls up beneath the hero and fades;
                // in the dense wall it scrolls out at the top.
                readonly property var level: levelView.level
                readonly property var shape: levelView.shape
                readonly property bool gliding: speed.running
                readonly property int pageRows: Math.max(1, (shape.heroless ? Math.floor : Math.round)((nav.height - shape.wallTop) / shape.rowHeight))

                x: shape.rows ? nav.width - 96 - cellWidth : (nav.width - shape.columns * cellWidth + shape.gap) / 2
                y: shape.heroless ? shape.wallTop : shape.wallTop - shape.rowHeight
                width: shape.columns * cellWidth
                height: nav.height - y
                opacity: nav.stale ? 0 : nav.shown * (level.live ? nav.dim * nav.arrive * nav.jump * nav.thaw : 1)
                transform: Translate {
                    y: (1 - nav.reveal) * 60 + (wall.level.live ? (1 - nav.jump) * 16 + (1 - nav.arrive) * 24 : 0)
                }

                cellWidth: shape.tileSize.width + shape.gap
                cellHeight: shape.rowHeight
                topMargin: shape.heroless ? 0 : shape.rowHeight
                bottomMargin: height
                interactive: false
                reuseItems: true
                cacheBuffer: filled < 0 ? shape.rowHeight : 0
                highlightFollowsCurrentItem: false
                currentIndex: -1
                keyNavigationEnabled: false
                model: level
                delegate: shape.rows ? episodeRow : shape.showcase ? poster : category

                // Where contentY is headed, from the first row: the focused row a row
                // below the top. The first row is not always at 0: rows rearranged
                // out of sight move it.
                property real scroll: -shape.rowHeight
                onScrollChanged: {
                    contentY = originY + scroll
                    if (scrollBehavior.enabled && !speed.running)
                        speed.begin()
                }

                // Where scroll goes for the focused row.
                function placement() {
                    const row = Math.floor(Math.max(0, level.currentIndex) / shape.columns)
                    // the dense wall and the episodes stay full at their end
                    const last = Math.floor((level.count - 1) / shape.columns)
                    // cards that all fit under the hero do not move
                    const still = shape.layout === "Cards" && last < pageRows
                    return (shape.heroless ? Math.max(0, Math.min(row - 1, last - pageRows + 1)) : still ? -1 : row - 1)
                           * shape.rowHeight
                }

                function place(instant) {
                    const to = placement()
                    // laid out from the rows it goes to, not from those it was on; one
                    // filling in is laid out from where it is, a row at a time
                    if (instant && level.count > 0 && filled < 0) {
                        if (to < 0)
                            positionViewAtBeginning()
                        else
                            positionViewAtIndex(Math.round(to / shape.rowHeight) * shape.columns, GridView.Beginning)
                    }
                    scrollBehavior.enabled = !instant
                    scroll = to
                    scrollBehavior.enabled = true
                    // the view moves itself back to its start when its rows are reset
                    if (instant)
                        contentY = originY + to
                }

                Connections {
                    target: wall.level
                    function onModelReset() {
                        if (!nav.rearranging || !wall.level.live)
                            wall.place(true)
                    }
                    // rows given to it anew fill it in over the frames before it comes in
                    function onCountChanged() {
                        if (wall.level.count === 0)
                            wall.filled = 0
                        else if (wall.filled >= 0 && wall.shape.episodes)
                            wall.askFirstScreen()
                    }
                }
                Component.onCompleted: if (level.count === 0) filled = 0

                // An episode's labels the first screen's rows show, asked while Kodi
                // gives the rows, so that its rows have them when they are made.
                function askFirstScreen() {
                    const first = Math.round(placement() / shape.rowHeight) * shape.columns
                    const last = Math.min(level.count, first + (pageRows + 2) * shape.columns)
                    for (let i = Math.max(0, first); i < last; ++i) {
                        level.infoLater(i, "ListItem.Premiered")
                        level.infoLater(i, "ListItem.Plot")
                    }
                }

                // How many rows from the top it lays out while it fills in; -1 all.
                // With none it is placed on its first rows.
                property int filled: -1
                // A view keeps the rows that touch where it lays out, and one item at
                // least: for none, where it lays out ends rows before it begins.
                displayMarginBeginning: filled === 0 ? -3 * shape.rowHeight : 0
                displayMarginEnd: filled < 0 ? 0 : filled * shape.rowHeight - height
                FrameAnimation {
                    running: wall.filled >= 0 && !nav.rearranging && wall.level.count > 0
                    onTriggered: {
                        // a row of tiles a frame
                        ++wall.filled
                        if (wall.filled * wall.shape.rowHeight >= wall.height)
                            wall.filled = -1
                        if (drill.waiting && wall.level === nav.frontLevel)
                            drill.land()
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
                        const rows = moved / time * 1000 / wall.shape.rowHeight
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

                // Whether a tile keeps its image; counted in reading order from the
                // first row made.
                function holds(tile) {
                    return levelView.imaged && (nav.releasedTiles === 0
                        || Math.floor((tile.y - contentY + cacheBuffer) / cellHeight) * shape.columns
                           + tile.index % shape.columns >= nav.releasedTiles)
                }
                // Every tile made has let go.
                readonly property bool bare: !levelView.imaged || count === 0
                    || nav.releasedTiles >= shape.columns * (Math.ceil((height + 2 * cacheBuffer) / cellHeight) + 1)

                // Up to the hero's edge a row shows whole; beneath it, it fades. The
                // dense wall's and the episodes' top row fades as it leaves.
                function fade(item) {
                    if (shape.heroless)
                        return Math.max(0, Math.min(1, 1 + (item.y - contentY) / (shape.rowHeight * 0.3)))
                    return Math.max(0, Math.min(1, (item.y - contentY - 40) / (shape.rowHeight - 40)))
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
                        readonly property bool wanted: wall.holds(tile) && (taken || !nav.fast)
                        readonly property real priority: {
                            const at = wall.level.currentIndex
                            const columns = wall.shape.columns
                            const rows = Math.floor(index / columns) - Math.floor(at / columns)
                            return Math.abs(rows) * 16 + (rows < 0 ? 8 : 0) + Math.abs(index % columns - at % columns)
                        }
                        admitted: false
                        named: true
                        mosaic: mediaType !== "season" ? [] : season >= 0 ? levelView.showPoster
                                : levelView.seasonPosters.length > 0 ? levelView.seasonPosters : levelView.showPoster
                        caption: wall.shape.captioned && year > 0 ? String(year) : ""
                        onWantedChanged: wanted ? images.request(tile) : images.release(tile)
                        onImageChanged: if (wanted) images.request(tile)
                        Component.onCompleted: if (wanted) images.request(tile)
                        Connections {
                            target: nav
                            function onFastChanged() { if (nav.fast) tile.taken = levelView.imaged }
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

                        width: wall.shape.tileSize.width
                        height: wall.shape.tileSize.height
                        lit: index === wall.level.currentIndex && levelView.focused
                        // Not in the opacity, which the moving wall evaluates every frame:
                        // each key read there is a new string for the collector.
                        readonly property bool away: nav.drillKey === key || nav.liftedKey === key
                                                     || Handoff.taken && Handoff.key === key
                        opacity: away ? 0 : wall.fade(tile) * (flipping && fresh ? nav.flip : 1)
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
                        required property string label2
                        required property bool isFolder

                        // as the posters'
                        property bool taken: false
                        readonly property bool wanted: wall.holds(episodeTile) && (taken || !nav.fast)
                        readonly property real priority: Math.abs(index - wall.level.currentIndex)
                        admitted: false
                        onWantedChanged: wanted ? images.request(episodeTile) : images.release(episodeTile)
                        onImageChanged: if (wanted) images.request(episodeTile)
                        Component.onCompleted: if (wanted) images.request(episodeTile)
                        Connections {
                            target: nav
                            function onFastChanged() { if (nav.fast) episodeTile.taken = levelView.imaged }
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
                        item: {
                            if (!wall.shape.episodes)
                                return null
                            key; wall.level.infoRevision
                            return { premiered: wall.level.infoLater(index, "ListItem.Premiered"),
                                     plot: wall.level.infoLater(index, "ListItem.Plot") }
                        }
                        detail: wall.shape.files ? nav.detailOf(label2) : ""
                        icon: wall.shape.files ? art.icon || (isFolder ? "DefaultFolder.png" : "DefaultVideo.png")
                                               : Style.typeIcon("episode")
                        folder: wall.shape.files && isFolder
                        nextUp: index === levelView.episodeState.next
                        seasonShown: levelView.episodeState.seasons > 1
                        showShown: levelView.episodeState.shows > 1
                        width: wall.shape.tileSize.width
                        height: wall.shape.tileSize.height
                        lit: index === wall.level.currentIndex && levelView.focused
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

                        width: wall.shape.tileSize.width
                        height: wall.shape.tileSize.height
                        lit: index === wall.level.currentIndex && levelView.focused
                        opacity: wall.fade(card) * (flipping && fresh ? nav.flip : 1)
                        visible: opacity > 0
                        transform: Translate {
                            x: card.flipping ? card.flipX * (1 - nav.flip) : 0
                            y: card.flipping ? card.flipY * (1 - nav.flip) : 0
                        }
                    }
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

    // Going into a show or season, or back out of one: from the key press,
    // its poster flies from its tile to where the next level shows it (the
    // season's poster beside its episodes, a season's tile, the show's
    // tile), turning into the poster there as it goes. The tile it leaves
    // and the one it lands on are hidden until it has.
    property string drillKey: ""
    // as soon as the poster flying is there to take its place
    readonly property string liftedKey: drill.from && flyingFrom.loaded ? drill.fromKey : ""
    Item {
        id: drill

        // { x, y, width, height, source, lit }, in the window
        property var from: null
        property var to: null
        property string fromKey
        property real t: 0
        // to land on a tile of a level still filling in
        property bool waiting: false

        function lerp(a, b) { return a + (b - a) * t }

        // A poster as drawn, a focused one larger by its tile's focus scale.
        function rectOf(x, y, width, height, source, lit) {
            const s = lit ? 1.06 : 1
            return { x: x - width * (s - 1) / 2, y: y - height * (s - 1) / 2,
                     width: width * s, height: height * s, source: source, lit: lit }
        }

        // The season's poster beside its episodes, in the window.
        function panelRect(panel, lit) {
            return drill.rectOf(panel.x, panel.y, panel.seasonPoster.width, panel.seasonPoster.height,
                                panel.poster, lit)
        }
        // A level's tile at row, as laid out, in the window.
        function tileRect(view, row) {
            const wall = view.wall
            wall.forceLayout()
            const child = wall.itemAtIndex(row)
            if (!child || !nav.shownImage(child) || wall.fade(child) <= 0)
                return null
            const rect = drill.rectOf(wall.x + child.x - wall.contentX, wall.y + child.y - wall.contentY,
                                      child.width, child.height, nav.shownImage(child), row === view.level.currentIndex)
            rect.key = child.key
            return rect
        }

        // From the live level, as it is left.
        function begin(navigation) {
            waiting = false
            flight.stop()
            vanish.stop()
            opacity = 1
            t = 0
            from = to = null
            fromKey = nav.drillKey = ""
            const view = nav.levelView
            if (!view)
                return
            if (navigation === MediaWindow.Up && view.shape.episodes) {
                const panel = view.seasonPanel
                if (!panel || !panel.poster)
                    return
                from = panelRect(panel, false)
                fromKey = "season"
                landing.restart()
                return
            }
            const it = media.current
            if (!view.shape.showcase || ![MediaWindow.Down, MediaWindow.Up].includes(navigation)
                || !["tvshow", "season", "set"].includes(it.mediaType)
                   && !(view.shape.setId !== "" && navigation === MediaWindow.Up))
                return
            const rect = tileRect(view, media.currentIndex)
            if (!rect)
                return
            from = rect
            fromKey = rect.key
            landing.restart()
        }

        // Once the next level is in front and laid out.
        function land() {
            if (!from || to)
                return
            const view = nav.frontView
            if (!view || view.level !== nav.frontLevel)
                return
            landing.stop()
            let target = null
            const panel = view.seasonPanel
            // the season panel is made over frames: it lands once it is there
            waiting = view.shape.episodes && !panel
            if (waiting)
                return
            if (view.shape.episodes && panel && panel.poster) {
                target = panelRect(panel, false)
                target.key = "season"
            } else if (view.shape.showcase && view.level.currentIndex >= 0) {
                target = tileRect(view, view.level.currentIndex)
                // its tiles are made over frames: it lands once its own is
                waiting = !target && view.wall.filled >= 0
                if (waiting)
                    return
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
        // Going nowhere after all (a fetch cancelled).
        function cancel() {
            waiting = false
            landing.stop()
            if (from && !to)
                vanish.restart()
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
        // what the open options decline is Kodi's
        if (options.open) {
            event.accepted = false
            return
        }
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

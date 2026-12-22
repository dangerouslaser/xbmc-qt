/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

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
    // Black over the playing video where it is a window's background.
    readonly property color videoDim: "#bf000000"

    readonly property string font: Kodi.fontFamily("NotoSans-Regular.ttf")
    readonly property string boldFont: Kodi.fontFamily("NotoSans-Regular.bold.ttf")
    readonly property string thinFont: Kodi.fontFamily("Roboto-Thin.ttf")
    readonly property string monoFont: Kodi.fontFamily("NotoMono-Regular.ttf")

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

    // Badges for what a stream is (Kodi.player.video, or the first video and
    // audio stream of a library item): resolution, HDR, audio codec, channels.
    function streamBadges(width, height, hdrType, audioCodec, audioChannels) {
        const list = []
        if (width >= 3200 || height >= 2000)
            list.push("4K")
        else if (width >= 1280 || height >= 720)
            list.push("HD")
        else if (width > 0)
            list.push("SD")
        const hdr = { dolbyvision: "DOLBY VISION", hdr10: "HDR10", hdr10plus: "HDR10+", hlg: "HLG" }
        if (hdr[hdrType])
            list.push(hdr[hdrType])
        const codecs = { truehd: "TrueHD", eac3: "DD+", ac3: "DD", dtshd_ma: "DTS-HD MA",
                         dtshd_hra: "DTS-HD", dca: "DTS", dts: "DTS", flac: "FLAC" }
        if (codecs[audioCodec])
            list.push(codecs[audioCodec])
        const channels = { 8: "7.1", 7: "6.1", 6: "5.1", 2: "STEREO" }
        if (channels[audioChannels])
            list.push(channels[audioChannels])
        return list
    }

    // A playback time in ms as Kodi shows it: h:mm:ss, or m:ss when the whole
    // is shorter than an hour.
    function playTime(ms, totalMs) {
        const s = Math.floor(Math.max(ms, 0) / 1000)
        const h = Math.floor(s / 3600), m = Math.floor(s / 60) % 60, sec = s % 60
        const pad = n => (n < 10 ? "0" : "") + n
        return h > 0 || totalMs >= 3600000 ? h + ":" + pad(m) + ":" + pad(sec) : m + ":" + pad(sec)
    }

    // A time of day (epoch ms) in the region's time format, without seconds.
    function clockOf(ms) {
        const f = Kodi.clock.timeFormat
        if (!f) { // a fixture without the formats: 12 or 24 hours as its clock shows
            const d = new Date(ms)
            const h = d.getHours(), mm = (d.getMinutes() < 10 ? "0" : "") + d.getMinutes()
            return /[AP]M/i.test(Kodi.clock.time) ? ((h + 11) % 12 + 1) + ":" + mm + (h < 12 ? " AM" : " PM")
                                                  : h + ":" + mm
        }
        const d = new Date(ms)
        return formatDate(f, (c, n) => {
            switch (c) {
            case "h": return pad((d.getHours() + 11) % 12 + 1, n)
            case "H": return pad(d.getHours(), n)
            case "m": return pad(d.getMinutes(), n)
            case "s": return null // seconds and what comes before them are left out
            case "x": return d.getHours() < 12 ? Kodi.clock.am : Kodi.clock.pm
            }
        })
    }

    // A date in the region's short date format, as CDateTime::GetAsLocalizedDate() makes it;
    // without the year (and what separates it) unless withYear.
    function dateOf(ms, withYear) {
        const d = new Date(ms)
        let f = Kodi.clock.dateFormat || "MM/DD/YYYY"
        if (!withYear)
            f = f.replace(/[^A-Za-z']*[Yy]+$/, "").replace(/^[Yy]+[^A-Za-z']*/, "")
                 .replace(/([^A-Za-z']*)[Yy]+[^A-Za-z']*/, "$1")
        return formatDate(f, (c, n) => {
            switch (c) {
            case "D": case "d":
                return n <= 2 ? pad(d.getDate(), n) : Kodi.localize((c === "d" ? 40 : 10) + ((d.getDay() + 6) % 7 + 1))
            case "M": case "m":
                return n <= 2 ? pad(d.getMonth() + 1, n) : Kodi.localize((c === "m" ? 50 : 20) + d.getMonth() + 1)
            case "Y": case "y":
                return n <= 2 ? pad(d.getFullYear() % 100, 2) : "" + d.getFullYear()
            }
        })
    }

    // Kodi's date and time masks: runs of a letter, 'quoted' text, the rest as it is. part(c, n)
    // gives a run's text, undefined to keep it, or null to drop it and the character before it.
    function formatDate(f, part) {
        let out = ""
        for (let i = 0; i < f.length;) {
            const c = f[i]
            if (c === "'") {
                const end = f.indexOf("'", i + 1)
                out += f.slice(i + 1, end < 0 ? f.length : end)
                i = end < 0 ? f.length : end + 1
                continue
            }
            let n = 1
            while (f[i + n] === c)
                ++n
            const text = part(c, n)
            if (text === null)
                out = out.slice(0, -1)
            else
                out += text === undefined ? f.substr(i, n) : text
            i += n
        }
        return out.trim()
    }
    function pad(v, n) {
        return n >= 2 && v < 10 ? "0" + v : "" + v
    }

    // A span as whole minutes: "4 min".
    function minutes(ms) {
        return Kodi.localize(14044).replace("{0:d}", Math.round(Math.max(ms, 0) / 60000))
    }

    // Kodi's formatting as StyledText: bold and italics kept, the rest of its tags dropped
    function styledText(text) {
        return text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
                   .replace(/\[(\/?)([BI])\]/gi, (m, slash, tag) => "<" + slash + tag.toLowerCase() + ">")
                   .replace(/\[\/?(LIGHT|UPPERCASE|LOWERCASE|CAPITALIZE|TABS)\]|\[COLOR [^\]]*\]|\[\/COLOR\]/gi, "")
    }
    // Kodi's formatting dropped
    function plainText(text) {
        return text.replace(/\[\/?(B|I|LIGHT|UPPERCASE|LOWERCASE|CAPITALIZE|TABS)\]|\[COLOR [^\]]*\]|\[\/COLOR\]/gi, "")
    }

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

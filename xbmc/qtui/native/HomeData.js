.pragma library

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// What Home shows, after the skin's Home.xml: the main menu and each entry's
// widget rows. Strings are ids of the skin's or Kodi's language files;
// conditions are Kodi's. The menu leads with the sections used most.

// actions: the first whose condition is empty or true runs.
var menu = [
    { id: "movies", label: 342, icon: "icons/sidemenu/movies.png",
      visible: "!Skin.HasSetting(HomeMenuNoMovieButton)",
      actions: [["Library.HasContent(movies) + Skin.HasSetting(home_no_movies_categories_widget) + !System.GetBool(myvideos.flatten)",
                 "ActivateWindow(Videos,videodb://movies/,return)"],
                ["Library.HasContent(movies)", "ActivateWindow(Videos,videodb://movies/titles/,return)"],
                ["", "ActivateWindow(Videos,sources://video/,return)"]] },
    { id: "tvshows", label: 20343, icon: "icons/sidemenu/tv.png",
      visible: "!Skin.HasSetting(HomeMenuNoTVShowButton)",
      actions: [["Library.HasContent(tvshows) + Skin.HasSetting(home_no_tvshows_categories_widget) + !System.GetBool(myvideos.flatten)",
                 "ActivateWindow(Videos,videodb://tvshows/,return)"],
                ["Library.HasContent(tvshows)", "ActivateWindow(Videos,videodb://tvshows/titles/,return)"],
                ["", "ActivateWindow(Videos,sources://video/,return)"]] },
    { id: "livetv", label: 19020, icon: "icons/sidemenu/livetv.png",
      visible: "!Skin.HasSetting(HomeMenuNoTVButton)",
      actions: [["", "ActivateWindow(TVChannels)"]] },
    { id: "video", label: 3, icon: "icons/sidemenu/videos.png",
      visible: "!Skin.HasSetting(HomeMenuNoVideosButton)",
      actions: [["", "ActivateWindow(Videos,root)"]] },
    { id: "addons", label: 24001, icon: "icons/sidemenu/addons.png",
      visible: "!Skin.HasSetting(HomeMenuNoProgramsButton)",
      actions: [["", "ActivateWindow(1100)"]] },
    { id: "favorites", label: 10134, icon: "icons/sidemenu/favourites.png",
      visible: "!Skin.HasSetting(HomeMenuNoFavButton)",
      actions: [["", "ActivateWindow(favouritesbrowser)"]] },
    { id: "music", label: 2, icon: "icons/sidemenu/music.png",
      visible: "!Skin.HasSetting(HomeMenuNoMusicButton)",
      actions: [["", "ActivateWindow(Music,root,return)"]] },
    { id: "musicvideos", label: 20389, icon: "icons/sidemenu/musicvideos.png",
      visible: "!Skin.HasSetting(HomeMenuNoMusicVideoButton)",
      actions: [["", "ActivateWindow(Videos,musicvideos,return)"]] },
    { id: "radio", label: 19021, icon: "icons/sidemenu/radio.png",
      visible: "!Skin.HasSetting(HomeMenuNoRadioButton)",
      actions: [["", "ActivateWindow(RadioChannels)"]] },
    { id: "disc", label: 427, icon: "icons/sidemenu/disc.png", visible: "System.HasMediaDVD",
      actions: [["", "PlayDisc"]] },
    { id: "lgtv", label: 31900, icon: "icons/sidemenu/lgtv.png",
      visible: "$EXP[setup_lg] + !Skin.HasSetting(HomeMenuNoLGTVButton)",
      actions: [["", "ActivateWindow(programs,plugin://service.webostv/?view=apps,return)"]] },
    { id: "games", label: 15016, icon: "icons/sidemenu/games.png",
      visible: "System.GetBool(gamesgeneral.enable) + !Skin.HasSetting(HomeMenuNoGamesButton)",
      actions: [["", "ActivateWindow(Games)"]] },
    { id: "pictures", label: 1, icon: "icons/sidemenu/pictures.png",
      visible: "!Skin.HasSetting(HomeMenuNoPicturesButton)",
      actions: [["", "ActivateWindow(Pictures)"]] },
    { id: "weather", label: 8, icon: "icons/sidemenu/weather.png",
      visible: "!Skin.HasSetting(HomeMenuNoWeatherButton)",
      actions: [["!String.IsEmpty(Weather.Plugin)", "ActivateWindow(Weather)"],
                ["", "ReplaceWindow(servicesettings,weather)"]] },
];

var buttons = [
    { id: "settings", label: 21417, icon: "icons/settings.png", action: "ActivateWindow(settings)" },
    { id: "power", label: 33060, icon: "icons/power.png", action: "ActivateWindow(shutdownmenu)" },
    { id: "search", label: 137, icon: "icons/search.png", action: "ActivateWindow(1107)" },
];

// Row kinds: "category" (icon tiles), "poster", "square" (albums, add-ons),
// "episode" (16:9 thumbs), "channel" (logo and what is on now).
// A row is shown with more items than its threshold (Estuary's item_treshold).
// readFirst: the row an item just played comes back to; read before the others.
function row(kind, header, path, when, extra) {
    var r = { kind: kind, header: header, path: path, when: when || "",
              sortBy: "", sortOrder: "", target: "", limit: kind === "category" ? 20 : 15,
              browse: "auto", threshold: 0 };
    for (var k in extra)
        r[k] = extra[k];
    return r;
}

function libraryRow(kind, header, path, library, setting, extra) {
    return row(kind, header, path,
               "Library.HasContent(" + library + ") + !Skin.HasSetting(home_no_" + setting + "_widget)",
               extra);
}

// empty: shown when its condition holds, or when no row has items.
var sections = {
    movies: {
        rows: [
            libraryRow("category", 31148, "library://video/movies/", "movies", "movies_categories", { target: "videos" }),
            libraryRow("poster", 31010, "special://skin/playlists/inprogress_movies.xsp", "movies", "movies_inprogress", { target: "videos", readFirst: true }),
            libraryRow("poster", 20386, "special://skin/playlists/recent_unwatched_movies.xsp", "movies", "movies_recentlyadded", { target: "videos" }),
            libraryRow("poster", 31007, "special://skin/playlists/unwatched_movies.xsp", "movies", "movies_unwatched", { target: "videos" }),
            libraryRow("poster", 31006, "special://skin/playlists/random_movies.xsp", "movies", "movies_random", { target: "videos", browse: "never" }),
            libraryRow("category", 135, "videodb://movies/genres/", "movies", "movies_genres", { target: "videos" }),
            libraryRow("poster", 31075, "videodb://movies/sets/", "movies", "movies_sets", { target: "videos", sortBy: "random" }),
        ],
        empty: { when: "!Library.HasContent(movies)", text: 31104,
                 buttons: [[31110, "ActivateWindow(videos,files,return)"],
                           [31116, "Skin.SetBool(HomeMenuNoMovieButton)"]] },
    },
    tvshows: {
        rows: [
            libraryRow("category", 31148, "library://video/tvshows/", "tvshows", "tvshows_categories", { target: "videos" }),
            libraryRow("poster", 626, "videodb://inprogresstvshows", "tvshows", "tvshows_inprogress", { target: "videos", sortBy: "lastplayed", sortOrder: "descending", readFirst: true }),
            libraryRow("episode", 20387, "special://skin/playlists/recent_unwatched_episodes.xsp", "tvshows", "tvshows_recentlyaddedepisodes", { target: "videos" }),
            libraryRow("poster", 31122, "special://skin/playlists/unwatched_tvshows.xsp", "tvshows", "tvshows_unwatched", { target: "videos" }),
            libraryRow("category", 135, "videodb://tvshows/genres/", "tvshows", "tvshows_genres", { target: "videos" }),
            libraryRow("category", 20388, "videodb://tvshows/studios/", "tvshows", "tvshows_studios", { target: "videos" }),
        ],
        empty: { when: "!Library.HasContent(tvshows)", text: 31104,
                 buttons: [[31110, "ActivateWindow(videos,files,return)"],
                           [31116, "Skin.SetBool(HomeMenuNoTVShowButton)"]] },
    },
    music: {
        rows: [
            libraryRow("category", 31148, "library://music/", "music", "music_categories", { target: "music" }),
            libraryRow("square", 517, "musicdb://recentlyplayedalbums", "music", "music_recentlyplayedalbums", { target: "music" }),
            libraryRow("square", 359, "musicdb://recentlyaddedalbums/", "music", "music_recentalbums", { target: "music" }),
            libraryRow("square", 31012, "special://skin/playlists/random_albums.xsp", "music", "music_randomalbums", { target: "music", browse: "never" }),
            libraryRow("square", 31013, "special://skin/playlists/random_artists.xsp", "music", "music_randomartists", { target: "music", browse: "never" }),
            libraryRow("square", 31014, "special://skin/playlists/unplayed_albums.xsp", "music", "music_unplayedalbums", { target: "music" }),
            libraryRow("square", 31011, "special://skin/playlists/mostplayed_albums.xsp", "music", "music_mostplayedalbums", { target: "music", sortBy: "playcount", sortOrder: "descending" }),
        ],
        empty: { when: "!Library.HasContent(music)", text: 31104,
                 buttons: [[31110, "ActivateWindow(music,files)"],
                           [31116, "Skin.SetBool(HomeMenuNoMusicButton)"]] },
    },
    disc: {
        rows: [],
        empty: { when: "true", label: "$INFO[System.DVDLabel]", buttons: [[341, "PlayDisc"]] },
    },
    musicvideos: {
        rows: [
            libraryRow("category", 31148, "library://video/musicvideos/", "musicvideos", "musicvideos_categories", { target: "videos" }),
            libraryRow("episode", 20390, "videodb://recentlyaddedmusicvideos/", "musicvideos", "musicvideos_recentlyadded", { target: "videos" }),
            libraryRow("episode", 31151, "special://skin/playlists/unwatched_musicvideos.xsp", "musicvideos", "musicvideos_unwatched", { target: "videos" }),
            libraryRow("square", 31013, "special://skin/playlists/random_musicvideo_artists.xsp", "musicvideos", "musicvideos_randomartists", { target: "music", browse: "never" }),
            libraryRow("episode", 31152, "special://skin/playlists/random_musicvideos.xsp", "musicvideos", "musicvideos_random", { target: "videos" }),
            libraryRow("category", 20388, "videodb://musicvideos/studios/", "musicvideos", "musicvideos_studios", { target: "music" }),
        ],
        empty: { when: "!Library.HasContent(musicvideos)", text: 31104,
                 buttons: [[31110, "ActivateWindow(videos,files,return)"],
                           [31116, "Skin.SetBool(HomeMenuNoMusicVideoButton)"]] },
    },
    livetv: {
        rows: [
            row("category", 31148, "pvr://tv/", "System.HasPVRAddon + !Skin.HasSetting(home_no_tv_categories_widget)"),
            row("channel", 31016, "pvr://channels/tv/*?view=lastplayed", "System.HasPVRAddon + !Skin.HasSetting(home_no_tv_recentlyplayed_widget)", { target: "tvchannels", sortBy: "lastplayed", sortOrder: "descending" }),
            row("episode", 31015, "pvr://recordings/tv/active?view=flat", "System.HasPVRAddon + !Skin.HasSetting(home_no_tv_recentrecordings_widget)", { target: "tvrecordings", sortBy: "date", sortOrder: "descending" }),
            row("episode", 19040, "pvr://timers/tv/timers/?view=hidedisabled", "System.HasPVRAddon + !Skin.HasSetting(home_no_tv_timers_widget)", { target: "tvtimers", sortBy: "date", sortOrder: "ascending" }),
            row("square", 19173, "pvr://channels/tv", "System.HasPVRAddon + !Skin.HasSetting(home_no_tv_channelgroups_widget)", { target: "tvguide", threshold: 1 }),
        ],
        empty: { when: "!System.HasPVRAddon", text: 31143,
                 buttons: [[31144, "ActivateWindow(addonbrowser,addons://default_binary_addons_source/kodi.pvrclient,return)"],
                           [31116, "Skin.SetBool(HomeMenuNoTVButton)"]] },
    },
    radio: {
        rows: [
            row("category", 31148, "pvr://radio/", "System.HasPVRAddon + !Skin.HasSetting(home_no_radio_categories_widget)"),
            row("channel", 31018, "pvr://channels/radio/*?view=lastplayed", "System.HasPVRAddon + !Skin.HasSetting(home_no_radio_recentlyplayed_widget)", { target: "radiochannels", sortBy: "lastplayed", sortOrder: "descending" }),
            row("episode", 31015, "pvr://recordings/radio/active?view=flat", "System.HasPVRAddon + !Skin.HasSetting(home_no_radio_recentrecordings_widget)", { target: "radiorecordings", sortBy: "date", sortOrder: "descending" }),
            row("square", 19174, "pvr://channels/radio", "System.HasPVRAddon + !Skin.HasSetting(home_no_radio_channelgroups_widget)", { target: "radioguide", threshold: 1 }),
        ],
        empty: { when: "!System.HasPVRAddon", text: 31143,
                 buttons: [[31144, "ActivateWindow(addonbrowser,addons://default_binary_addons_source/kodi.pvrclient,return)"],
                           [31116, "Skin.SetBool(HomeMenuNoRadioButton)"]] },
    },
    games: {
        rows: [
            row("square", 35049, "addons://sources/game/", "", { target: "games", sortBy: "lastused", sortOrder: "descending" }),
        ],
        empty: { when: "", text: 31162,
                 buttons: [[31144, "ActivateWindow(addonbrowser,addons://default_binary_addons_source/category.gameaddons,return)"]] },
    },
    addons: {
        rows: [
            row("category", 31148, "addons://", "!Skin.HasSetting(home_no_addons_categories_widget)", { target: "addonbrowser" }),
            row("square", 1037, "addons://sources/video/", "", { target: "videos", sortBy: "lastused", sortOrder: "descending" }),
            row("square", 1038, "addons://sources/audio/", "", { target: "music", sortBy: "lastused", sortOrder: "descending" }),
            row("square", 35049, "addons://sources/game/", "", { target: "games", sortBy: "lastused", sortOrder: "descending" }),
            row("square", 1043, "addons://sources/executable/", "", { target: "programs", sortBy: "lastused", sortOrder: "descending" }),
            row("square", 1039, "addons://sources/image/", "", { target: "pictures", sortBy: "lastused", sortOrder: "descending" }),
        ],
        empty: { when: "", text: 31119, buttons: [[31118, "ActivateWindow(addonbrowser)"]] },
    },
    lgtv: {
        rows: [
            row("square", 31933, "plugin://service.webostv/?view=apps", "System.HasAddon(service.webostv)", { target: "programs", limit: 200 }),
            row("category", 31934, "plugin://service.webostv/?view=inputs", "System.HasAddon(service.webostv)", { target: "programs", limit: 50 }),
        ],
    },
    pictures: {
        rows: [
            row("category", 20094, "sources://pictures/", "", { target: "pictures" }),
        ],
    },
    video: {
        rows: [
            row("category", 31148, "library://video/", "", { target: "videos" }),
            row("category", 20094, "sources://video/", "", { target: "videos" }),
            row("category", 136, "special://videoplaylists/", "", { target: "videos" }),
        ],
        empty: { when: "", text: 31105, buttons: [[31110, "ActivateWindow(videos,root)"]] },
    },
    favorites: {
        rows: [
            row("square", 10134, "favourites://", "", { limit: 0 }),
        ],
        empty: { when: "", text: 31025, buttons: [] },
    },
    weather: {
        rows: [],
        weather: true,
        empty: { when: "String.IsEmpty(Weather.Plugin)", text: 31120,
                 buttons: [[31121, "ActivateWindow(servicesettings,weather)"]] },
    },
};

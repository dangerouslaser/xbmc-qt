# qtui-player

Renders one window of a converted skin to a PNG, with a fixture in place of
Kodi. It links the same `qtuihost` library Kodi does and drives it the same
way: `Initialize` with a backend, `SetSkinDir`, `OpenWindow`, then `Frame`
with a simulated clock.

```
qtui-player --skin <converted skin dir> --window Home --fixture f.json --out home.png
            [--size 1920x1080] [--frames N] [--time ms] [--background RRGGBB]
            [--idle N] [--device /dev/dri/renderD128]
            [--dpr R] [--script file] [--log file] [--threaded] [--split]
            [--vulkan [--buffers N] [--max-planes N] [--modifiers M,M...] [--validation]]
```

* `--size`: the output, default 1920x1080. The window root is scaled from
  its `skinWidth` x `skinHeight` to it.
* `--dpr`: the scene's device pixel ratio, default height / 1080, as Kodi
  sets it. Native windows are laid out 1080 high and drawn at this ratio.
* `--script`: input to play after the window has settled (below); the PNG
  is written when it ends.
* `--log`: where keys, item actions and `Kodi.execute()` calls are written,
  one per line.
* `--vulkan`: `InitializeVulkan` instead, with `VulkanOptions` from the
  options after it (`--modifiers`: the consumer's list, hex); the layout
  chosen is printed. Frames are read back through `CQtUiGlImport`.
* `--threaded`: Qt on a thread of the host's own (`SetThreaded`); OpenGL ES
  then also draws into buffers, read back as with `--vulkan`.
* `--split`: print the phases of every drawn frame (`QTUI_FRAME_SPLIT`):
  events, poll, incubate, polish, sync, record, submit and wait, in ms.
* Frames advance the clock by 16.67 ms. Without `--frames` or `--time` the
  player stops once the scene has drawn nothing and run no animation for
  `--idle` frames (default 10), or after 30 s of simulated time.
* Textures load on worker threads; the clock waits for them, so an image is
  on screen in the frame that asked for it.
* The scene (premultiplied) is composited over `--background` (default
  000000) and written as an opaque PNG.
* QML errors and warnings go to stderr with file and line. Exit status: 0
  rendered, 1 the window's QML failed to load, 2 bad arguments, unreadable
  JSON or no GPU.

On Ollie, `~/Projects/xbmc-qt-dev/bin/qtui-player` takes the same arguments,
rebuilds the player when `xbmc/qtui/host` or `xbmc/qtui/player` changed, and
runs it in docker with the GPU. `/home/bryan` is visible read-only at the
same path; the output's directory is mounted writable.
`~/Projects/xbmc-qt-dev/bin/qtui-player-build [player|probe|all]` only builds.

## Scripts

One command per line; `#` starts a comment. Every frame advances the clock
by 16.67 ms; nothing happens between commands.

| Command | |
| --- | --- |
| `key <name> [hold [ms]]` | `SendAction` with the key and Kodi's action id, then one frame. `hold` marks it a key repeat, held for `ms`. Names: `left right up down pageup pagedown select back info menu home end play pause playpause stop next previous forward rewind`. Back that the window declines goes up a level of a media window |
| `holdkey <name> <ms>` | the key held for `ms`: pressed, then repeated every 50 ms with its hold time, as a remote repeats |
| `type <char>` | a typed character, as Kodi's `KEY_UNICODE` action |
| `watched` | the media window's selected item turns watched, or unwatched, and the window lists its directory again |
| `epg` | every programme of `"tv"` is renamed, as an EPG update while a TV window is open |
| `action <id> <name>` | an action with no key, to `Kodi.actionTriggered` |
| `wait <ms>` | run frames for that long |
| `settle` | run frames until the scene is idle (`--idle`), at most 30 s |
| `shot <file.png>` | write the current frame; relative to `--out`'s directory |
| `record <dir> [n]` | from now on write every `n`th frame (default every one) to `<dir>/0000.png`, ... |
| `stop` | stop recording |
| `close`, `waitbusy` | set `open` false; run frames while the root is busy, and print for how long |
| `open`, `destroy` | `OpenWindow` again; `DestroyWindow` |
| `dialog <Name> <id>` | open another window over the first, as Kodi opens a dialog; it takes the keys |
| `closedialog` | close it as guilib does, once its root is no longer busy (at most 2 s), and give the keys back |
| `measure <label>`, `end` | print, for the frames between them, the time each drawn frame took: median, p95, max and mean of the CPU time (until `Frame` returns) and of the time with GPU (below), how many took longer than 16.7 ms with GPU, and the mean CPU time of the idle ones |
| `memory <label>` | print the GPU memory the process holds, as the DRM driver reports it (`drm-total-*` of `/proc/self/fdinfo`) |
| `print <text>` | print the text |

While measuring, after each drawn frame the player reads a pixel of the
scene's texture back, which waits until the GPU has finished the frame: the
time with GPU covers the frame's CPU and GPU work, one after the other.
Frames do not overlap then, as they can in Kodi, where the next frame's CPU
work may run while the GPU draws. A frame drawn while waiting for an image
counts as a frame of its own (it uploads the image), and each drawn frame
over 16.7 ms is printed to stderr as it happens, as is each frame, drawn
or not, whose CPU work took over 8 ms. `measure` first waits for the GPU
to finish what it was given before.

With `--log`, every image decoded is logged too: time, size of the file and
size decoded.

`testskin/` is a small hand-written skin that uses every `Kodi` type:

```
qtui-player --skin xbmc/qtui/player/testskin --window Test \
            --fixture xbmc/qtui/player/testskin/fixture.json --out test.png
```

## `<skin dir>/skin.json`

Written by the converter. Every key is optional.

```json
{
  "width": 1920,
  "height": 1080,
  "media": "/abs/path/to/skin.estuary/media",
  "colors": { "button_focus": "FF12A0C7" },
  "strings": { "31000": "Movies" },
  "variables": {
    "VarName": [ { "condition": "Player.HasVideo", "value": "$INFO[Player.Title]" },
                 { "condition": "", "value": "$LOCALIZE[31000]" } ]
  },
  "fonts": { }
}
```

* `media` defaults to `<skin dir>/media`. Its parent stands for
  `special://skin/`.
* `colors`: `AARRGGBB` (or `RRGGBB`), names matched case-insensitively.
* `fonts` is not read by the player; fonts are the files in
  `<skin dir>/fonts/`, all loaded at `SetSkinDir`.

## Fixture

```json
{
  "windowId": 10000,
  "bools": { "Player.HasVideo": true, "Control.HasFocus(9000)": true },
  "labels": { "System.Time": "17:42", "ListItem.Label": "outside any list" },
  "controls": {
    "9000": { "visible": true, "focused": false, "enabled": true, "selected": false,
              "type": "button", "label": "", "label2": "", "texture": "",
              "value": 0, "scroll": 0, "color": "00000000",
              "cursor": -1, "cursorShown": false, "hint": "",
              "highlightStart": 0, "highlightEnd": 0 }
  },
  "containers": {
    "9000": { "focused": true, "offset": 0, "cursor": 0, "scroll": 0,
              "items": [ { "labels": { "ListItem.Label": "Movies" },
                           "bools": { "ListItem.IsPlaying": false } } ] }
  },
  "groups": { "9001": [ { "id": 1, "type": "button" } ] },
  "images": { "image://some-url/": "/abs/file.png" }
}
```

* `windowId` is the id the window is opened with (`kodiWindowId`), default
  10000.
* A control or container listed exists; its missing fields take the values
  shown above (`visible` and `enabled` true). One not listed has
  `exists: false`, and the QML falls back to its own conditions.
  A container's `itemCount` is the number of `items` unless given; its
  `generation` is 1.

### Conditions

Kodi's syntax: `!` (not), `+` (and), `|` (or), `[ ]` grouping; `!` binds
tightest, then `+`, then `|`. Anything else is a leaf; operators inside a
leaf's parentheses belong to it. Leaves are matched against `bools` with
whitespace trimmed and case ignored; with an item (`containerId` and
`itemIndex >= 0`) the item's `bools` come first. A leaf not found is false;
`true`/`false` (and `yes`/`no`) are literals. An empty condition is true.

### Labels

* `$INFO[name]`, `$INFO[name,prefix,postfix]`, `$ESCINFO[...]`: `name` is
  looked up in `labels` (the item's first), case ignored. Prefix and postfix
  appear only when the value is not empty, and may themselves contain
  `$LOCALIZE[...]` and the like.
* `$LOCALIZE[n]`: `strings` of skin.json.
* `$VAR[name]`, `$VAR[name,prefix,postfix]`, `$ESCVAR[...]`: the first value
  of the variable whose condition is empty or true, resolved as a label.
* `$NUMBER[n]` is `n`; `$$` is `$`; `$COMMA`, `$LBRACKET`, `$RBRACKET` are
  `,`, `[`, `]`.
* Any other `$WORD[...]` (`$ADDON`, ...) resolves to empty. Formatting such
  as `[B]` passes through unchanged.
* If the label resolves to empty, the fallback is resolved instead.

### Lists

Native windows' `DirectoryModel`s read `lists`, by path:

```json
"lists": {
  "videodb://movies/titles/": {
    "delay": 300,
    "items": [ { "label": "Alien", "label2": "1979", "path": "...", "isFolder": false,
                 "mediaType": "movie", "dbId": 4, "title": "Alien", "plot": "...",
                 "year": 1979, "rating": 8.5, "duration": 7020, "playCount": 1,
                 "genre": "Horror", "videoResolution": "4K",
                 "art": { "poster": "/abs/poster.jpg", "fanart": "/abs/fanart.jpg" },
                 "labels": { "ListItem.Studio": "Brandywine" },
                 "details": { "cast": [ { "name": "Sigourney Weaver", "role": "Ripley" } ],
                              "video": [ { "codec": "hevc", "width": 3840, "height": 2160 } ],
                              "audio": [ { "codec": "truehd", "channels": 8 } ],
                              "versions": [] } } ]
  }
}
```

* A list is loading for `delay` ms of simulated time after it is opened,
  then ready. A path not listed is ready and empty.
* With `emptyFor`, the list has no items from `emptyAt` ms after it is
  ready for `emptyFor` ms, then has them again; each change is a new
  generation.
* Items take the item field table's names (`QTUI_ROW_FIELDS` and
  `QTUI_DETAIL_FIELDS`); `title` defaults to `label`, `path` to the list's
  path and the row, and the key is made from `mediaType` and `dbId` as Kodi
  makes it. `details` answers `loadDetails()` in the next frame.
* `info(row, label)` looks in the item's `labels`, then answers
  `ListItem.Label`, `Label2`, `Title`, `TVShowTitle`, `Plot`, `Path`,
  `DBType`, `Year`, `PlayCount`, `Season`, `Episode`, `Icon` and
  `Art(type)` from the item.
* The info action on a row gives the item to `WindowItems` (control 0)
  and, for container 50, the set's films (from
  `videodb://movies/sets/<dbId>/`, by title descending) or the cast of
  its `details`, as `CGUIDialogVideoInfo` fills them; `click(id)` prints
  `click <window> <id>`.
* `repeat: n` makes the list its items `n` times over, each followed by
  its copies (labels numbered, `dbId`s distinct), for long lists.
* `Kodi.localize(n)` reads `strings` of skin.json.

A `MediaWindow` shows the lists too, starting at `mediaWindow.path`:

```json
"mediaWindow": {
  "path": "videodb://movies/titles/",
  "directories": {
    "videodb://movies/titles/": { "label": "Titles", "content": "movies", "selected": 0,
                                  "art": {}, "properties": {} }
  },
  "views": [ { "id": 54, "type": "bigwrap", "label": "Showcase" } ],
  "view": 54,
  "sorts": [ { "method": 1, "label": "Title", "field": "title" } ]
}
```

* A directory is ready after its list's `delay`, with `selected` selected
  and the label, content, art and properties of `directories` (empty if
  not listed).
* Selecting a folder loads its path the same way; `key back` that the QML
  does not accept goes back to the previous directory with its selection,
  and is printed as leaving the window from the first one. Until the
  directory is ready the window is `loading` with the old rows;
  `cancelLoad()` keeps the old directory.
* `letters` are the first letters of the items' sort labels;
  `sendAction()` moves to the next (140) or previous (141) letter, or to the
  first item of a typed letter.
* A directory with `"options": true` has the side menu: it sorts by the
  `sorts` (`field` is `title`, `year` or `rating`), ascending or
  descending, shows all, unwatched or watched items (by `playCount`) and
  those whose label has the filter text in it. The commands change them
  and list the directory again, the selected item staying selected; the
  view command sets the view; open filter and search are printed only.

### TV

`"tv"` gives `TvModel` its channels and groups:

```json
"tv": {
  "channels": [{"number": "101", "name": "One", "icon": "image://logo-101/",
                "archive": true, "recording": false, "playing": true,
                "programmes": [{"id": 1, "start": 1797019200000, "end": 1797022800000,
                                "title": "News", "episode": "", "plot": "...",
                                "genre": "", "playable": true, "timer": false}]}],
  "groups": [{"id": 1, "name": "All channels", "channels": [0]}],
  "group": 1
}
```

A group's `channels` are indexes of `channels`; `group` is the one shown
first. Setting the group shows it; `want()` is answered in the next
frame, or with `"guideDelay": ms` that long after, one want at a time as
Kodi's guide job does; actions are printed (`tv select 105 7`).

### Textures

`LoadImage` resolves, in order: an exact key of `images`; then
`special://skin/media/x` and relative names against `media`;
`special://skin/x` against the skin root; absolute paths as they are. Other
URLs (`image://`, `http://`, ...) fail unless `images` maps them. Images are
decoded with Qt and scaled down to the requested size, aspect kept.

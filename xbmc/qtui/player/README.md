# qtui-player

Renders one window of a converted skin to a PNG, with a fixture in place of
Kodi. It links the same `qtuihost` library Kodi does and drives it the same
way: `Initialize` with a backend, `SetSkinDir`, `OpenWindow`, then `Frame`
with a simulated clock.

```
qtui-player --skin <converted skin dir> --window Home --fixture f.json --out home.png
            [--size 1920x1080] [--frames N] [--time ms] [--background RRGGBB]
            [--idle N] [--device /dev/dri/renderD128]
```

* `--size`: the output, default 1920x1080. The window root is scaled from
  its `skinWidth` x `skinHeight` to it.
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
              "value": 0, "scroll": 0 }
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

### Textures

`LoadImage` resolves, in order: an exact key of `images`; then
`special://skin/media/x` and relative names against `media`;
`special://skin/x` against the skin root; absolute paths as they are. Other
URLs (`image://`, `http://`, ...) fail unless `images` maps them. Images are
decoded with Qt and scaled down to the requested size, aspect kept.

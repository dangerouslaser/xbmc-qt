# skin2qml

Converts a Kodi XML skin into QML for the Qt Quick UI (`xbmc/qtui`). guilib
keeps running headless and owns input, focus, navigation, list contents and
scrolling; the generated QML only draws, reading Kodi's state through the
`Kodi` QML module.

## Usage

```sh
python3 tools/skin2qml/skin2qml.py --skin addons/skin.estuary --kodi-root . \
    --out ~/Projects/xbmc-qt-dev/out/skin.estuary [--window Home.xml ...]
```

Python 3. When present, the system FreeType (through ctypes) gives GUIFontTTF's
glyph advances and fontTools writes the styled fonts. Output:

* `<Window>.qml` per window XML, its root a `KWindow`
  (`open`, `skinWidth`, `skinHeight`)
* `KodiSkin/`, a copy of `qml/KodiSkin` (the component library)
* `fonts/`, the skin's font files, plus copies with the `bold` and
  `lighten` styles drawn into the outlines as GUIFontTTF draws them
  (needs FreeType and fontTools; without them Qt's bold is used)
* `skin.json`: resolution, media path, colours, strings, variables, fonts
* `report.json`, per window: control counts, unsupported items, every
  condition and every label the window uses. `--window` merges into an
  existing report.

`check_all.sh [skin] [out] [fixtures]` converts every window and renders
each with qtui-player (`render.sh`, in docker). It writes `<out>/png/` and
ends with a summary of clean, warning and failed windows.

`render.sh <out> <png dir> <fixture dir|-> Window...` renders chosen
windows. Fixtures are in the format of `xbmc/qtui/player/README.md`.

Tests: `cd tools/skin2qml && python3 -m unittest tests.test_includes`.

## How it works

`includes.py` is a port of `CGUIIncludes`:
* order: defaults, then constants, expressions, includes
* `$PARAM` and `<nested/>`
* conditional include files (by screen height)

`<include condition>` becomes a one-shot condition, evaluated when the
window loads. `build.py` turns the resolved XML into an IR of controls (`ir.py`), using
guilib's sizing rules (`GetDimensions`, auto width/height,
bordered images, label alignment). `emit.py` writes the QML.

Conditions and labels are passed through unchanged. The exceptions:
* numeric labels become `$LOCALIZE[n]`
* constants, `$EXP` and `$PARAM` are resolved

## State

* A control with an `id` follows `ControlState`:
  * visible, focused, enabled, selected
  * label and label2 (when set from C++)
  * texture, value
* A control without an id uses its own conditions. Several `<visible>` tags
  are ANDed.
* Animations are a port of `CAnimation` (one matrix per control), driven by
  the `KClock` singleton. The clock runs only while something animates.
* Containers read `ContainerState` (offset, cursor, scroll, item count).
  Layouts are instantiated only for the visible slots, using the
  `CGUIBaseContainer`/panel/wraplist position math. Item labels and
  conditions use `containerId`/`itemIndex`.
* Grouplists with an id follow `GroupState.children`. Missing children are
  cloned from the window's templates:
  * `CGUIDialogSettingsBase` controls 7–15; ids from -200 are categories,
    ids from -180 are settings
  * `CGUIDialogContextMenu` button 1000

## Converted

* all guilib control types, at least structurally
* textures: aspect, borders, flips, diffuse, fallback
* fonts and colours as `CGUIFont` and `CGUILabel` do them
* label/fadelabel/textbox
* buttons, toggle and radio buttons
* spin, spinex, slider, sliderex, progress, edit, colorbutton
* scrollbar
* list, fixedlist, wraplist, panel
* group, grouplist
* multiimage (as a single image)

Not drawn, as in guilib's own GUI layer: `videowindow`, `visualisation`,
`gamewindow`, `renderaddon`. Unknown control types become an empty
placeholder and are listed in the report.

## Not converted

* `fadediffuse`, the `diffuse=` texture mask, `imagefilter`
* multiimage folders and slideshows without an id
* `rss` contents, `epggrid`
* button pulse
* textbox autoscroll and fadelabel cycling without an id
* unfocus animations of list items

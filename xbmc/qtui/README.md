# Qt Quick front end

Kodi's windows drawn by Qt Quick from QML files that a tool generates from
the skin's XML. Linux, GBM, OpenGL ES only (`-DENABLE_QTUI=ON`).

## How it fits together

guilib stays and keeps doing everything except drawing. Each window still
loads its XML, builds its control tree, handles input, focus, navigation,
clicks, list contents and scrolling. For a window that has a QML file, the
controls are processed but not rendered, and a Qt Quick scene that follows
the control tree's state is drawn instead.

So a window's QML holds layout, textures, fonts and animations, and asks
guilib for state:

* controls with an id are followed by id: visible, focused, enabled,
  selected, label, value, list position;
* controls without an id evaluate their own `<visible>` conditions and
  labels through Kodi's info manager, in the window's context.

Window classes need no changes, and a window without a QML file is drawn by
guilib as before.

All open QML windows are one Qt Quick scene, rendered into one texture that
Kodi draws as a premultiplied quad in its GUI pass. Qt never owns the
window, the display or KMS.

```
tools/skin2qml/         XML skin -> QML (Python)
  qml/KodiSkin/         QML components the generated files use
xbmc/qtui/host/         Qt side, no Kodi headers: scene, QML types, textures
xbmc/qtui/              Kodi side, no Qt headers: IBackend over guilib, hooks
xbmc/qtui/player/       renders a converted window to a PNG without Kodi
```

`host/QtUiBackend.h` (`IBackend`) is the only thing the Qt side knows about
Kodi; `host/QtUiHost.h` is the only thing Kodi knows about Qt.

## Converted skin directory

```
<dir>/Home.qml            one per window XML, same base name
<dir>/KodiSkin/           copy of tools/skin2qml/qml/KodiSkin
<dir>/fonts/              the skin's fonts
<dir>/skin.json           resolution, fonts, anything the player needs
```

Kodi looks in `$QTUI_SKIN_DIR`, else `special://skin/qml`. Only windows
whose XML is the current skin's are matched; add-on windows with XML of
their own are drawn by guilib.

## QML module `Kodi` (C++, in host/)

Every object finds its window through the context property `kodiWindowId`,
set on the window root's context.

| Type | Properties in | Properties out |
| --- | --- | --- |
| `InfoBool` | `expression`, `containerId: 0`, `itemIndex: -1` | `value: bool` |
| `InfoLabel` | `text`, `fallback`, `containerId: 0`, `itemIndex: -1`, `image: false`, `infoUpdate: 0` | `value: string` |
| `ControlState` | `controlId` | `exists`, `visible`, `focused`, `enabled`, `selected`, `type`, `label`, `label2`, `texture`, `value`, `scroll`, `x`, `y`, `width`, `height`, `cursor`, `cursorShown`, `hint` |
| `WindowState` | | `exists`, `x`, `y`, `width`, `height` |
| `ContainerState` | `controlId` | `exists`, `focused`, `itemCount`, `offset`, `cursor`, `scroll`, `generation` |
| `GroupState` | `controlId` | `children`: list of `{id, type}` |
| `Texture` (item) | `source`, `borderLeft/Top/Right/Bottom`, `aspect` (`Texture.Stretch`, `Scale`, `Keep`, `Center`), `alignX`, `alignY` (-1, 0, 1), `diffuse: color`, `fadeTime`, `flipX`, `flipY` | `status`, `sourceWidth`, `sourceHeight` |

* An empty `InfoBool.expression` is true. `expression` and `text` are the
  skin's strings unchanged; Kodi parses them (`$INFO`, `$VAR`, `$LOCALIZE`,
  `$ADDON`, `[B]`, ...). An `InfoLabel` whose text has no `$` never asks.
* With `itemIndex >= 0` the label or condition is evaluated for that item of
  container `containerId`, as inside an item layout. Like guilib's item
  layouts, anything with a `containerId` is evaluated in context window 0
  (the topmost modal dialog, else the active window). An item's labels are
  evaluated again when guilib invalidates the item and, with
  `InfoLabel.infoUpdate` (ms, the layout's `infoupdate`), periodically.
* An `InfoLabel` that gives a texture's source sets `image: true`, so that an
  item's art and icons are found as guilib finds them for image controls.
* `Texture.source` is the texture as the skin names it. Loading is
  asynchronous. `aspect` follows Kodi's `<aspectratio>`; borders make a
  nine-patch, whose borders keep their size even in an item smaller than
  them (they overlap there, as guilib draws them).
* Singleton `Kodi`: `color(name)` returns the skin colour of that name (or
  parses `AARRGGBB`).

`ControlState` by control type (anything not listed is empty or 0):

| Type | `label` | `label2` | `value` | `scroll` | `texture` |
| --- | --- | --- | --- | --- | --- |
| label, fadelabel | text | | | | |
| button, radiobutton, colorbutton | label | label2 | | | |
| togglebutton | label, or alt label when selected | label2 | | | |
| edit | label | text shown (masked for passwords) | | | |
| spincontrol | current label | | | | |
| spincontrolex | label | current label | | | |
| sliderex | label | value text | percent | | |
| slider | | value text | percent | | |
| progress | | | percent | | |
| scrollbar | | | part of the list a page shows, percent | first item shown, percent | |
| textbox | text | | | offset, skin px | |
| grouplist | | | | offset, skin px | |
| image, multiimage | | | | | file shown now |

* `x`, `y` are the control's position in its parent group and `width`,
  `height` its size, in skin pixels, as guilib has them now: window code
  moves and sizes controls at run time (context menu, select dialog).
* Edit: `cursor` is the cursor position in `label2`, in code points, or -1
  when guilib draws no cursor (not focused, read only, or the hint shown);
  `cursorShown` follows guilib's blink; `hint` is the text shown in place
  of an empty `label2` while not focused.
* Controls created at run time (settings lists, context menu buttons) are
  found by the id guilib gives them; among duplicate ids a visible one wins.
* `WindowState`: the window's position (its `<origin>` conditions and
  run-time placement applied) and size, in skin pixels.

The host polls live objects once per frame and notifies only on change, so
an idle scene costs no rendering. An object belongs to its nearest `Item`
ancestor and is polled while that item is visible. `InfoBool` and
`ControlState` keep being polled while the item's parent is visible, as
they may show the item; when they do, the item's other objects are polled
and posted events (`Qt.callLater`) delivered in the same frame. So an
item's own `visible` should depend only on `InfoBool`s and `ControlState`s.

## Window roots

A window's QML root has:

* `property bool open`: the host sets it true once the window is created
  and false when guilib starts closing it; the root plays the window's open
  and close animations from it. The host destroys the root when guilib has
  finished closing the window.
* `property int skinWidth`, `skinHeight`: the skin's coordinate space; the
  host scales the root to the output.

## Player and fixtures

`qtui-player --skin <dir> --window Home --fixture f.json --out home.png`
renders a converted window with a fixture backend in place of Kodi. The
fixture gives values for info conditions and labels, control and container
states, and items; anything missing is false or empty.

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

Kodi looks in `$QTUI_SKIN_DIR`, else `special://skin/qml`.

## QML module `Kodi` (C++, in host/)

Every object finds its window through the context property `kodiWindowId`,
set on the window root's context.

| Type | Properties in | Properties out |
| --- | --- | --- |
| `InfoBool` | `expression`, `containerId: 0`, `itemIndex: -1` | `value: bool` |
| `InfoLabel` | `text`, `fallback`, `containerId: 0`, `itemIndex: -1`, `image: false` | `value: string` |
| `ControlState` | `controlId` | `exists`, `visible`, `focused`, `enabled`, `selected`, `type`, `label`, `label2`, `texture`, `value`, `scroll` |
| `ContainerState` | `controlId` | `exists`, `focused`, `itemCount`, `offset`, `cursor`, `scroll`, `generation` |
| `GroupState` | `controlId` | `children`: list of `{id, type}` |
| `Texture` (item) | `source`, `borderLeft/Top/Right/Bottom`, `aspect` (`Texture.Stretch`, `Scale`, `Keep`, `Center`), `alignX`, `alignY` (-1, 0, 1), `diffuse: color`, `fadeTime`, `flipX`, `flipY` | `status`, `sourceWidth`, `sourceHeight` |

* An empty `InfoBool.expression` is true. `expression` and `text` are the
  skin's strings unchanged; Kodi parses them (`$INFO`, `$VAR`, `$LOCALIZE`,
  `$ADDON`, `[B]`, ...). An `InfoLabel` whose text has no `$` never asks.
* With `itemIndex >= 0` the label or condition is evaluated for that item of
  container `containerId`, as inside an item layout.
* An `InfoLabel` that gives a texture's source sets `image: true`, so that an
  item's art and icons are found as guilib finds them for image controls.
* `Texture.source` is the texture as the skin names it. Loading is
  asynchronous. `aspect` follows Kodi's `<aspectratio>`; borders make a
  nine-patch.
* Singleton `Kodi`: `color(name)` returns the skin colour of that name (or
  parses `AARRGGBB`).

The host polls every live object once per frame and notifies only on change,
so an idle scene costs no rendering.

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

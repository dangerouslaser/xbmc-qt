# Qt Quick front end

Kodi's windows drawn by Qt Quick from QML files that a tool generates from
the skin's XML, or from QML written by hand for a skin (native windows).
Linux and GBM only (`-DENABLE_QTUI=ON`).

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

All open QML windows are one Qt Quick scene. Qt draws it on a thread of its
own, with Vulkan (else OpenGL ES), into dma-bufs that Kodi's GBM window
system presents: scanned out, composed by the Dolby Vision engine, or drawn
by Kodi's GL. `KODI_QTUI_THREAD=gl` starts on threaded OpenGL ES;
`KODI_QTUI_THREAD=0` is the unthreaded path, one texture that Kodi draws as
a premultiplied quad in its GUI pass. Qt never owns the window, the display
or KMS.

```
tools/skin2qml/         XML skin -> QML (Python)
  qml/KodiSkin/         QML components the generated files use
xbmc/qtui/host/         Qt side, no Kodi headers: scene, QML types, textures
xbmc/qtui/              Kodi side, no Qt headers: IBackend over guilib, hooks
xbmc/qtui/player/       renders a window to a PNG without Kodi
xbmc/qtui/probe/        checks of the host without Kodi
xbmc/qtui/native/       native windows for Estuary YBLOD
```

`host/QtUiBackend.h` (`IBackend`) is the only thing the Qt side knows about
Kodi; `host/QtUiHost.h` is the only thing Kodi knows about Qt.

## Vulkan mode

`CQtUiHost::Initialize()` renders with OpenGL ES into a texture of Kodi's
context. `InitializeVulkan()` (host built with `-DQTUI_VULKAN=ON`, the default
where Qt has Vulkan) renders with a Vulkan device of the host's own, on the GPU of the
DRM node it is given, into 2 or 3 dma-bufs allocated through GBM:
`DRM_FORMAT_ABGR8888`, premultiplied, row 0 at the top. Their layout is the
first that Vulkan renders to, EGL imports as a texture (`eglDisplay`) and
every consumer takes (`modifiers`), in this order: compressed multi-plane
(AMD DCC, Intel CCS) unless `maxPlanes` is 1, single-plane tiled, linear.
If no layout fits, Qt has not been started: fall back to `Initialize()` on
a new host.

`Frame()` draws into a buffer no `CQtUiBuffer` holds, one its readers are
done with if there is one; otherwise its submission waits on the GPU for
the dma-buf's read fences. The frame's fence becomes the dma-buf's write
fence. `Frame()` returns once the frame is complete, because Qt's Vulkan
backend waits for it: the calling thread pays the GPU time, which only a
render thread would take off it.

`AcquireBuffer()` gives the frame drawn last, held: the host does not draw
into a buffer while a handle refers to it. `Info()` has the planes, the
modifier and an `id` that stays the buffer's and is never reused;
`Serial()` grows with every frame drawn. Release a buffer once its reads
are submitted, or later if the reader attaches no fence.

How Kodi's GBM window system is to use it:

* All-Qt frame, the engine composes: pass `Info()` and `id` to
  `dvvk_set_overlay` (no `DVVK_OVERLAY_FLIP_Y`) and keep the handle until
  another buffer is set; an unchanged `Serial()` is damage 0. The engine's
  read fences keep the host from drawing over a buffer before it is read;
  if `dvvk_implicit_failed()`, hold it until the engine's ticket is done.
* Mixed frame, Kodi's GL draws: `CQtUiGlImport::Texture(buffer)` imports
  each buffer once, cached by id; sample it with rows top first and release
  the handle once the draw is flushed.
* KMS scanout: `requireScanout` and the plane's `IN_FORMATS` as `modifiers`;
  hold the buffer until the flip that replaces it has completed.
* Presentation thread: 3 buffers; it may acquire and release from its own
  thread while the main thread calls `Frame()`.

A lost device is handled inside `Frame()`: `GetError()` says so, and the
scene graph is rebuilt on a new device with new buffers (new ids) and its
textures loaded again. Held buffers of the old device stay readable until
released.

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

Two skin settings switch Qt off at run time, in place:

* `Skin.HasSetting(QtUiOff)`: guilib draws every window.
* `Skin.HasSetting(QtUiNativeOff)`: native windows (below) are not used;
  their windows are drawn from their converted QML, or by guilib.

## QML module `Kodi` (C++, in host/)

Every object finds its window through the context property `kodiWindowId`,
set on the window root's context.

| Type | Properties in | Properties out |
| --- | --- | --- |
| `InfoBool` | `expression`, `containerId: 0`, `itemIndex: -1` | `value: bool` |
| `InfoLabel` | `text`, `fallback`, `containerId: 0`, `itemIndex: -1`, `image: false`, `infoUpdate: 0` | `value: string` |
| `ControlState` | `controlId` | `exists`, `visible`, `focused`, `enabled`, `selected`, `type`, `label`, `label2`, `texture`, `value`, `scroll`, `x`, `y`, `width`, `height`, `cursor`, `cursorShown`, `hint`, `color`, `highlightStart`, `highlightEnd` |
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
* Colour button: `color` is the colour it shows (transparent for other
  kinds).
* Label: `highlightStart` to `highlightEnd` (exclusive, in characters) is
  the part guilib draws in the text colour and the rest dimmed, as the
  numeric input shows the field of a date, time or IP address being typed;
  equal when none is.
* Settings slider (`sliderex`): `selected` while it takes Left and Right.
  Select switches that on and off; losing the focus switches it off. A
  slider's `value` is its position in its range, whatever its value type.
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
QML that scrolls a view in answer to the view's own signals defers that
(`Qt.callLater`): a view emits them while it lays itself out, and does not
survive being scrolled then.

## Window roots

A window's QML root has:

* `property bool open`: the host sets it true once the window is created
  and false when guilib starts closing it; the root plays the window's open
  and close animations from it. The host destroys the root when guilib has
  finished closing the window.
* `property int skinWidth`, `skinHeight`: the skin's coordinate space; the
  host scales the root to the output.

## Native windows

A window can instead be written by hand for Qt Quick:
`<native dir>/<Name>.qml` wins over `<skin dir>/<Name>.qml`, and
guilib then neither processes nor draws its controls; the QML does all of
it, with the Kodi types above and these. Both kinds share the one scene,
`SetWindowOrder` and the open/close/destroy cycle.

The native dir is the skin's own `native/` if it holds any `.qml`; it
replaces Kodi's set whole. Otherwise it is the set Kodi installs for the
active skin, `special://xbmc/qtui/native/<skin id>/`: `native/` here, for
Estuary YBLOD, with its shaders baked to `.qsb` (SPIR-V for Vulkan, GLSL
for OpenGL). For development, `QTUI_SKIN_DIR` names another skin dir.

The image's Qt carries only the QML modules these windows and the converted
skin import: `QtQml`, `QtQuick`, `QtQuick.Shapes`, and Kodi's own. A window
that imports anything else (`QtQuick.Layouts`, `QtQuick.Controls`,
`QtQuick.Effects`, `QtQuick.Window`, ...) does not load until the image's
`qt6declarative` recipe keeps that module.

The root:

* is a `FocusScope` with `property bool open`, as above; it gets active
  focus while its window is the input window (`SetInputWindow`; opening a
  native window makes it one).
* may have `property bool busy`, true while it plays its open or close
  transition; `IsWindowBusy` reports it so Kodi can keep the window until
  the transition is done.
* may have `property bool keepAlive: true`: when its window is destroyed
  the root is set not `open` and hidden instead, and opening the window
  again (same id and file) shows it again with its objects and models as
  they were. It should let go of its images while not `visible`, and not
  follow the player or the window under it then: a playback start would
  lay out every kept root otherwise. Kept
  roots go with the skin directory and with `SetNativeWindowsEnabled`.
* may have `readonly property bool earlyKeys: true`: moves (arrows,
  page up/down, first/last) are then answered as they arrive, ahead of
  Kodi's main loop, and `Kodi.answeringEarly` is true while they are
  delivered. A move whose handler has to reach Kodi (`execute`, a call
  that asks Kodi) declines the key then (`event.accepted = false`): Kodi
  delivers it again at the next rendezvous, where the call does not wait.
* is laid out 1080 high and as wide as the output's aspect gives,
  whatever the output; the host renders it at the output's resolution
  (`SetDevicePixelRatio(height / 1080)`). `Image.sourceSize` is in those
  units and images are decoded at it times the ratio. Converted windows are
  unaffected.

Input: Kodi's navigation actions arrive through `SendAction` as Qt key
events to the focused item (`Key_Left` ..., `Key_Return` select,
`Key_Back` back/previous menu, `Key_Menu` context menu, `Key_Info`,
`Key_PageUp/Down`, `Key_Home/End` first/last page, `Key_Media*` player
keys; held keys are auto-repeat). While a key event is delivered,
`Kodi.holdTime` is how long Kodi has seen the key held, in ms (0 for a
press). Other actions go to the singleton's `actionTriggered(action)`
signal (`id`, `name`, `windowId`, `holdTime`, `text`: the typed character
of `KEY_UNICODE`, `accepted`). An action that QML does not accept returns
false, and Kodi handles it as usual.

On the Kodi side a native window stays a `CGUIWindow`: it is activated,
initialised and closed as before, keeps its properties, history and
window messages, and `Window.IsActive` and friends hold. Only its controls
are left alone: guilib neither processes nor renders them, and the window
itself takes no action but back and previous menu. An action goes first to
the QML of the topmost modal dialog or active window, if that is native.
When guilib closes a native window it waits for the root's `busy` to end
(at most two seconds); a window opened again before that keeps its root.
The root is destroyed with the window, so focus is not remembered across
activations.

Kodi's window takes the item actions of its view (queue, play next, delete,
record, a letter jump) from the view's click, which a native page bypasses.
`native/ItemActions.qml` passes them on for a `MediaWindow` page: while
`enabled` (its list has the focus, not its options, a header or a sheet),
the action ids in `clicks` go to the window as its view's click on `row`,
so Kodi asks what it asks for its own view, and the letter and SMS jumps go
to the view by `sendAction`. The TV channels and guide, whose rows are a
`TvModel`'s, give delete, record and the timer rule to `TvModel.act`.

Singleton `Kodi`, in addition to `color()`:

* `execute(builtin)`: runs a built-in for the input window (posted, as clicks
  are: posted work runs in Kodi's message pump once the frame drawn after
  it was asked for has been presented, and a window's clicks also wait
  until no modal loop of guilib is running); `localize(id)`;
  `evaluate(condition)` once, where `InfoBool` would follow it;
* `image(url)`: the `Image.source` of an image Kodi can load (art URLs,
  `special://`, skin media). Decoding is on worker threads, at
  `sourceSize`. Decoded images are handed to Qt a frame's upload budget at
  a time, oldest first, each as a texture of its own (no atlas). An image
  no longer wanted is not decoded if its decode has not begun, nor uploaded.
* `imageTone(url, region)`: what the image looks like in `region` (a rect in
  its coordinates, 0..1), measured on a 16 by 16 grid when it was decoded,
  for fitting what is drawn over it: `color` (the mean), `luminance` (mean
  relative luminance), `peak` (the relative luminance 95% of each touched
  cell is at or under, the highest of those). `null` until the image has
  been decoded, so bind it to `Image.status`.

`DirectoryModel` is a list model over what `<content>` gives guilib
containers: `path`, `limit`, `sortBy`, `sortOrder`, `target`, `browse`,
`active` (false closes it). Out: `status` (`Null`, `Loading`, `Ready`,
`Error`), `updating`, `count`. Its roles are the row fields of the item
field table (`QTUI_ROW_FIELDS` in `host/QtUiBackend.h`): `label`, `label2`,
`path`, `isFolder`, `isParentFolder`, `mediaType`, `dbId`, `title`,
`tvShowTitle`, `year`, `season`, `episode`, `rating`, `duration`
(seconds), `playCount`, `resumePercent`, `isPlaying`, `isSelected`, and
`key` and `art` (poster, thumb, fanart, landscape, clearlogo, banner,
icon, with the list's fallbacks). Methods: `itemAt(row)`, the row's
`MediaItem`; `info(row, "ListItem.Genre")` for any other label;
`get(row)`, `indexOf(path)`; `act(row, action)` with an action's keymap
name or id, and `activate(row)`, `play(row)`, `showInfo(row)`, `contextMenu(row)`.
`play(row)` of a channel switches to it as Kodi's channel dialogs do.
Updates arrive as inserts, removes, moves and changes found by the rows'
keys (a longest increasing run of rows stays, the others move), or as one
reset when that would take more than max(64, 5% of the rows) signals; a
row whose item changed in place (art arriving, a watched toggle) is one
data change. In Kodi each list is a `CDirectoryProvider`, as a container's
`<content>` is: it loads on a job thread and loads again after library and
playback changes, so the lists of a window fill in no particular order.

A `MediaItem` has every field of the table, row and detail fields
(`QTUI_DETAIL_FIELDS`: `plot`, `genre`, `director`, stream labels, ...,
formatted as Kodi's `ListItem` labels are, spoiler rules applied), `key`
and all of its art, each a property of its own. `itemAt(row)` gives the
same object for a row while it is referenced and keeps it up to date
wherever the row goes. `loadDetails()` reads `cast`, `streams` and
`versions` from the library on a job; `detailsLoaded` turns true when they
are there. `Kodi.player.item` is a `MediaItem` too.

`MediaWindow` is the list a media window (Videos, Music, ...) shows, as its
view control has it: the same methods as `DirectoryModel`, and its `level`
the same roles, but the rows, their order and the selection are the window's, so sorting, filtering,
history and drilling stay Kodi's. The parent folder item ("..") is not a
row, as Back goes up; Kodi selecting it selects the first row. Out: `ready` (the view has been given
items), `path`, `label`, `content`, `art`, `properties` (the directory's),
`view` and `views` (`{id, type, label}` of the skin's views; `type` is
guilib's view type: `list`, `bigwrap`, ...), `current`, the selected row's
`MediaItem` (one object that follows the selection). `currentIndex` is the
window's selection both ways: setting it selects the item in Kodi, and Kodi
selecting one (a window opening on its last item, a re-sort) sets it and
emits `windowSelected()`, once the rows are there. `act(row, action)` and
friends select the row and send the click to the window, which plays,
drills or opens it as guilib would. In Kodi, `CMediaWindowSource` follows
the window's `CGUIViewControl` through the hooks of `ViewHooks.h`: the
items are copied when the view is given them, and the selection on every
change; nothing is read while idle.

While the window fetches a directory, `loading` is true: for a native
window Kodi runs the fetch on a thread of its own and keeps drawing the
window (`QTUI_WAIT_FOR_DIRECTORY` in `GetDirectoryItems`) instead of
showing the busy dialog, and the rows shown are the old ones;
`loadingPath` is the directory it goes to (empty for the one shown) and
`loadingNavigation` where that is from the one shown. `act()` and
`sendAction()` are refused then; `cancelLoad()` stops the fetch, and the
window stays in its directory. When the window is given another directory,
`navigating(navigation)` is emitted while the old rows are still there,
then the rows change; `navigation` is `MediaWindow.Down` (the new path is
below the old), `Up`, or `Jump`. `letters` is `[{letter, row}]`, where each
first letter of the sort labels starts. `sendAction(id, text)` gives a
letter action (next or previous letter, SMS 2 to 9, a typed letter with its
`text`) to the window's container, which moves the selection as guilib
would.

Each directory the window shows is a `MediaLevel` of its own, a list model
with the directory's `path` (without options), `label`, `content`, `art`,
`properties`, `view`, `currentIndex` and `depth`. `level` is the live one:
the rows and the model methods of `MediaWindow` are its. `levels` is a list
model (role `level`) of all of them, so that a view can be kept for each.
A level the window can go back to by Kodi's history keeps the rows it had
when the window left it (`depth` its place in the history); when it is live
again, the rows the window gives it arrive as a diff of those, never as a
reset. A level the history dropped is pooled (`depth` -1), up to
`MediaWindow.POOLED` of them: the next directory of its content and view
takes it over, as a diff if it is the same directory, else as its rows
removed and the new inserted, so that a view keeps its delegates.
`loadingLevel` is the level that has rows of `loadingPath`, if one has.

The window's side menu is there too: `sorts` (the names of the sort
methods), `sort` (the one in use), `order` (`ascending`, `descending`, or
empty), `watched` (the watched mode's name, empty where the window has
none) and `filter`, all notified by `optionsChanged()`. `setSort(index)`,
`toggleOrder()`, `setView(id)` (one of `views`; Kodi keeps it for the
content, so the converted window shows that view), `nextWatched()`,
`setFilter(text)`, `openFilter()` (the filter dialog, or the keyboard where
there is none) and `search()` reach the window as its side menu's controls
and the `Container.*` built-ins would, posted as clicks are. When the rows
of the same directory change (a sort, a filter, items gone),
`rearranging()` is emitted with the old rows and `rearranged()` with the
new, so that a view can move its items from where they were.

For scripts that walk a native media window: Left in the first column
opens its side menu, and a key there can change the sort or the view,
which Kodi saves for that directory (a row in its view states).

`native/MyFavourites.qml` shows the favourites window's directory as a
wall of the `SquareTile`s Home's favourites row has; the window runs a
favourite on select, and its context menu moves, renames and removes it.

`TvModel` is a list model of the channels of a TV (`radio: true`: radio)
channel group, as Kodi's channel windows show it: roles `number`, `name`,
`icon`, `archive` (catchup), `recording` and `programmes`. Out: `ready`,
`groups` (`{id, name, count}`), `group` (writable: shows that group's
channels, and Kodi's windows show it from then on), `groupName`, `playing`
(the row that plays, or -1), `count`; `channelsReset()` when the rows are
another group's. `want(first, last, from, to)` asks for the programmes of
rows `first..last` between two times (ms since the epoch): each arrives in
its row's `programmes` (`{id, start, end, title, episode, plot, genre,
playable, timer}`; `playable`: it has ended and catchup can play it), is
kept when other rows are asked for, and changes in place when Kodi's guide
does. `act(row, programme, action)` with `select` (as Kodi's guide does,
`epg.selectaction`), `switch`, `info` or `menu` (Kodi's context menu); the
programme 0 is the channel. In Kodi, groups and channels are read on the
main loop when PVR events say they changed; the guide is read by a job,
never on the frame path, and again after EPG and timer events, at most
once a second.

`ImageAdmission` lets items start their images while few are in flight
(`limit`, 4: decoding or waiting for their upload), the most wanted first:
an item calls `request(item)`, and on a coming frame its `admitted`
property is set, in the order of its `priority` property, lowest first;
`release(item)` takes it back. An item whose `image` property names an
image admitted lately is admitted at once, as Qt most likely has it.

`WindowItems` is what the window itself holds, for windows whose code
fills them (dialogs): with `control: 0` its own item, the one `ListItem`
means in it (`item`, a `MediaItem` of row 0); otherwise the items the
window gave its container `control`, with `DirectoryModel`'s roles and
methods. `act()` selects the row in that container and gives it the
action, so the window does what it does for a click on its list.
`click(id)` sends the window a click from its control `id`, as the
control would (posted, as clicks are; not if the control is disabled), so
that window code reached by buttons stays the controller. `active: false`
stops following and lets go of the rows. `native/DialogVideoInfo.qml` reads
its film, show, season, episode or set from control 0, its cast (a set's
films) from container 50, and gives `CGUIDialogVideoInfo` the clicks of
its buttons by their ids (8 play or browse, 9 resume, 11 trailer, 7
rating, 13 same director, 14 versions, 15 extras, 10 art, 6 refresh);
`ControlState` of 6, 7 and 10 tells whether those are offered.
`native/DialogAddonInfo.qml` reads its add-on from control 0 (its
`ListItem.Addon*` labels), its screenshots from container 50 (select runs
Kodi's slideshow), and shows buttons 12, 9, 13, 10, 7, 8, 14 and 6 while
Kodi shows and enables them, with Kodi's labels, clicking them by id; the
auto-update radio button 13 gets `act("select")` so it turns over first.
`native/DialogContextMenu.qml` lists the buttons `CGUIDialogContextMenu`
makes (ids from 1001, their labels read with `ControlState`) and clicks
the one chosen.
`native/DialogSelect.qml` (for `selectdialog` and the player's stream
choices `dialogselectvideo`, `dialogselectaudio` and
`dialogselectsubtitle`, not the games' windows sharing the XML) shows
`CGUIDialogSelect`'s list from container 3, or 6 with details, starts on
the row Kodi selected, and gives it `act(row, "select")` and the clicks of
buttons 5, 8 and 7. A stream's row tells its `stream.*` properties under
its name.
`native/DialogColorPicker.qml` shows the colours `CGUIDialogColorPicker`
puts in panel 6 (their ARGB in `label2`) as swatches, starts on the
setting's colour, moves Kodi's focus with its own (`act(row, "noop")`),
and gives it `act(row, "select")` and the click of cancel 7.
`native/DialogTextViewer.qml` shows heading 1 and text box 5 in pages it
scrolls itself, in the mono font when the text box draws in its own
(`selected`), and selects button 1000, which closes it.
`native/FileBrowser.qml` shows `CGUIDialogFileBrowser`'s directory from
panel 450, or 451 with thumbnails for images, the path label 412 and the
buttons it enables (413 to 416); Kodi's selection and focus follow its
own, since OK and the path label go by Kodi's selected item.
`native/AddonBrowser.qml` is the add-on browser on `MediaWindow`: the
level's rows, each add-on with its status, and the focused one's details.
Its options (`MediaOptions`) add the side menu's buttons after the sort and
the filter (hide foreign 7 and hide incompatible 8 where Kodi enables them,
check for updates 9, settings 5) and leave out search, whose button 8 is
the window's own here.
`native/EventLog.qml` lists the event log the same way, each event with its
`Event.Description`, warnings and errors marked, and adds the side menu's
level 21, show higher levels 22, clear 20 and settings 501 to its options.
`native/DialogMediaSource.qml` is the add and edit source dialog: the paths
of list 10 (Kodi's cursor shown and moved with its own), browse, add and
remove (11, 13, 14), the name 12, and OK and cancel (18, 19); the lit
button follows Kodi's focus when Kodi moves it, as after a remove.
`native/MyPlaylist.qml` is the play queue, video and music: the items as
`EpisodeRow`s with the one playing marked, the focused one's plot, and the
side menu's shuffle 20, repeat 26, save 21 and clear 22 in its options. It,
the event log and the add-on browser put Kodi's focus back on the view when
a side menu button took it, as Kodi's Play, move and letter keys need.
`native/DialogConfirm.qml` (`yesnodialog`, `okdialog` and
`progressdialog`) shows heading 1, text 9 and the progress bar 20 when Kodi
shows it, and clicks buttons 11, 10 and 12.
`native/DialogSettings.qml` is every settings dialog guilib builds on
`DialogSettings.xml` (the player's audio, subtitle and video settings, timer
settings, ...). `native/DialogAddonSettings.qml` is an add-on's settings
(and a PVR client instance's), laid out as the settings sections: its
categories (group list 3), the rows, OK, cancel and defaults (28, 29, 30),
the help (6) and the level (20), the focus moved by Kodi's navigation. `native/SettingsRows.qml` mirrors the rows
`CGUIDialogSettingsBase` puts in group list 5 (`GroupState.children`, each
read with `ControlState`) and operates them with `act()`: Left/Right on a
spin and on a settings slider Select has activated, Select on the others,
so Kodi changes the setting, opens its own select, slider or keyboard, and
shows or hides the rows that depend on it. A kind of control it does not
know shows as a plain row, clicked, and is logged once. Over the playing
video the dialog is a panel at the right edge, as tall as its rows.
`native/DialogSlider.qml` shows `CGUIDialogSlider`'s heading 10, value 12
and slider 11, and hands Left and Right to the slider; Select and Back are
Kodi's. Opened from a row of that panel it sits on the row, in the panel's
column (DialogSettings leaves the row's place in `NativeState`).
`native/SettingsCategory.qml` is the settings sections: Kodi's categories
(group list 3) beside the category's rows (`SettingsRows` on group list 5),
the help (6) and the settings level (20). The arrows go to the focused
control as Kodi's own moves (`act("up")` and so on), so Kodi changes
category as the focus reaches one, and what is lit follows Kodi's focus;
Kodi keeps the category it is in focused while a row has the focus.
`native/SettingsSystemInfo.qml` moves Kodi's focus in the section buttons
(group list 9000) the same way, and shows the section's lines (labels 2
to 13), the privacy policy (text box 30), which scrolls here, the donate
page (group 102) and the memory, CPU and version bar (group 104).
`native/Settings.qml` is the settings menu, the skin's panels 9000, 9002
and 9001 as tiles, and `native/DialogButtonMenu.qml` the power menu (panel
9000); both move Kodi's cursor the same way. Home's search menu
(`native/Custom_1107_SearchDialog.qml`) is the power menu's with a title of
its own, its panel having no heading.
`native/DialogKeyboard.qml` is the on-screen keyboard, a sheet at the
bottom (smaller, and nothing dimmed, over the playing video): the edit
312 as Kodi shows it (masked for hidden input) with its cursor, the keys
Kodi fills (100-172), the function row and Kodi's buttons, and above it
the autocompletion (9010) or the Chinese input (313, 314). The arrows
and Select go to the focused control as Kodi's own; typed characters,
Backspace and a keyboard's Enter are not taken, so the dialog has them.
It is hidden while the numeric input it opens for an IP address is up.
`native/DialogNumeric.qml` is the numeric input, a card in the middle (at
the lower right over the playing video): the question (1), the value (4)
with the field being typed lit by the label's highlight, the pad (10-19,
20, 22) and backspace (23) and done (21). Its keys go as the keyboard's;
digits and the remote's previous and next reach the dialog.
`native/DialogPlayerProcessInfo.qml` is the player information at the foot
of the picture: YBLOD's view in columns while `DV.Enhanced`, else the
skin's pages, the page being `Window(Home).Property(PlayerInfoDialogFocus)`
as the skin's buttons set it when Kodi focuses them (Left and Right move
that focus). `CGUIDialogPlayerProcessInfo` sets the `DV.*` properties from
`DoProcess()` for a native window. The values shown are taken all at once
every 500 ms, so the panel changes at most twice a second.
`native/DialogSubtitles.qml` shows `CGUIDialogSubtitles`'s services (150),
results (120), status (140) and search button (160) and hands Kodi the
presses; the dialog updates those controls from `DoProcess()` for a native
window. `native/VideoOSDBookmarks.qml` is a strip at the foot of the
picture with Kodi's buttons (2, 3, 4 while enabled) over its panel of
bookmarks and chapters (11); Left and Right move Kodi's cursor in the
panel, so Select and the context menu, Kodi's, are for that item.
`native/DialogFullScreenInfo.qml` draws nothing and hands the keys to the
skin's full-screen button (999), whose actions step, skip and open the OSD.

`VideoArea` is where a native window shows the playing video: Kodi draws
it there below the scene, fitted as in full screen, so the window leaves
the rectangle transparent (or dims it with alpha) and draws nothing there
that samples what is behind it. The host gives Kodi the item's rectangle
after the polish of a page in which it changed, and takes it back while
the item is `active: false` or not visible, and when its window closes,
is kept or goes. A window has one: of two in effect, the one given
already stays. Hold `active: false` while the window animates in, or the
video follows every frame of the animation.

`native/VideoOSD.qml` and `native/DialogSeekBar.qml` are drawn over
full-screen video, and `CGUIDialogVideoOSD` and `CGUIDialogSeekBar` stay
their controllers: Kodi opens and closes them as before (the OSD by the
OSD key, Back, a DVD menu; the seek bar by its `<visible>` conditions:
seeking, paused, winding, info shown, the OSD up) and closes the OSD's
settings dialogs with it. The QML plays the player only through
`Kodi.player`'s commands, as clicks of the stand-in buttons would not run
their `<onclick>` actions, and opens the OSD's dialogs (audio, subtitle
and video settings, bookmarks, process info, PVR channels and guide) by
built-ins; those stay converted. Seeks the OSD makes on its bar are its
own (stepped, held keys stepping further, made once the keys rest); Kodi's
own seeking (keys in full screen) is drawn by the seek bar from
`seekTarget`. The seek bar is empty while the OSD is up, as the OSD has a
bar of its own, and under the player information. The OSD in turn stands
down under the dialogs the skin hides its bar for (its settings panels, the
slider, bookmarks, the player information, the channel list and guide), and
comes back when they close with its focus where it was. Both follow playback time only while shown, so neither
costs a frame while closed. The OSD is native for all but a recording
(`qtui-when`); for live TV it adds a strip of the playing channel's group
over the bar, the programme and the timeshift buffer on one bar, and
channel −/+ in place of previous/next. On live TV the seek bar is also
the channel's information Kodi shows after a switch (`showInfo`) and the
channel number being typed (`channelInput`); a switch from the strip shows
the same in the OSD, for as long as Kodi's channel information setting
says, then closes it. Its kicker also says what the skin's seek label
does: the step being gathered (`seekStep`), the offset of a seek for 3 s
after it, and a tempo; and a time typed to jump to shows where a typed
channel number would. A recording keeps the converted seek bar and top
bar. A native window counts as processed, so a
dialog's auto-close (`SetAutoClose`, as the OSD opened by the mouse has)
runs, and a key its QML takes restarts it, as `CGUIDialog::OnAction`
does. `VideoFullScreen` stays converted: guilib
renders the video from that window's `Render()` and marks its dirty
regions in `Process()`, which a native window skips.
`native/Custom_1109_TopBarOverlay.qml` is an empty stand-in for the
yblod skin's bar over the top of the video (title, chapter, clock, end
time), which opens with the seek bar: the native OSD and seek bar carry
all of it at the bottom.
Up from the OSD's bar shows the chapters (`native/ChapterStrip.qml`) in
place of the title block, the facts and the times row, which are gone
while the chapters have focus: the bar's head and the playing chapter's
mark say where playback is, and the bar shows where Select lands (time
and distance; the focused tile names the chapter). Select jumps there and
gives focus back to the bar. A chapter's picture is Kodi's extracted
frame, keyed as the bookmarks dialog keys it, and is asked for only with
`myvideos.extractchapterthumbs` on (`thumb` is empty otherwise, and the
tiles are cards with name and time). Pictures are asked for one at a
time, the focused tile's first, then the others on screen outward from
it, none for tiles off screen or once the chapters have closed; a tile
is the card until its picture fades in. A scrim rises with the strip so
that its names stand on at least the darkness of the title block.
While either is up, the subtitles showing are kept above it: each sets
the top of its panel in `SubtitleRoom`, which sends the lower one as
`setSubtitleLimit(y)` (scene pixels of 1080, -1 for none). The host moves
the subtitles up with `SetSubtitleVerticalPosition(…, false)`, never
saving, and puts back the position it found when no panel is up, while
Kodi's subtitle calibration is open, when playback stops or the
subtitles are hidden; a position the player changed meanwhile is left
alone.

A native file whose first lines hold `// qtui-when: <condition>` is native
only while the condition holds, in that window: it is evaluated when the
window opens and whenever its view is given items, and the window's
converted QML is shown otherwise (`native/MyVideoNav.qml`: every level of
the Videos window but music videos, a folder of files as rows of
`EpisodeRow`; an add-on directory whose content has no view of its own is
listed as a poster wall when at least half of its first 60 items have a
poster and as rows otherwise, decided once per directory when its items
are there and kept for that path;
`native/DialogVideoInfo.qml`: any video but a music video).

Native roots share one engine, so QML singletons of `native/` are shared
between windows. `Handoff` passes an image from one window to the next:
the library offers its focused poster or still (`offer(key, image,
rect)`) before it asks for the info dialog, the dialog takes it if its
item has that key and flies it from there, and gives it back on close.
While the dialog covers it (`covering`) the library shows its own
backdrop with the dialog's `fanart` and `textArea`; opened anywhere else
the dialog has a backdrop and an entrance of its own.

The stand-in controls of a native window are not processed, but
`ControlState.visible` still follows their `<visible>` conditions.

Writing native QML for this host:

* Animations run on Kodi's frame clock. `Timer` does not: wait with a
  `PauseAnimation` or `NumberAnimation` instead.
* `ListView`'s highlight animations stop on a wall-clock timer about a
  second after they arrive, and the scene keeps drawing until then; set
  `highlightFollowsCurrentItem: false` and move focus decoration yourself.
* Keep `InfoBool` and `InfoLabel` at the window's or a section's level,
  not in delegates; the model's roles and `info()` serve items.
* Shaders are `ShaderEffect`s with `.qsb` files baked at build time (see
  `native/CMakeLists.txt`); no OpenGL calls or GLSL sources.
* Prefer the state model's objects (below) to `InfoBool` and `InfoLabel`.

## State model

Native windows read Kodi's state from typed objects that change when Kodi
announces a change, not from conditions evaluated every frame. Once per
frame, before anything is polled, the host takes a `StateBatch` from the
backend (`IBackend::TakeStateChanges`): only the domains that changed, and
of those only what differs from the last batch. It stores the whole batch,
then notifies; an object notifies only for properties whose value changed.

Objects of the singleton `Kodi` (all read-only properties):

| Object | Properties | Methods |
| --- | --- | --- |
| `windows` | `active` (id), `activeName`, `dialogs` (ids), `modalDialog`, `visibleModalDialog` | `status(window)`, `windowProperty(window, name)` |
| `skin` | `theme`, `colors`, `aspectRatio` | `setting(name)`, `string(name)`, `setBool(name, value)`, `setString(name, value)`, `reset(name)` |
| `library` | `known`, `hasMovies`, `hasMovieSets`, `hasTvShows`, `hasMusicVideos`, `hasVideo`, `hasMusic`, `hasSingles`, `hasCompilations`, `hasBoxsets`, `scanningVideo`, `scanningMusic`, `scanning` | |
| `clock` | `now`, `time`, `date`, `shortDate` (minute by minute); `timeSeconds`, `seconds`; `timeFormat`, `dateFormat`, `am`, `pm` (the region's, as `CDateTime` takes them) | |
| `weather` | `fetched`, `updating`, `provider`, `location`, `lastUpdated`, `condition`, `temperature`, `feelsLike`, `humidity`, `wind`, `icon`, `fanartCode` | `data(key)` |
| `system` | `profileName`, `profileThumb`, `hasPvrClient`, `discPresent`, `discLabel` | |
| `addons` | | `status(id)` |
| `volume` | `level` (0..1), `percent`, `muted` | `setLevel(level)`, `toggleMute()` |
| `player` | `active`, `playing`, `paused`, `hasVideo`, `hasAudio`, `hasGame`, `isRemote`, `isLive`, `caching`, `canSeek`, `canPause`, `speed`, `tempo`, `seeking`, `seekStep` (s), `cacheLevel`, `endTime`; `position`, `seconds`, `duration`, `remaining` (ms but `seconds`), `progress` (0..1), `cached`, `seekTarget` (-1 if none), `seekPending`, `chapter`, `liveOrigin` (ms since the epoch of position 0, 0 if the stream has no clock), `bufferStart` (ms, where a live stream's buffer begins), `showInfo` (Kodi shows the playing item's information), `channelInput` (the channel number being typed); `chapters` (`{name, start, end, thumb}`), `audioStreams`, `audioStream`, `subtitleStreams`, `subtitleStream`, `subtitlesOn`, `video`, `hasMenu`, `playlistPosition`, `playlistLength`, `live`; `item` | `playPause()`, `stop()`, `seekTo(ms)`, `seekBy(ms)`, `playChapter(index)`, `setAudioStream(id)`, `setSubtitle(id)` (-1 hides), `setSubtitleLimit(y)`, `setSpeed(speed)`, `next()`, `previous()` |
| `player.item` | a `MediaItem`: the item field table, `key`, `art` (map) | `loadDetails()` |
| `settings` | | `setting(id)`, `set(id, value)` |

Keyed state, shared by everyone who asks for the same key:
`skin.setting(name)` and `skin.string(name)` and `weather.data(key)` give
`{value, exists}`, `windows.windowProperty(window, name)` too (`exists`:
set on the window); `windows.status(window)` gives `{active, visible,
topmost}` as `Window.IsActive`, `Window.IsVisible`,
`Window.IsDialogTopmost` take the name; `addons.status(id)` gives
`{installed, enabled, name, version, icon}`; `settings.setting(id)` gives
`{value, exists, enabled, visible}`, the value of the setting's type (bool,
int, real or string). The same as elements:
`SkinSetting { name; string: false }` (`value`, `isSet`, writable
`value`), `WindowProperty { window: "home"; name }` (`value`, `exists`,
`set(value)`, `clear()`), `AddonStatus { addonId }`, `WindowStatus {
window }`, `Setting { settingId }` (writable `value`, `exists`, `enabled`,
`visible`). Writes run built-ins (`Skin.SetBool`, `SetProperty`, ...) or set
the setting, and come back as changes in a later batch.

Some state costs something to follow, and is followed only while a
binding or a `Connections` uses it: `clock.timeSeconds` and
`clock.seconds` (otherwise the clock changes once a minute), `weather`
(reading it is what makes Kodi fetch and refresh it), and the player's
time properties. A function passed to a signal's `connect()` keeps its
domain followed until it is disconnected. The time properties are derived
on the Qt side from a sample (time, frame time, rate), so they change
every frame while playing without the backend being asked, on pages drawn
while Kodi's main loop is busy too. A new sample less than a second off
what is shown, at the same rate, is eased into over half a second; one
after a jump (a seek, a start) is taken as it is. `cached` is the end of
what is buffered (ms, at least `position`); `seekTarget` is where Kodi's
seek handler will land while it collects steps (`seeking`, `seekStep`),
and `chapter` the index in `chapters` that `position` is in. `endTime` is
when playback will end at the speed it goes, in the regional time format,
to the minute.

The player's details come in a domain of their own, read when playback
changes and once a second while something plays: `chapters` (`{name,
start, end}`, ms), `audioStreams` and `subtitleStreams` (`{id, name,
language, codec, channels, forced, external}`, in Kodi's order; `id` is
what the setters take), `video` (`width`, `height`, `codec`, `hdrType`,
`aspect`, `audioCodec`, `audioChannels`, `audioLanguage`), and for live TV
`live` (`channelName`, `channelNumber`, `channelIcon`, `title`, `start`,
`end` in ms since the epoch, `nextTitle`, `nextStart`, `nextEnd`,
`channelPath` (the channel in the group it plays from), `recording`,
`canRecord`, `timeshift`, `hasTeletext`; read again when the programme
ends, else every 30 s). `Style.streamBadges()` makes badges
of `video`.

The player's methods are commands (`PlayerCommand`), queued and applied on
Kodi's main loop in order; they never wait, also while the main loop is
busy. A seek (`seekTo`, `seekBy`, `playChapter`) shows its target as the
position at once and holds it until Kodi has applied the command and
reported a jump, or for three seconds.

`InfoBool` and `InfoLabel` in a native window: a condition or a single
`$INFO[...]` label that the state model covers (`Skin.HasSetting`,
`Skin.String`, `Window(...).Property`, `Window.IsActive` and friends,
`Library.HasContent`, `Library.IsScanning`, `System.HasAddon`,
`System.AddonIsEnabled`, `System.GetBool`, `System.HasPVRAddon`,
`System.HasMediaDVD`, the
modal dialog conditions, `Player.HasMedia` and the like, `Weather.*`,
`System.Time`, `System.Date`, `String.IsEmpty` and `String.IsEqual` of
those, `!`, `+`, `|`, brackets, and the skin's expressions (`$EXP[name]`)
made of them; see `QtUiCondition.cpp`) follows it and is never polled.
Anything else is asked once a second, or every `interval` ms (`interval: 0` every frame).
Item conditions and labels (`containerId`, `itemIndex`) are polled as in
converted windows, which are unchanged. `QTUI_STATE_VERIFY=1` also asks
Kodi for the covered ones once a second and logs where they differ.
`DirectoryModel`'s state (`generation`, `updating`), its rows that changed
in place and the answers to `loadDetails()` come in the batch as well.

### What a backend provides

* `TakeStateChanges(batch)`: once a frame, the domains that changed since
  the last call, each only if its value differs from the last sent; the
  first call after a skin is loaded carries every domain. Returns false if
  nothing changed. It must not block: anything slow is read by a job and
  handed over in a later batch.
* `SubscribeState(domains)`: which of `STATE_CLOCK_SECONDS`,
  `STATE_WEATHER`, `STATE_PLAYBACK_CLOCK` are used now; they are read only
  then. Newly subscribed domains come in the next batch.
* `WatchState(key)`: the key's value now; from then on the key is in a
  batch whenever it changes. Keys are watched for the host's lifetime.
* `ExpandCondition(condition)`: the condition with the skin's `$EXP[...]`
  put in, as the skin's XML gets them.
* `SendPlayerCommand(command)`: queue a player command. Unlike the others
  it may be called on any thread and must not block; `PlayerState::command`
  is the id of the last one applied.
* `OpenMediaWindow(windowId)`: a list handle for a media window's view,
  or -1; its state (`STATE_MEDIA_WINDOW`) carries the directory, the views
  and the selection with a sequence number, so that a stale one does not
  undo `SelectMediaItem(handle, row)` from the QML, and the side menu's
  sort, order, watched mode and filter, which `SendMediaCommand()` changes.

All of them are called on the scene's thread. In Kodi (`StateTracker.*`),
Kodi's announcements, GUI messages, setting and add-on events and the
hooks of `StateHooks.h` (`QTUI_STATE_CHANGED(domain)` in Kodi's code) only
set bits in an atomic, from any thread and at any time of the process's
life; the batch is read on the GUI thread, for the marked domains only.
The library's content is read by a job; a list is pumped when its
directory job finishes or an event invalidates it, and once a second if
its path, sort, limit or browse mode has info labels, which have no event.
Its rows are read again where the item's info generation changed, after
the background info loader loaded an item or an `UPDATE_ITEM`,
`REFRESH_THUMBS` or `REFRESH_LIST` went to all windows, and all of them
for `isPlaying` when the playing item changes.

## Player and fixtures

`qtui-player --skin <dir> --window Home --fixture f.json --out home.png`
renders a window with a fixture backend in place of Kodi. The fixture gives
values for info conditions and labels, control and container states, items
and lists; anything missing is false or empty. A script plays input and
writes frames (player/README.md).

The state model's values come from the fixture's conditions and labels
(`Library.HasContent(movies)`, `System.Time`, ...) and from its `"state"`
object, flat names to values (`"skin.bool.<name>"`, `"property.home.<name>"`,
`"setting.<id>"`, `"player.active"`, `"playback.time"`, ...;
`player/StateStore.cpp` lists them), and its `"expressions"` give skin
expressions for `$EXP[name]`. The script command `state <name> <value>`
changes one and runs a frame.
Its `"player"` object gives the player's details (`chapters`, `audioStreams`,
`subtitleStreams`, ..., named as `Kodi.player` has them) and `seekDelay`:
the fixture applies player commands itself, a seek that many ms after it
is sent, and logs each (`player <command> <value>`).

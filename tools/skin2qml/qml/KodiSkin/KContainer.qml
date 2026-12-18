import QtQuick
import Kodi

// list, fixedlist, wraplist and panel. guilib keeps the items, offset, cursor
// and scroll position; this places one layout instance per item on screen,
// as CGUIBaseContainer::Render and CGUIPanelContainer::Render do, reusing
// instances as items scroll.
KControl {
    id: ct

    property string kind: "list"
    property bool horizontal: false
    property var renderOffset: [0, 0]
    property int focusPosition: 0
    property int startMovement: 0
    property int endMovement: 0
    property string alignY: "center"
    property var layouts: []          // [{focused, w, h, cond, load, component}]

    property QtObject cs: null
    property var normalLayouts: []    // [{def, bool}] that survived their load condition
    property var focusedLayouts: []
    property var pool: []             // [{comp, obj}]
    property bool ready: false

    clip: true

    Component { id: containerStateComponent; ContainerState {} }
    Component { id: boolComponent; InfoBool {} }

    function pickLayout(list) {
        for (var i = 0; i < list.length; i++)
            if (list[i].bool === null || list[i].bool.value)
                return list[i].def;
        return list.length ? list[0].def : null;
    }

    function size(def, horiz) { return horiz ? def.w : def.h; }

    // [{index, x, y, focused}] of the items on screen, focused item last
    function entries() {
        if (!cs || !cs.exists || cs.itemCount <= 0)
            return [];
        var L = pickLayout(normalLayouts), F = pickLayout(focusedLayouts);
        if (!L || !F)
            return [];
        var n = cs.itemCount;
        var ox = renderOffset[0], oy = renderOffset[1];
        var sizeL = size(L, horizontal), sizeF = size(F, horizontal);
        if (sizeL <= 0)
            return [];
        var S = cs.scroll;
        var pos = horizontal ? ox : oy;
        var end = horizontal ? width : height;
        var out = [], focusedEntry = null;
        var current, focused, e;
        if (kind === "panel") {
            var rows = Math.trunc(S / sizeL);
            var across = size(L, !horizontal);
            var perRow = Math.max(1, Math.floor((horizontal ? height : width) / across));
            pos += rows * sizeL - S;
            current = rows * perRow;
            var col = 0;
            while (pos < end && current < n) {
                if (current >= 0) {
                    focused = current === cs.offset * perRow + cs.cursor && cs.focused;
                    e = { index: current, focused: focused,
                          x: horizontal ? pos : ox + col * across,
                          y: horizontal ? oy + col * across : pos };
                    if (focused) focusedEntry = e; else out.push(e);
                }
                if (col < perRow - 1) {
                    col++;
                } else {
                    pos += sizeL;
                    col = 0;
                }
                current++;
            }
        } else {
            var offset = Math.floor(S / sizeL);
            pos += offset * sizeL - S;
            if (cs.offset + cs.cursor < offset)
                pos += sizeF - sizeL;
            current = offset;
            while (pos < end) {
                var itemNo = kind === "wraplist" ? ((current % n) + n) % n : current;
                if (itemNo >= n)
                    break;
                focused = current === cs.offset + cs.cursor;
                if (itemNo >= 0) {
                    e = { index: itemNo, focused: focused,
                          x: horizontal ? pos : ox, y: horizontal ? oy : pos };
                    if (focused) focusedEntry = e; else out.push(e);
                }
                pos += focused ? sizeF : sizeL;
                current++;
            }
        }
        if (focusedEntry)
            out.push(focusedEntry);
        return out;
    }

    function relayout() {
        if (!ready)
            return;
        var list = drawn ? entries() : [];
        var L = pickLayout(normalLayouts), F = pickLayout(focusedLayouts);
        var used = [];
        var assign = [];
        // keep an item on the instance that already shows it
        for (var i = 0; i < list.length; i++) {
            var comp = list[i].focused ? F.component : L.component;
            assign.push(null);
            for (var j = 0; j < pool.length; j++) {
                if (!used[j] && pool[j].comp === comp && pool[j].obj.visible
                        && pool[j].obj.itemIndex === list[i].index) {
                    used[j] = true;
                    assign[i] = j;
                    break;
                }
            }
        }
        for (i = 0; i < list.length; i++) {
            if (assign[i] !== null)
                continue;
            comp = list[i].focused ? F.component : L.component;
            for (j = 0; j < pool.length; j++) {
                if (!used[j] && pool[j].comp === comp) {
                    used[j] = true;
                    assign[i] = j;
                    break;
                }
            }
            if (assign[i] === null) {
                var obj = comp.createObject(ct, { visible: false });
                pool.push({ comp: comp, obj: obj });
                used[pool.length - 1] = true;
                assign[i] = pool.length - 1;
            }
        }
        for (j = 0; j < pool.length; j++)
            if (!used[j])
                pool[j].obj.visible = false;
        for (i = 0; i < list.length; i++) {
            var o = pool[assign[i]].obj;
            o.itemIndex = list[i].index;
            o.x = list[i].x;
            o.y = list[i].y;
            o.z = list[i].focused ? 1 : 0;
            o.hasFocus = list[i].focused && cs.focused;
            o.visible = true;
        }
    }

    function schedule() { Qt.callLater(relayout); }

    onDrawnChanged: schedule()
    onWidthChanged: schedule()
    onHeightChanged: schedule()

    Component.onCompleted: {
        if (controlId !== 0) {
            cs = containerStateComponent.createObject(ct, { controlId: controlId });
            cs.itemCountChanged.connect(schedule);
            cs.offsetChanged.connect(schedule);
            cs.cursorChanged.connect(schedule);
            cs.scrollChanged.connect(schedule);
            cs.focusedChanged.connect(schedule);
            cs.existsChanged.connect(schedule);
            cs.generationChanged.connect(schedule);
        }
        var normal = [], focusedList = [];
        for (var i = 0; i < layouts.length; i++) {
            var def = layouts[i];
            if (def.load !== "") {
                var once = boolComponent.createObject(ct, { expression: def.load });
                var keep = once.value;
                once.destroy();
                if (!keep)
                    continue;
            }
            var b = null;
            if (def.cond !== "") {
                b = boolComponent.createObject(ct, { expression: def.cond });
                b.valueChanged.connect(schedule);
            }
            (def.focused ? focusedList : normal).push({ def: def, bool: b });
        }
        normalLayouts = normal;
        focusedLayouts = focusedList;
        ready = true;
        relayout();
    }
}

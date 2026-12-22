/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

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
    property int cacheItems: 0
    property var layouts: []          // [{focused, w, h, cond, load, component}]

    property QtObject cs: null
    property var normalLayouts: []    // [{def, bool}] that survived their load condition
    property var focusedLayouts: []
    property var pool: []             // [{comp, obj}]
    property bool ready: false

    // Items sit in content coordinates and the content is translated by the
    // scroll value, so a relayout is needed only when the first slot or the
    // scroll direction (CGUIBaseContainer::GetCacheOffsets) changes.
    readonly property real scrollValue: cs ? cs.scroll : 0
    property real slotSize: 0
    property int slot: 0
    property int scrollDir: 0
    property real lastScroll: 0

    clip: true

    Item {
        id: content
        x: ct.horizontal ? -ct.scrollValue : 0
        y: ct.horizontal ? 0 : -ct.scrollValue
    }

    onScrollValueChanged: {
        var S = scrollValue;
        var dir = slotSize > 0 && S % slotSize === 0 ? 0 : S > lastScroll ? 1 : S < lastScroll ? -1 : scrollDir;
        lastScroll = S;
        var sl = slotSize > 0 ? (kind === "panel" ? Math.trunc(S / slotSize) : Math.floor(S / slotSize)) : 0;
        if (sl !== slot || dir !== scrollDir) {
            slot = sl;
            scrollDir = dir;
            schedule();
        }
    }

    Component { id: containerStateComponent; ContainerState {} }
    Component { id: boolComponent; InfoBool {} }

    function pickLayout(list) {
        for (var i = 0; i < list.length; i++)
            if (list[i].bool === null || list[i].bool.value)
                return list[i].def;
        return list.length ? list[0].def : null;
    }

    function size(def, horiz) { return horiz ? def.w : def.h; }

    // [{index, x, y, focused}] in content coordinates of the items drawn,
    // focused item last. While scrolling, the items for the whole slot are
    // kept so the set does not change every frame.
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
        slotSize = sizeL;
        lastScroll = S;
        var cacheBefore = scrollDir > 0 ? 0 : scrollDir < 0 ? cacheItems : Math.floor(cacheItems / 2);
        var cacheAfter = scrollDir < 0 ? 0 : scrollDir > 0 ? cacheItems : Math.floor(cacheItems / 2);
        var pos = horizontal ? ox : oy;
        var end = (horizontal ? width : height) + cacheAfter * sizeL;
        var out = [], focusedEntry = null;
        var current, focused, e;
        if (kind === "panel") {
            var rows = Math.trunc(S / sizeL);
            slot = rows;
            end += scrollDir === 0 ? S : (rows + 1) * sizeL;
            var across = size(L, !horizontal);
            var perRow = Math.max(1, Math.floor((horizontal ? height : width) / across));
            pos += (rows - cacheBefore) * sizeL;
            current = (rows - cacheBefore) * perRow;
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
            slot = offset;
            end += scrollDir === 0 ? S : (offset + 1) * sizeL;
            pos += (offset - cacheBefore) * sizeL;
            if (cs.offset + cs.cursor < offset)
                pos += sizeF - sizeL;
            current = offset - cacheBefore;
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
                var obj = comp.createObject(content, { visible: false });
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

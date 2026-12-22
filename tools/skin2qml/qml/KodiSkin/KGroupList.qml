/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// <control type="grouplist">: guilib's CGUIControlGroupList layout. Visible
// children are stacked with itemGap; guilib's scroll offset comes from the
// control's state.
KControl {
    id: gl

    property bool horizontal: false
    property real itemGap: 5
    property string align: "left"
    property bool useControlCoords: false

    property real totalSize: 0
    readonly property real scrollOffset: hasState ? state.scroll : 0
    property var members: []
    property var staticMembers: []
    property var dynamic: ({})        // id -> control cloned for a child guilib added
    property QtObject groupState: null
    property bool ready: false

    Component { id: groupStateComponent; GroupState {} }

    clip: width > 0 && height > 0

    function collect(list, item) {
        if (item.condition !== undefined && item.content !== undefined) { // KCond
            if (item.item)
                collect(list, item.item);
            return;
        }
        if (item.drawn === undefined)
            return;
        list.push(item);
    }

    // CGUIControlGroupList::GetWidth/GetHeight: the used size along the list
    function clampSize(v, low, high) { return v > high ? high : (v < low ? low : v); }
    kodiWidth: horizontal ? clampSize(totalSize, minWidth, width) : width
    kodiHeight: horizontal ? height : clampSize(totalSize, minHeight, height)
    width: autoWidth ? maxWidth : 0
    height: autoHeight ? maxHeight : 0

    function sizeOf(c) { return horizontal ? c.kodiX + c.kodiWidth : c.kodiY + c.kodiHeight; }

    // CGUIControlGroupList::Process: CalculateItemGap, GetTotalSize, GetAlignOffset
    function relayout() {
        if (!ready)
            return;
        var size = horizontal ? width : height;
        var n = 0, sum = 0;
        for (var i = 0; i < members.length; i++) {
            if (members[i].drawn) {
                sum += sizeOf(members[i]);
                n++;
            }
        }
        var gap = itemGap;
        if (align === "justify" && n > 0)
            gap = (size - sum) / n;
        var total = sum + n * gap;
        if (total > 0)
            total -= gap;
        totalSize = total;
        var pos = 0;
        if (total < size) {
            if (align === "right")
                pos = size - total;
            else if (align === "center" || align === "justify")
                pos = (size - total) / 2;
        }
        for (var j = 0; j < members.length; j++) {
            var m = members[j];
            if (horizontal) {
                m.x = m.kodiX + pos - scrollOffset;
                m.y = m.kodiY;
            } else {
                m.x = m.kodiX;
                m.y = m.kodiY + pos - scrollOffset;
            }
            if (m.drawn)
                pos += sizeOf(m) + gap;
        }
    }

    function schedule() { Qt.callLater(relayout); }

    onScrollOffsetChanged: relayout()
    onWidthChanged: schedule()
    onHeightChanged: schedule()

    // after the KCond children have created their content
    Component.onCompleted: Qt.callLater(init)

    function adopt(c) {
        c.kodiX = useControlCoords ? c.x : 0;
        c.kodiY = useControlCoords ? c.y : 0;
        c.inGroupList = true;
        c.drawnChanged.connect(schedule);
        c.kodiWidthChanged.connect(schedule);
        c.kodiHeightChanged.connect(schedule);
    }

    function init() {
        var list = [];
        for (var i = 0; i < children.length; i++)
            collect(list, children[i]);
        for (var j = 0; j < list.length; j++)
            adopt(list[j]);
        staticMembers = list;
        if (controlId !== 0) {
            groupState = groupStateComponent.createObject(gl, { controlId: controlId });
            groupState.childrenChanged.connect(rebuild);
        }
        ready = true;
        rebuild();
    }

    // guilib's children of the grouplist, in its order: the skin's own, and
    // clones of the window's templates for those it added
    function rebuild() {
        var kids = groupState ? groupState.children : [];
        if (kids.length === 0) {
            for (var s = 0; s < staticMembers.length; s++)
                staticMembers[s].excluded = false;
            members = staticMembers;
            relayout();
            return;
        }
        var list = [], used = [], keep = {};
        for (var i = 0; i < kids.length; i++) {
            var k = kids[i], m = null;
            for (var j = 0; j < staticMembers.length && !m; j++) {
                if (!used[j] && staticMembers[j].controlId === k.id) {
                    used[j] = true;
                    m = staticMembers[j];
                }
            }
            if (!m && dynamic[k.id] && dynamic[k.id].kodiType === k.type)
                m = dynamic[k.id];
            if (!m && window) {
                var t = window.templateFor(k.id, k.type);
                if (t) {
                    m = t.createObject(gl, { controlId: k.id });
                    // CGUIDialogSettingsBase sizes its controls to the list
                    if (k.id < 0 && !horizontal)
                        m.width = gl.width;
                    m.kodiType = k.type;
                    adopt(m);
                    if (dynamic[k.id])
                        dynamic[k.id].destroy();
                    dynamic[k.id] = m;
                }
            }
            if (m) {
                list.push(m);
                keep[k.id] = true;
            }
        }
        for (var id in dynamic) {
            if (!keep[id]) {
                dynamic[id].destroy();
                delete dynamic[id];
            }
        }
        for (var u = 0; u < staticMembers.length; u++)
            staticMembers[u].excluded = !used[u];
        members = list;
        relayout();
    }
}

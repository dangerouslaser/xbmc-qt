/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// Root of a converted window. The host sets `open` and scales the root from
// skinWidth x skinHeight to the output.
Item {
    id: win

    readonly property bool isKodiWindow: true
    property bool open: false
    property int skinWidth: 1920
    property int skinHeight: 1080

    property int defaultControl: 0
    property string backgroundColor: ""
    property string visibleExpr: ""   // guilib opens and closes the dialog on it
    property int zorder: 0
    property bool system: false
    property real posX: 0
    property real posY: 0
    property var origins: []          // [{x, y, cond}], the first whose cond holds
    property var anims: []

    property int originIndex: -1
    property var templates: ({})      // control id -> Component guilib clones from

    // The control guilib clones for a child it added to a grouplist at run time.
    function templateFor(id, type) {
        var order;
        if (id >= -200 && id < -180)  // CGUIDialogSettingsBase category buttons
            order = [10];
        else
            order = ({ button: [1000, 7], togglebutton: [10], radiobutton: [8],
                       spincontrolex: [9], image: [11], edit: [12, 7], sliderex: [13],
                       label: [14], colorbutton: [15] })[type] || [];
        for (var i = 0; i < order.length; i++)
            if (templates[String(order[i])])
                return templates[String(order[i])];
        return null;
    }

    width: skinWidth
    height: skinHeight

    default property alias content: contentItem.data

    // the window's own animations work in screen coordinates; its controls are
    // placed relative to the window's position
    KGroup {
        id: layer
        width: win.skinWidth
        height: win.skinHeight
        anims: win.anims

        Item {
            id: contentItem
            x: windowState.exists ? windowState.x
               : win.originIndex >= 0 ? win.origins[win.originIndex].x : win.posX
            y: windowState.exists ? windowState.y
               : win.originIndex >= 0 ? win.origins[win.originIndex].y : win.posY
            width: win.skinWidth
            height: win.skinHeight
        }
    }

    // guilib's position: origins and run-time placement (context menu, CenterWindow)
    WindowState { id: windowState }

    Component { id: boolComponent; InfoBool {} }

    function updateOrigin() {
        for (var i = 0; i < originBools.length; i++) {
            if (originBools[i].value) {
                originIndex = i;
                return;
            }
        }
        originIndex = -1;
    }

    property var originBools: []

    Component.onCompleted: {
        var list = [];
        for (var i = 0; i < origins.length; i++) {
            var b = boolComponent.createObject(win, { expression: origins[i].cond });
            b.valueChanged.connect(updateOrigin);
            list.push(b);
        }
        originBools = list;
        updateOrigin();
    }
}

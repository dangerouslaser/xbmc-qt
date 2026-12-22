/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// <control type="fadelabel">: with an id, the label guilib is showing (it cycles
// them); without, the first of its labels that is not empty. A new label fades in.
KControl {
    id: fl

    property var labels: []
    property var labelInfo: ({})
    property string scroll: ""
    property bool scrollOut: true
    property int pauseAtEnd: 0
    property bool randomize: false

    property var values: []
    readonly property string shownText: {
        if (hasState)
            return state.label;
        for (var i = 0; i < values.length; i++)
            if (values[i].value !== "")
                return values[i].value;
        return "";
    }

    Component { id: labelComponent; InfoLabel {} }

    KText {
        id: text
        width: fl.width
        height: fl.height
        text: fl.shownText
        info: fl.labelInfo
        scrolling: fl.scroll !== "never"
        colorState: fl.kodiEnabled ? "text" : "disabled"
        containerId: fl.containerId
        itemIndex: fl.itemIndex; infoUpdate: fl.infoUpdate
    }

    // CGUIFadeLabelControl's fader played in reverse
    NumberAnimation {
        id: fadeIn
        target: text; property: "opacity"; from: 0; to: 1; duration: 200
    }
    onShownTextChanged: fadeIn.restart()

    Component.onCompleted: {
        var list = [];
        for (var i = 0; i < labels.length; i++) {
            var l = labelComponent.createObject(fl, { text: labels[i], containerId: containerId });
            l.itemIndex = Qt.binding(function () { return fl.itemIndex; });
            list.push(l);
        }
        values = list;
    }
}

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// <control type="edit">: a button whose label2 is the text being edited, or
// the hint while it is empty and not focused (CGUIEditControl::ProcessText).
KButton {
    id: ed

    property string hint: ""

    readonly property int cursorPos: hasState && state.cursor !== undefined ? state.cursor : -1
    readonly property string hintText: hasState && state.hint !== undefined ? state.hint
                                                                             : hintValue.value

    // right aligned beside a label, else as the skin aligns it
    label2Align: labelText !== "" ? "right"
                 : labelInfo && (labelInfo.align === "center" || labelInfo.align === "right")
                   ? labelInfo.align : "left"

    // SetStyledText: the cursor is a "|" at the cursor position, transparent
    // while blinked off so the text does not move
    label2Text: {
        var t = hasState ? state.label2 : value2Text.value;
        if (t === "" && !focused && hintText !== "")
            return hintText;
        if (cursorPos < 0)
            return t;
        var cps = Array.from(t);
        return cps.slice(0, cursorPos).join("") + (state.cursorShown ? "|" : "[COLOR 00FFFFFF]|[/COLOR]")
               + cps.slice(cursorPos).join("");
    }

    InfoLabel { id: value2Text; text: ed.label2; containerId: ed.containerId; itemIndex: ed.itemIndex }
    InfoLabel { id: hintValue; text: ed.hint; containerId: ed.containerId; itemIndex: ed.itemIndex }
}

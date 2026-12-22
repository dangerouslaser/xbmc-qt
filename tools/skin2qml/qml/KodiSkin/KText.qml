/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi
import "KUtil.js" as U
import "SkinData.js" as SkinData

// Text placed as CGUILabel places it in its rectangle (this item): offsets,
// alignment, the font's cell metrics for the baseline, truncation or clipping.
Item {
    id: kt

    property string text: ""
    property var info: ({})
    property string colorState: "text"   // text, focused, disabled, selected, invalid
    property bool wrap: false
    property bool scrolling: false        // overflowing text is clipped, not truncated
    property int containerId: 0
    property int itemIndex: -1
    property int infoUpdate: 0
    property bool textBox: false          // CGUITextBox: no offsets, lines scroll by scrollY
    property real scrollY: 0

    readonly property var fontDef: info && info.font && SkinData.fonts[info.font] ? SkinData.fonts[info.font] : null
    readonly property real size: fontDef ? fontDef.size : 20
    readonly property string fontStyle: fontDef ? fontDef.style : ""
    readonly property real ascPx: Math.floor((fontDef ? fontDef.cellAscender : 1.07) * size + 0.5 + 0.5)
    readonly property real cellHeight: ascPx - Math.floor((fontDef ? fontDef.cellDescender : -0.39) * size - 0.5 + 0.5)
    readonly property real lineHeight: Math.round((fontDef ? fontDef.lineHeight : 1.36) * size) * (fontDef ? fontDef.linespacing : 1)

    readonly property real offsetX: !textBox && info && info.offsetX ? info.offsetX : 0
    readonly property real offsetY: !textBox && info && info.offsetY ? info.offsetY : 0
    readonly property string align: info && info.align ? info.align : "left"
    readonly property bool centerY: info && info.alignY === "center"
    // CGUILabel::GetMaxWidth
    readonly property real maxTextWidth: info && info.width ? info.width : width - 2 * offsetX

    readonly property var styled: U.markup(Kodi, text, fontStyle)
    readonly property real aspect: fontDef && fontDef.aspect > 0 ? fontDef.aspect : 1
    // GUIFontTTF's advances (whole pixels, changed by its lighten and bold styles)
    // differ from the unhinted ones Qt lays out with by this much per glyph
    readonly property real meanSpacing: fontDef && fontDef.letterSpacing ? fontDef.letterSpacing / aspect : 0
    readonly property var advances: fontDef && fontDef.advances !== undefined ? SkinData.advances[fontDef.advances] : null
    // text without markup whose characters GUIFontTTF's advances cover: laid out here,
    // as CGUITextLayout does, and drawn line by line with the spacing that gives Kodi's width
    readonly property var layout: advances && text.indexOf("[") < 0 ? kodiLayout(plainText(text)) : null
    readonly property int layoutChars: layout ? layout.text.length - layout.lines.length + 1 : 0
    readonly property real letterSpacing: layout && layoutChars > 0
                                          ? (layout.total / aspect - plainMetrics.advanceWidth) / layoutChars
                                          : meanSpacing
    readonly property real textWidth: !fontDef ? 0 : layout ? layout.width : label.implicitWidth * aspect

    function plainText(t) {
        if (fontStyle.indexOf("uppercase") >= 0) t = t.toUpperCase();
        if (fontStyle.indexOf("lowercase") >= 0) t = t.toLowerCase();
        if (fontStyle.indexOf("capitalize") >= 0) t = U.capitalize(t);
        return t;
    }
    // GUIFontTTF::GetTextWidth of s, or -1 if a character's advance is not known
    function widthOf(s) {
        var w = 0;
        for (var i = 0; i < s.length; i++) {
            var a = advances[s.charAt(i)];
            if (a === undefined)
                return -1;
            w += a;
        }
        return w;
    }
    // CGUITextLayout::WrapText (LineBreakText when not wrapping); null if a width is unknown
    function kodiLayout(s) {
        var lines = [];
        var paragraphs = s.split("\n");
        var maxWidth = wrap ? width : 0;
        var maxLines = !textBox && height > 0 && lineHeight > 0 ? Math.ceil(height / lineHeight) : Infinity;
        for (var p = 0; p < paragraphs.length && lines.length < maxLines; p++) {
            var line = paragraphs[p];
            if (maxWidth <= 0 || line === "") {
                lines.push(line);
                continue;
            }
            var cur = 0, n = line.length;
            while (cur < n && line.charAt(cur) === " ") cur++;
            var start = cur, lastNonSpace = cur, curWidth = 0;
            while (cur < n) {
                var wordEnd = line.indexOf(" ", cur);
                var hasSpace = wordEnd >= 0;
                if (!hasSpace) wordEnd = n;
                var wordWidth = widthOf(line.substring(cur, wordEnd));
                if (wordWidth < 0)
                    return null;
                var spaceWidth = hasSpace ? widthOf(" ") : 0;
                if (curWidth + wordWidth + spaceWidth <= maxWidth) {
                    curWidth += wordWidth + spaceWidth;
                    lastNonSpace = wordEnd;
                    cur = hasSpace ? wordEnd + 1 : wordEnd;
                    continue;
                }
                if (curWidth + wordWidth <= maxWidth) {
                    lines.push(line.substring(start, wordEnd));
                    cur = wordEnd;
                } else if (curWidth > 0) {
                    lines.push(line.substring(start, lastNonSpace > start ? lastNonSpace : wordEnd));
                } else {
                    // a word wider than the line: as many characters as fit, at least one
                    var fit = 0, w = 0;
                    while (cur + fit < wordEnd && w + advances[line.charAt(cur + fit)] <= maxWidth)
                        w += advances[line.charAt(cur + fit++)];
                    lines.push(line.substring(cur, cur + Math.max(fit, 1)));
                    cur += Math.max(fit, 1);
                }
                while (cur < n && line.charAt(cur) === " ") cur++;
                start = lastNonSpace = cur;
                curWidth = 0;
            }
            if (start < n)
                lines.push(line.substring(start));
        }
        lines = lines.slice(0, maxLines);
        var widest = 0, total = 0;
        for (var i = 0; i < lines.length; i++) {
            var lw = widthOf(lines[i]);
            if (lw < 0)
                return null;
            widest = Math.max(widest, lw);
            total += lw;
        }
        return { lines: lines, text: lines.join("\n"), width: widest, total: total };
    }
    readonly property real textHeight: (Math.max(label.lineCount, 1) - 1) * lineHeight + cellHeight
    // CGUITextBox centres the lines that fit on a page
    readonly property real centerHeight: !textBox ? textHeight
        : (Math.max(Math.min(label.lineCount, Math.floor(height / lineHeight)), 1) - 1) * lineHeight + cellHeight

    // CGUILabel::UpdateRenderRect, in this item's coordinates; a button moves the
    // edges apart where its two labels overlap (CheckAndCorrectOverlap)
    readonly property real naturalWidth: Math.min(textWidth, maxTextWidth)
    readonly property real naturalX1: align === "right" ? width - naturalWidth - offsetX
                                      : align === "center" ? (width - naturalWidth) / 2 : offsetX
    property real clipX1: NaN
    property real clipX2: NaN
    readonly property real renderX1: isNaN(clipX1) ? naturalX1 : clipX1
    readonly property real renderX2: isNaN(clipX2) ? naturalX1 + naturalWidth : clipX2
    readonly property real renderWidth: Math.max(0, renderX2 - renderX1)
    readonly property bool truncated: !wrap && renderWidth + 0.5 < textWidth

    // CScrollInfo: after 50 frames the text and its suffix loop leftwards at
    // scrollspeed, through the render rectangle (disabled text does not scroll)
    readonly property bool scrollActive: truncated && scrolling && colorState !== "disabled" && fontDef !== null
    readonly property string scrollSuffix: info && info.scrollSuffix !== undefined ? info.scrollSuffix : " | "
    readonly property real scrollSpeed: info && info.scrollSpeed ? info.scrollSpeed : 60
    readonly property real scrollTotal: textWidth + suffixMetrics.implicitWidth * aspect

    readonly property string colorSpec: {
        if (!info)
            return "";
        switch (colorState) {
        case "selected": return info.selectedColor || "";
        case "disabled": return info.disabledColor || "";
        case "focused": return info.focusedColor || info.textColor || "";
        case "invalid": return info.invalidColor || info.textColor || "";
        }
        return info.textColor || "";
    }
    readonly property string shadowSpec: info && info.shadowColor ? info.shadowColor
                                         : (fontDef && fontDef.shadow !== "00000000" ? fontDef.shadow : "")

    InfoLabel {
        id: colorLabel
        text: U.isInfo(kt.colorSpec) ? kt.colorSpec : ""
        containerId: kt.containerId
        itemIndex: kt.itemIndex; infoUpdate: kt.infoUpdate
    }
    InfoLabel {
        id: shadowLabel
        text: U.isInfo(kt.shadowSpec) ? kt.shadowSpec : ""
        containerId: kt.containerId
        itemIndex: kt.itemIndex; infoUpdate: kt.infoUpdate
    }

    function resolve(spec, infoValue) {
        var c = U.color(Kodi, U.isInfo(spec) ? infoValue : spec);
        return c;
    }

    readonly property color textColor: {
        var c = colorSpec !== "" ? resolve(colorSpec, colorLabel.value) : Qt.rgba(0, 0, 0, 0);
        if (U.isZero(c) && fontDef && fontDef.color !== "00000000")
            c = Kodi.color(fontDef.color);
        if (U.isZero(c))
            c = "white";
        return c;
    }
    readonly property color shadowColor: shadowSpec !== "" ? resolve(shadowSpec, shadowLabel.value)
                                                           : Qt.rgba(0, 0, 0, 0)

    // a control without a font draws no text
    Text {
        id: label
        visible: kt.fontDef !== null && !kt.scrollActive
        text: kt.layout ? kt.layout.text : kt.styled.text
        textFormat: !kt.layout && kt.styled.rich ? Text.StyledText : Text.PlainText
        color: kt.textColor
        style: U.isZero(kt.shadowColor) ? Text.Normal : Text.Raised
        styleColor: kt.shadowColor
        font.family: Kodi.fontFamily(kt.fontDef ? kt.fontDef.file : "")
        font.pixelSize: kt.size
        font.letterSpacing: kt.letterSpacing
        font.kerning: false   // GUIFontTTF does not kern
        font.bold: kt.fontStyle.indexOf("bold") >= 0
        font.italic: kt.fontStyle.indexOf("italic") >= 0
        font.weight: kt.fontStyle.indexOf("light") >= 0 && kt.fontStyle.indexOf("lighten") < 0
                     ? Font.Light : (kt.fontStyle.indexOf("bold") >= 0 ? Font.Bold : Font.Normal)
        lineHeightMode: Text.FixedHeight
        lineHeight: kt.lineHeight
        wrapMode: kt.wrap && !kt.layout ? Text.Wrap : Text.NoWrap
        maximumLineCount: kt.wrap && !kt.textBox && kt.height > 0 ? Math.max(1, Math.ceil(kt.height / kt.lineHeight)) : 100000
        elide: kt.truncated && !kt.scrolling ? Text.ElideRight : Text.ElideNone
        clip: kt.truncated && kt.scrolling
        horizontalAlignment: kt.align === "right" ? Text.AlignRight
                             : kt.align === "center" ? Text.AlignHCenter
                             : kt.align === "justify" ? Text.AlignJustify : Text.AlignLeft
        // the font's aspect scales glyphs horizontally
        transform: Scale { xScale: kt.aspect }
        // wrapped lines break at the label's full width (CGUILabel::SetText)
        width: (kt.wrap ? kt.width : kt.renderWidth) / kt.aspect
        // GUIFontTTF draws from whole pixels
        x: Math.round(!kt.wrap ? kt.renderX1 : kt.textBox ? 0
                      : kt.align === "right" ? -kt.offsetX : kt.align === "center" ? 0 : kt.offsetX)
        y: Math.round(kt.centerY && (!kt.textBox || kt.centerHeight <= kt.height) ? (kt.height - kt.centerHeight) / 2
                                                                                   : kt.offsetY)
           + kt.ascPx - baselineOffset - kt.scrollY
        rotation: kt.info && kt.info.angle ? kt.info.angle : 0
    }

    TextMetrics {
        id: plainMetrics
        font.family: label.font.family
        font.pixelSize: label.font.pixelSize
        font.bold: label.font.bold
        font.italic: label.font.italic
        font.weight: label.font.weight
        font.kerning: false
        text: kt.layout ? kt.layout.lines.join("") : ""
    }
    Text {
        id: suffixMetrics
        visible: false
        text: kt.scrollSuffix
        font: label.font
    }
    Item {
        visible: kt.scrollActive
        x: Math.round(kt.renderX1)
        y: label.y
        width: kt.renderWidth
        height: label.height
        clip: true
        Item {
            id: strip
            transform: Scale { xScale: kt.aspect }
            Repeater {
                model: kt.scrollActive && kt.scrollTotal > 0 ? Math.ceil(kt.renderWidth / kt.scrollTotal) + 1 : 0
                Text {
                    x: index * kt.scrollTotal / kt.aspect
                    text: label.text + kt.scrollSuffix
                    textFormat: label.textFormat
                    color: label.color
                    style: label.style
                    styleColor: label.styleColor
                    font: label.font
                }
            }
        }
        SequentialAnimation {
            running: kt.scrollActive && kt.scrollTotal > 0
            PauseAnimation { duration: 50 * 1000 / 60 }
            NumberAnimation {
                target: strip; property: "x"
                from: 0; to: -kt.scrollTotal
                duration: kt.scrollTotal / kt.scrollSpeed * 1000
                loops: Animation.Infinite
            }
        }
    }
}

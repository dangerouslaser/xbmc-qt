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
    readonly property real maxTextWidth: info && info.width ? info.width : width - 2 * offsetX

    readonly property var styled: U.markup(Kodi, text, fontStyle)
    readonly property real aspect: fontDef && fontDef.aspect > 0 ? fontDef.aspect : 1
    readonly property real textWidth: fontDef ? label.implicitWidth * aspect : 0
    readonly property real textHeight: (Math.max(label.lineCount, 1) - 1) * lineHeight + cellHeight
    readonly property bool overflows: maxTextWidth + 0.5 < textWidth && !wrap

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
        itemIndex: kt.itemIndex
    }
    InfoLabel {
        id: shadowLabel
        text: U.isInfo(kt.shadowSpec) ? kt.shadowSpec : ""
        containerId: kt.containerId
        itemIndex: kt.itemIndex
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
        visible: kt.fontDef !== null
        text: kt.styled.text
        textFormat: kt.styled.rich ? Text.StyledText : Text.PlainText
        color: kt.textColor
        style: U.isZero(kt.shadowColor) ? Text.Normal : Text.Raised
        styleColor: kt.shadowColor
        font.family: Kodi.fontFamily(kt.fontDef ? kt.fontDef.file : "")
        font.pixelSize: kt.size
        font.bold: kt.fontStyle.indexOf("bold") >= 0
        font.italic: kt.fontStyle.indexOf("italic") >= 0
        font.weight: kt.fontStyle.indexOf("light") >= 0 && kt.fontStyle.indexOf("lighten") < 0
                     ? Font.Light : (kt.fontStyle.indexOf("bold") >= 0 ? Font.Bold : Font.Normal)
        lineHeightMode: Text.FixedHeight
        lineHeight: kt.lineHeight
        wrapMode: kt.wrap ? Text.Wrap : Text.NoWrap
        maximumLineCount: kt.wrap && !kt.textBox && kt.height > 0 ? Math.max(1, Math.ceil(kt.height / kt.lineHeight)) : 100000
        elide: kt.overflows && !kt.scrolling ? Text.ElideRight : Text.ElideNone
        clip: kt.overflows && kt.scrolling
        horizontalAlignment: kt.align === "right" ? Text.AlignRight
                             : kt.align === "center" ? Text.AlignHCenter
                             : kt.align === "justify" ? Text.AlignJustify : Text.AlignLeft
        // the font's aspect scales glyphs horizontally
        transform: Scale { xScale: kt.aspect }
        width: Math.max(0, kt.maxTextWidth) / kt.aspect
        x: kt.align === "right" ? kt.width - kt.offsetX - kt.maxTextWidth
           : kt.align === "center" ? (kt.width - kt.maxTextWidth) / 2 : kt.offsetX
        y: (kt.centerY && (!kt.textBox || kt.textHeight <= kt.height) ? (kt.height - kt.textHeight) / 2
                                                                       : kt.offsetY)
           + kt.ascPx - baselineOffset - kt.scrollY
        rotation: kt.info && kt.info.angle ? kt.info.angle : 0
    }
}

import QtQuick

// The background, bar and nib of a slider, as CGUISliderControl places them:
// the nib scaled with the background's height and centred on the value, but
// kept inside the background.
Item {
    id: sb

    property Item ctl: null
    property real percent: 0
    property bool focused: false
    property bool enabled_: true
    property bool horizontal: true

    readonly property real scale: bg.sourceHeight > 0 ? height / bg.sourceHeight : 1
    readonly property real nibH: nib.sourceHeight > 0 ? nib.sourceHeight * scale : height
    readonly property real nibW: nib.sourceWidth > 0 ? Math.min(nib.sourceWidth * scale, nibH * 2) : nibH
    readonly property real nibX: Math.max(0, Math.min(width - nibW, percent / 100 * width - nibW / 2))

    KTexture {
        id: bg
        width: sb.width; height: sb.height
        spec: sb.ctl.textureBackground
        controlDiffuse: sb.ctl.colorDiffuse
        containerId: sb.ctl.containerId; itemIndex: sb.ctl.itemIndex
    }
    KTexture {
        width: sb.nibX + sb.nibW / 2; height: sb.height
        visible: sb.ctl.textureBar !== null
        spec: !sb.enabled_ && sb.ctl.textureBarDisabled ? sb.ctl.textureBarDisabled
              : sb.focused && sb.ctl.textureBarFocus ? sb.ctl.textureBarFocus : sb.ctl.textureBar
        controlDiffuse: sb.ctl.colorDiffuse
        containerId: sb.ctl.containerId; itemIndex: sb.ctl.itemIndex
    }
    KTexture {
        id: nib
        x: sb.nibX
        width: sb.nibW; height: sb.nibH
        spec: !sb.enabled_ && sb.ctl.textureNibDisabled ? sb.ctl.textureNibDisabled
              : sb.focused && sb.ctl.textureNibFocus ? sb.ctl.textureNibFocus : sb.ctl.textureNib
        controlDiffuse: sb.ctl.colorDiffuse
        containerId: sb.ctl.containerId; itemIndex: sb.ctl.itemIndex
    }
}

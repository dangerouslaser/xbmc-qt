import QtQuick
import Kodi
import "KUtil.js" as U

// One skin texture: {src, fallback, border, flipX, flipY, diffuse} as the
// converter reads it. The texture's own colordiffuse replaces the control's.
Texture {
    id: t

    property var spec: null
    property string controlDiffuse: ""
    property int containerId: 0
    property int itemIndex: -1
    property string overrideSource: ""  // a file guilib set on the control
    property bool failed: false

    readonly property string diffuseSpec: spec && spec.diffuse ? spec.diffuse : controlDiffuse
    readonly property string fallbackSrc: spec && spec.fallback ? spec.fallback : ""

    InfoLabel {
        id: src
        text: t.spec && t.spec.src ? t.spec.src : ""
        fallback: t.fallbackSrc
        containerId: t.containerId
        itemIndex: t.itemIndex
        image: true
        onValueChanged: t.failed = false
    }
    InfoLabel {
        id: dif
        text: U.isInfo(t.diffuseSpec) ? t.diffuseSpec : ""
        containerId: t.containerId
        itemIndex: t.itemIndex
    }

    source: overrideSource !== "" ? overrideSource : (failed ? fallbackSrc : src.value)
    diffuse: diffuseSpec === "" ? "white"
             : U.color(Kodi, U.isInfo(diffuseSpec) ? (dif.value === "" ? "FFFFFFFF" : dif.value)
                                                   : diffuseSpec)
    borderLeft: spec && spec.border ? spec.border[0] : 0
    borderTop: spec && spec.border ? spec.border[1] : 0
    borderRight: spec && spec.border ? spec.border[2] : 0
    borderBottom: spec && spec.border ? spec.border[3] : 0
    flipX: spec ? spec.flipX === true : false
    flipY: spec ? spec.flipY === true : false

    onStatusChanged: {
        if (status === Texture.Error && !failed && fallbackSrc !== "" && source !== fallbackSrc)
            failed = true;
    }
}

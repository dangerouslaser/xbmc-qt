import QtQuick
import Kodi

// Base of every converted control. A control with an id follows guilib's
// ControlState; one without evaluates its own conditions.
Item {
    id: ctl

    property int controlId: 0
    property string visibleExpr: ""
    property string enableExpr: ""
    property string focusExpr: ""     // groups without id: focused if a descendant is
    property var anims: []
    property string colorDiffuse: ""
    property string unknownType: ""
    property string kodiType: ""      // guilib's type of a control cloned at run time

    // inside item layouts: the item the control shows
    property int containerId: 0
    property int itemIndex: -1
    property bool layoutFocus: false

    property bool autoWidth: false
    property real minWidth: 0
    property real maxWidth: 0
    property bool autoHeight: false
    property real minHeight: 0
    property real maxHeight: 0

    // the control's position in the frame guilib animates it in
    property real kodiX: x
    property real kodiY: y
    property bool inGroupList: false
    property bool transformIsIdentity: true

    property QtObject state: null
    readonly property bool hasState: state !== null && state.exists
    property QtObject animator: null
    property Item window: null

    readonly property bool skinVisible: hasState ? state.visible : visBool.value
    readonly property bool focused: hasState ? state.focused
                                             : (focusExpr !== "" ? focusBool.value : layoutFocus)
    readonly property bool kodiEnabled: hasState ? state.enabled : enableBool.value
    readonly property bool drawn: animator ? animator.shown : skinVisible

    property bool excluded: false     // left out of its grouplist by guilib

    visible: drawn && !excluded
    opacity: animator ? animator.alpha : 1

    InfoBool {
        id: visBool
        expression: ctl.hasState ? "" : ctl.visibleExpr
        containerId: ctl.containerId
        itemIndex: ctl.itemIndex
    }
    InfoBool {
        id: enableBool
        expression: ctl.hasState ? "" : ctl.enableExpr
        containerId: ctl.containerId
        itemIndex: ctl.itemIndex
    }
    InfoBool {
        id: focusBool
        expression: ctl.hasState ? "" : ctl.focusExpr
    }

    Component { id: stateComponent; ControlState {} }
    Component { id: animatorComponent; KAnimator {} }

    function findWindow() {
        for (var p = parent; p; p = p.parent)
            if (p.isKodiWindow === true)
                return p;
        return null;
    }

    Component.onCompleted: {
        if (controlId !== 0)
            state = stateComponent.createObject(ctl, { controlId: controlId });
        window = findWindow();
        if (anims.length > 0) {
            var a = animatorComponent.createObject(ctl, {
                target: ctl, defs: anims, containerId: containerId, skinVisible: skinVisible,
                focused: focused, windowOpen: window ? window.open : false
            });
            a.itemIndex = Qt.binding(function () { return ctl.itemIndex; });
            a.kodiX = Qt.binding(function () { return ctl.kodiX; });
            a.kodiY = Qt.binding(function () { return ctl.kodiY; });
            a.skinVisible = Qt.binding(function () { return ctl.skinVisible; });
            a.focused = Qt.binding(function () { return ctl.focused; });
            a.windowOpen = Qt.binding(function () { return ctl.window ? ctl.window.open : false; });
            a.start();
            animator = a;
        }
    }
}

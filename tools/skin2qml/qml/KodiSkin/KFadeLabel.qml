import QtQuick
import Kodi

// <control type="fadelabel">: shows the first of its labels that is not empty.
// Cycling through the labels is not done.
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
        for (var i = 0; i < values.length; i++)
            if (values[i].value !== "")
                return values[i].value;
        return "";
    }

    Component { id: labelComponent; InfoLabel {} }

    KText {
        width: fl.width
        height: fl.height
        text: fl.shownText
        info: fl.labelInfo
        scrolling: fl.scroll !== "never"
        colorState: fl.kodiEnabled ? "text" : "disabled"
        containerId: fl.containerId
        itemIndex: fl.itemIndex
    }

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

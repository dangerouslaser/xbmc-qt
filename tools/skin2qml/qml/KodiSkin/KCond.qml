import QtQuick
import Kodi

// Content of an <include condition="...">: created only if the condition holds
// when the window is created, as guilib decides once when it loads the window.
Item {
    id: cond

    property string condition: ""
    default property Component content
    property Item item: null

    width: parent ? parent.width : 0
    height: parent ? parent.height : 0

    InfoBool { id: once; expression: cond.condition }

    Component.onCompleted: {
        if (once.value && content)
            item = content.createObject(cond);
        once.expression = "";
    }
}

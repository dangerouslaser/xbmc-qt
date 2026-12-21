import QtQuick
import Kodi

// The text viewer: a changelog, an add-on's text, a file. CGUIDialogTextViewer
// puts its heading in label 1 and the text in text box 5, in the box's mono
// font for a file or a log; this shows the text a paragraph at a time, so
// that a long one is laid out only where it is seen. Up and down scroll,
// page up and down turn a page, Enter closes (button 1000), and the keys it
// leaves (Back, the font toggle) are Kodi's.
FocusScope {
    id: dialog

    property bool open
    property bool busy
    // Hidden, not destroyed, when the window closes.
    property bool keepAlive: true
    // Its key handler answers moves ahead of Kodi's main loop.
    readonly property bool earlyKeys: true

    width: 1920
    height: 1080
    focus: true

    ControlState { id: heading; controlId: 1 }
    ControlState { id: textBox; controlId: 5 }
    // the skin's hidden button that closes
    ControlState { id: closeButton; controlId: 1000 }

    readonly property bool mono: textBox.selected
    // Kodi's formatting: bold and italics kept, the rest of its tags dropped
    function styled(text) {
        return text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
                   .replace(/\[(\/?)([BI])\]/gi, (m, slash, tag) => "<" + slash + tag.toLowerCase() + ">")
                   .replace(/\[\/?(LIGHT|UPPERCASE|LOWERCASE|CAPITALIZE|TABS)\]|\[COLOR [^\]]*\]|\[\/COLOR\]/gi, "")
    }
    function plain(text) {
        return text.replace(/\[\/?(B|I|LIGHT|UPPERCASE|LOWERCASE|CAPITALIZE|TABS)\]|\[COLOR [^\]]*\]|\[\/COLOR\]/gi, "")
    }
    readonly property var paragraphs: {
        const text = textBox.label.replace(/\[CR\]/gi, "\n").replace(/\r\n?/g, "\n")
        return (mono ? plain(text) : styled(text)).split("\n")
    }
    onParagraphsChanged: view.contentY = view.originY

    property real appear: 0

    onOpenChanged: {
        busy = true
        if (open) {
            view.contentY = view.originY
            leaving.stop()
            arrival.restart()
        } else {
            arrival.stop()
            leaving.restart()
        }
    }

    NumberAnimation {
        id: arrival
        target: dialog
        property: "appear"
        to: 1
        duration: Style.quick
        easing.type: Easing.OutCubic
        onFinished: dialog.busy = false
    }
    NumberAnimation {
        id: leaving
        target: dialog
        property: "appear"
        to: 0
        duration: 120
        easing.type: Easing.InCubic
        onFinished: dialog.busy = false
    }

    Rectangle {
        anchors.fill: parent
        color: "#99000000"
        opacity: dialog.appear
    }

    Rectangle {
        id: panel
        anchors.centerIn: parent
        width: 1600
        height: 900
        color: Style.dialog
        opacity: dialog.appear
        scale: 0.96 + 0.04 * dialog.appear

        Rectangle {
            id: header
            width: parent.width
            height: 84
            color: "#e6101418"

            Text {
                anchors.verticalCenter: parent.verticalCenter
                x: 36
                width: parent.width - 72 - pageText.width
                text: dialog.plain(heading.label)
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 34
                color: Style.text
            }
            Text {
                id: pageText
                anchors.verticalCenter: parent.verticalCenter
                anchors.right: parent.right
                anchors.rightMargin: 36
                visible: view.pages > 1
                text: Kodi.localize(31035) + " " + view.page + " / " + view.pages
                font.family: Style.font
                font.pixelSize: 24
                color: Style.dimText
            }
        }

        ListView {
            id: view

            readonly property real line: dialog.mono ? 32 : 38
            readonly property real end: originY + Math.max(0, contentHeight - height)
            readonly property int pages: Math.max(1, Math.ceil(contentHeight / height))
            readonly property int page: contentY >= end - 1 ? pages
                                        : Math.min(pages, Math.floor((contentY - originY + height / 2) / height) + 1)

            function scrollTo(y) {
                contentY = Math.max(originY, Math.min(end, y))
            }

            x: 48
            y: header.height + 28
            width: parent.width - 96 - 20
            height: parent.height - y - 28
            clip: true
            interactive: false
            cacheBuffer: height
            model: dialog.paragraphs
            Behavior on contentY {
                NumberAnimation { duration: Style.quick; easing.type: Easing.OutCubic }
            }

            delegate: Text {
                required property string modelData

                width: view.width
                // an empty paragraph keeps its line
                text: modelData === "" ? " " : modelData
                textFormat: dialog.mono ? Text.PlainText : Text.StyledText
                wrapMode: dialog.mono ? Text.WrapAnywhere : Text.WordWrap
                font.family: dialog.mono ? Style.monoFont : Style.font
                font.pixelSize: dialog.mono ? 24 : 28
                lineHeight: dialog.mono ? 1.0 : 1.12
                color: Style.text
            }
        }

        // where the page is in the text
        Rectangle {
            x: parent.width - 28
            y: view.y
            width: 6
            height: view.height
            visible: view.pages > 1
            color: "#1fffffff"

            Rectangle {
                width: parent.width
                height: Math.max(40, parent.height * view.height / Math.max(view.height, view.contentHeight))
                y: (parent.height - height) * (view.end > view.originY
                                                ? (view.contentY - view.originY) / (view.end - view.originY) : 0)
                color: Style.accent
            }
        }
    }

    Keys.onPressed: event => {
        if (!open) {
            event.accepted = event.key !== Qt.Key_Back
            return
        }
        switch (event.key) {
        case Qt.Key_Up:
        case Qt.Key_Down:
            view.scrollTo(view.contentY + (event.key === Qt.Key_Down ? 3 : -3) * view.line)
            event.accepted = true
            break
        case Qt.Key_PageUp:
        case Qt.Key_PageDown:
            view.scrollTo(view.contentY + (event.key === Qt.Key_PageDown ? 1 : -1) * (view.height - view.line))
            event.accepted = true
            break
        case Qt.Key_Home:
            view.scrollTo(view.originY)
            event.accepted = true
            break
        case Qt.Key_End:
            view.positionViewAtEnd()
            event.accepted = true
            break
        case Qt.Key_Return:
        case Qt.Key_Enter:
            closeButton.act("select")
            event.accepted = true
            break
        case Qt.Key_Left:
        case Qt.Key_Right:
            event.accepted = true
            break
        default:
            event.accepted = false
        }
    }
}

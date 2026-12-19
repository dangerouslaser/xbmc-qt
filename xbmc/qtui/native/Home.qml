import QtQuick
import Kodi
import "HomeData.js" as Data

// Home: the main menu on the left on frosted glass, the selected section's
// widgets to the right of it, over the focused item's fanart.
FocusScope {
    id: home

    property bool open
    property bool busy
    // Open and close transition, 0..1.
    property real reveal: 0

    // The section shown; follows the menu once it rests.
    property string sectionId
    // Sections kept loaded, most recently shown first.
    property var loaded: []

    readonly property Item section: {
        for (let i = 0; i < sections.count; ++i) {
            const loader = sections.itemAt(i)
            if (loader && loader.sectionId === sectionId)
                return loader.item
        }
        return null
    }

    width: 1920
    height: 1080

    onOpenChanged: {
        busy = true
        revealAnimation.stop()
        revealAnimation.to = open ? 1 : 0
        revealAnimation.duration = open ? 560 : 280
        revealAnimation.easing.type = open ? Easing.OutCubic : Easing.InCubic
        revealAnimation.start()
    }

    NumberAnimation {
        id: revealAnimation
        target: home
        property: "reveal"
        onFinished: home.busy = false
    }

    function show(id) {
        if (!id || id === sectionId)
            return
        sectionId = id
        loaded = [id].concat(loaded.filter(other => other !== id)).slice(0, 4)
    }

    function enterContent() {
        show(menu.currentId)
        if (section && section.focusable)
            content.forceActiveFocus()
    }

    Delay {
        id: follow
        // Lets the menu rest before switching section.
        interval: 180
        onTriggered: home.show(menu.currentId)
    }

    Backdrop {
        id: backdrop
        anchors.fill: parent
        fanart: home.section ? home.section.fanart : ""
        level: 0.5
        opacity: 0.35 + 0.65 * home.reveal
    }

    Item {
        id: topBar

        anchors.fill: parent
        opacity: home.reveal

        InfoLabel { id: time; text: "$INFO[System.Time]" }
        InfoLabel { id: date; text: "$INFO[System.Date]" }

        Text {
            id: clock
            anchors.right: parent.right
            anchors.rightMargin: 60
            y: 26
            text: time.value
            font.family: Style.thinFont
            font.pixelSize: 70
            color: Style.text
        }
        Text {
            anchors.right: clock.right
            anchors.top: clock.bottom
            anchors.topMargin: -6
            text: date.value
            font.family: Style.font
            font.pixelSize: 22
            color: Style.dimText
        }
    }

    FocusScope {
        id: content

        x: menu.x + menu.width + 64 + (1 - home.reveal) * 260
        y: 150
        width: home.width - x
        height: home.height - y
        opacity: home.reveal

        Repeater {
            id: sections
            model: Data.menu

            delegate: Loader {
                required property var modelData
                readonly property string sectionId: modelData.id
                readonly property bool current: home.sectionId === sectionId

                anchors.fill: parent
                active: home.loaded.indexOf(sectionId) >= 0
                // The first section is there with the window; others load
                // over a few frames.
                asynchronous: home.loaded.length > 1
                focus: current
                sourceComponent: Section {
                    focus: true
                    sectionId: modelData.id
                    current: home.sectionId === sectionId
                }
            }
        }

        Keys.onLeftPressed: menu.forceActiveFocus()
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Back) {
                menu.forceActiveFocus()
                event.accepted = true
            }
        }
    }

    MainMenu {
        id: menu

        backdrop: backdrop
        height: home.height
        x: -(1 - home.reveal) * 180
        opacity: home.reveal
        focus: true
        collapsed: !activeFocus
        onCurrentIdChanged: {
            if (home.sectionId)
                follow.restart()
            else
                home.show(currentId)
        }
        onEnterContent: home.enterContent()
    }

    // Back on Home goes nowhere.
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Back)
            event.accepted = true
    }
}

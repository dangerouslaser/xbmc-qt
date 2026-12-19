import QtQuick
import Kodi
import "HomeData.js" as Data

// A main menu entry's content: its widget rows, of those whose condition
// holds and that have items, or its empty state. Rows come and go with
// their content, animated. Lists are live only while the section is shown.
// The focused row stays at Style.rowsTop, under the hero; until focus first
// comes to the rows, the first row with media is focused, not categories.
FocusScope {
    id: section

    property string sectionId
    property bool current
    // Entrance, 0..1; the rows and their tiles follow it in a stagger.
    property real enter: 0

    readonly property var spec: Data.sections[sectionId] || ({ rows: [] })
    readonly property bool focusable: rowsView.count > 0 || (emptyState.visible && emptyState.focusable)
    // The focused item, for the hero; and where focus last moved to.
    readonly property var heroItem: rowsView.currentItem ? rowsView.currentItem.current : null
    property point heroDirection: Qt.point(1, 0)
    readonly property bool repeating: rowsView.currentItem !== null && rowsView.currentItem.repeating
    readonly property string fanart: heroItem && heroItem.art ? heroItem.art.fanart || heroItem.art.landscape || "" : ""
    // Focus has been in the rows.
    property bool visited: false

    // Whether every row's content is known.
    property bool settled: false

    opacity: current ? 1 : 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: Style.quick } }
    transform: Translate {
        x: section.current ? 0 : -40
        Behavior on x { NumberAnimation { duration: Style.quick } }
    }

    onCurrentChanged: if (current) entrance.restart()
    Component.onCompleted: if (current) entrance.restart()

    NumberAnimation {
        id: entrance
        target: section
        property: "enter"
        from: 0
        to: 1
        duration: 900
    }

    // Row indices of spec.rows that are shown.
    ListModel { id: rows }

    Instantiator {
        id: sources
        model: section.spec.rows

        delegate: QtObject {
            required property var modelData

            readonly property InfoBool condition: InfoBool { expression: modelData.when }
            readonly property DirectoryModel items: DirectoryModel {
                path: modelData.path
                target: modelData.target
                sortBy: modelData.sortBy
                sortOrder: modelData.sortOrder
                limit: modelData.limit
                browse: modelData.browse
                active: section.current && condition.value
            }
            readonly property bool shown: condition.value && items.count > 0
            readonly property bool settled: !condition.value || items.status === DirectoryModel.Ready
                                            || items.status === DirectoryModel.Error

            onShownChanged: Qt.callLater(section.sync)
            onSettledChanged: Qt.callLater(section.sync)
        }
        onObjectAdded: Qt.callLater(section.sync)
    }

    function sync() {
        let row = 0, settled = true
        for (let i = 0; i < spec.rows.length; ++i) {
            const source = sources.objectAt(i)
            settled = settled && source !== null && source.settled
            if (!source || !source.shown) {
                if (row < rows.count && rows.get(row).source === i)
                    rows.remove(row)
                continue
            }
            if (row >= rows.count || rows.get(row).source !== i)
                rows.insert(row, { source: i })
            ++row
        }
        section.settled = settled
        if (!visited) {
            for (let i = 0; i < rows.count; ++i) {
                if (spec.rows[rows.get(i).source].kind !== "category") {
                    rowsView.currentIndex = i
                    break
                }
            }
        }
    }

    ListView {
        id: rowsView

        property int previousIndex: 0

        y: Style.rowsTop - section.y
        width: parent.width
        height: parent.height - y
        model: rows
        focus: true
        interactive: false
        keyNavigationEnabled: true
        cacheBuffer: 1200
        highlightRangeMode: ListView.NoHighlightRange
        // Glide scrolls; the view's own highlight animations are not used.
        highlightFollowsCurrentItem: false

        onActiveFocusChanged: if (activeFocus) section.visited = true
        onCurrentIndexChanged: {
            if (currentIndex !== previousIndex)
                section.heroDirection = Qt.point(0, currentIndex > previousIndex ? 1 : -1)
            previousIndex = currentIndex
        }

        delegate: WidgetRow {
            id: widget

            required property int source
            required property int index

            width: rowsView.width
            height: implicitHeight
            spec: section.spec.rows[source]
            items: sources.objectAt(source).items
            enter: Math.max(0, Math.min(1, section.enter * 1.6 - Math.max(0, index - rowsView.currentIndex) * 0.22))
            // Rows scrolled above the focused one make way for the hero. The
            // view's transitions animate appear, which is not bound.
            property real appear: 1
            property real shown: index < rowsView.currentIndex ? 0 : 1
            Behavior on shown { NumberAnimation { duration: Style.move } }
            opacity: appear * shown

            onStepped: step => section.heroDirection = Qt.point(step > 0 ? 1 : -1, 0)
        }

        add: Transition {
            NumberAnimation { property: "appear"; from: 0; to: 1; duration: Style.slow }
            NumberAnimation { property: "x"; from: 80; to: 0; duration: Style.slow; easing.type: Easing.OutCubic }
        }
        remove: Transition {
            NumberAnimation { property: "appear"; to: 0; duration: Style.quick }
        }
        displaced: Transition {
            NumberAnimation { property: "y"; duration: Style.slow; easing.type: Easing.OutCubic }
            NumberAnimation { property: "appear"; to: 1; duration: Style.quick }
            NumberAnimation { property: "x"; to: 0; duration: Style.quick }
        }
    }

    // The focused row stays where the first one is.
    Glide {
        view: rowsView
        after: rowsView.height
    }

    EmptyState {
        id: emptyState

        readonly property bool always: section.spec.rows.length === 0
        readonly property InfoBool condition: InfoBool {
            expression: section.spec.empty && section.spec.empty.when ? section.spec.empty.when : "false"
        }

        y: 260
        width: parent.width
        height: parent.height - y
        spec: section.spec.empty || null
        focus: visible
        visible: spec !== null && rowsView.count === 0
                 && (always || condition.value || section.settled)
        enter: section.enter
    }
}

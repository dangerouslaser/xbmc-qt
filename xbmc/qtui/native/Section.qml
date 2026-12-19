import QtQuick
import Kodi
import "HomeData.js" as Data

// A main menu entry's content: its widget rows, of those whose condition
// holds and that have items, or its empty state. Rows come and go with
// their content, animated. Lists are live only while the section is shown.
FocusScope {
    id: section

    property string sectionId
    property bool current
    // Entrance, 0..1; the rows and their tiles follow it in a stagger.
    property real enter: 0

    readonly property var spec: Data.sections[sectionId] || ({ rows: [] })
    readonly property bool focusable: rowsView.count > 0 || (emptyState.visible && emptyState.focusable)
    // The focused item's fanart; without one, that of the first row whose
    // focused item has one.
    readonly property string fanart: {
        const row = rowsView.currentItem
        const tile = row ? row.list.currentItem : null
        if (tile && tile.art && tile.art.fanart)
            return tile.art.fanart
        for (let i = 0; i < rows.count; ++i) {
            const view = rowsView.itemAtIndex(i)
            const items = sources.objectAt(rows.get(i).source).items
            const item = items.get(view ? view.list.currentIndex : 0)
            if (item.art && item.art.fanart)
                return item.art.fanart
        }
        return ""
    }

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
    }

    ListView {
        id: rowsView

        anchors.fill: parent
        model: rows
        focus: true
        interactive: false
        keyNavigationEnabled: true
        cacheBuffer: 1200
        highlightRangeMode: ListView.NoHighlightRange
        // Glide scrolls; the view's own highlight animations are not used.
        highlightFollowsCurrentItem: false

        delegate: WidgetRow {
            id: widget

            required property int source
            required property int index

            width: rowsView.width
            height: implicitHeight
            spec: section.spec.rows[source]
            items: sources.objectAt(source).items
            enter: Math.max(0, Math.min(1, section.enter * 1.6 - Math.max(0, index - rowsView.currentIndex) * 0.22))
            // Rows scrolled above the focused one make way for the top bar.
            opacity: index < rowsView.currentIndex ? 0 : 1
            Behavior on opacity { NumberAnimation { duration: Style.move } }
        }

        add: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Style.slow }
            NumberAnimation { property: "x"; from: 80; to: 0; duration: Style.slow; easing.type: Easing.OutCubic }
        }
        remove: Transition {
            NumberAnimation { property: "opacity"; to: 0; duration: Style.quick }
        }
        displaced: Transition {
            NumberAnimation { property: "y"; duration: Style.slow; easing.type: Easing.OutCubic }
            NumberAnimation { property: "opacity"; to: 1; duration: Style.quick }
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

        anchors.fill: parent
        spec: section.spec.empty || null
        focus: visible
        visible: spec !== null && rowsView.count === 0
                 && (always || condition.value || section.settled)
        enter: section.enter
    }
}

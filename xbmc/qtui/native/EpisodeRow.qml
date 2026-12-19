import QtQuick
import Kodi

// An episode as a row of a season's list: its still, with its resume point
// and a check once watched; its number and title, running time, first
// aired, rating and the start of its plot. The episode to watch next is
// marked.
Item {
    id: row

    required property int index
    required property string label
    required property string title
    required property string tvShowTitle
    required property var art
    required property int season
    required property int episode
    required property int duration
    required property real rating
    required property int playCount
    required property real resumePercent

    // The item with its details (MediaWindow.itemAt): plot, first aired.
    property var item: null
    property bool lit: false
    property bool nextUp: false
    // Episodes of more than one season, or of more than one show.
    property bool seasonShown: false
    property bool showShown: false

    readonly property string image: art.thumb || art.landscape || art.fanart || ""
    readonly property alias still: still
    // As PosterTile's.
    property bool admitted: true
    property var admittedFor
    function admits() {
        return admitted && (admittedFor === undefined || admittedFor === image)
    }
    readonly property bool watched: playCount > 0 && resumePercent <= 0
    readonly property real minutes: Math.round(duration / 60)

    component Dot: Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        width: 5
        height: 5
        radius: 2.5
        color: row.lit ? "#e6ffffff" : Style.dimText
    }

    Rectangle {
        anchors.fill: parent
        color: row.lit ? Style.accent : "#cc101a1e"
    }

    Artwork {
        id: still

        width: Math.round(parent.height * 16 / 9)
        height: parent.height
        radius: 0
        source: row.admits() ? row.image : ""
        fallbackIcon: row.admits() ? Style.typeIcon("episode") : ""
        progress: row.resumePercent > 0 ? row.resumePercent / 100 : -1

        Rectangle {
            anchors.right: parent.right
            width: 38
            height: 38
            visible: row.watched
            color: "#c0101418"

            Image {
                anchors.centerIn: parent
                width: 26
                height: 26
                sourceSize: Qt.size(26, 26)
                source: parent.visible ? Kodi.image("OverlayWatched.png") : ""
            }
        }
    }

    Column {
        x: still.width + 30
        y: 16
        width: row.width - x - 30
        spacing: 4

        Item {
            width: parent.width
            height: 42

            Text {
                id: number
                anchors.baseline: name.baseline
                text: row.episode < 0 ? ""
                      : (row.seasonShown && row.season >= 0 ? "S" + row.season + " E" : "") + row.episode
                font.family: Style.boldFont
                font.bold: true
                font.pixelSize: 30
                color: row.lit ? Style.text : Style.accent
            }
            Text {
                id: name
                x: number.text ? number.contentWidth + 18 : 0
                width: parent.width - x - (next.visible ? next.width + 20 : 0)
                height: parent.height
                verticalAlignment: Text.AlignVCenter
                text: (row.showShown && row.tvShowTitle ? row.tvShowTitle + "  ·  " : "") + (row.title || row.label)
                elide: Text.ElideRight
                font.family: Style.font
                font.pixelSize: 30
                color: Style.text
            }
            Rectangle {
                id: next
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: nextText.implicitWidth + 20
                height: 30
                visible: row.nextUp
                color: row.lit ? Style.text : Style.accent

                Text {
                    id: nextText
                    anchors.centerIn: parent
                    text: "NEXT UP"
                    font.family: Style.boldFont
                    font.bold: true
                    font.pixelSize: 17
                    font.letterSpacing: 1.5
                    color: row.lit ? Style.accent : Style.text
                }
            }
        }

        Row {
            height: 32
            spacing: 14

            readonly property color tone: row.lit ? "#e6ffffff" : Style.dimText
            readonly property string remaining: {
                if (row.resumePercent <= 0)
                    return ""
                const left = Math.round(row.minutes * (1 - row.resumePercent / 100))
                return left > 0 ? left + " min left" : ""
            }

            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: text !== ""
                text: parent.remaining || (row.minutes > 0 ? row.minutes + " min" : "")
                font.family: Style.font
                font.pixelSize: 23
                color: parent.remaining ? (row.lit ? Style.text : Style.accent) : parent.tone
            }
            Dot { visible: aired.visible }
            Text {
                id: aired
                anchors.verticalCenter: parent.verticalCenter
                visible: text !== ""
                text: row.item && row.item.premiered ? row.item.premiered : ""
                font.family: Style.font
                font.pixelSize: 23
                color: parent.tone
            }
            Dot { visible: rated.visible }
            Row {
                id: rated
                anchors.verticalCenter: parent.verticalCenter
                visible: row.rating > 0
                spacing: 6
                Star {
                    anchors.verticalCenter: parent.verticalCenter
                    size: 20
                    color: row.lit ? Style.text : Style.accent
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.rating.toFixed(1)
                    font.family: Style.font
                    font.pixelSize: 23
                    color: parent.parent.tone
                }
            }
        }

        Text {
            width: parent.width
            text: row.item ? row.item.plot : ""
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            elide: Text.ElideRight
            lineHeight: 1.1
            font.family: Style.font
            font.pixelSize: 23
            color: row.lit ? "#f0ffffff" : "#d0f0f0f0"
        }
    }
}

pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: shelf
    required property var frame
    required property var rows
    property string heading
    property string title
    property string metadata
    property real progress: -1
    readonly property alias list: films
    readonly property int columns: frame.wide ? 5 : 4
    readonly property real u: frame.unit
    x: frame.inset; y: frame.bodyTop
    width: frame.span; height: frame.space
    RetroText {
        width: parent.width*.75; height: shelf.u*5; text: shelf.heading
        color: root.accentColor; font.pixelSize: Math.round(shelf.u*3.75)
    }
    RetroText {
        anchors.right: parent.right; height: shelf.u*5
        text: (films.currentIndex+1) + " / " + films.count
        font.pixelSize: Math.round(shelf.u*3.65)
    }
    ListView {
        id: films
        objectName: "movieShelf"
        y: shelf.u*7; width: parent.width; height: shelf.height - shelf.u*26
        orientation: ListView.Horizontal
        spacing: shelf.u*1.5
        model: shelf.visible ? shelf.rows : []
        clip: true
        cacheBuffer: 0
        delegate: Rectangle {
            id: sleeve
            required property var modelData
            required property int index
            readonly property bool selected: films.currentIndex === index
            readonly property string name: modelData.title || modelData.name || ""
            height: films.height
            width: (films.width - (shelf.columns - 1) * films.spacing) / shelf.columns
            color: selected ? root.accentColor : Qt.tint(root.surfaceColor,"#529595a5")
            Rectangle {
                anchors.fill: parent; anchors.margins: Math.max(1,shelf.u*.72)
                color: "#212126"
                clip: true
                Column {
                    id: labelStrip
                    visible: poster.status !== Image.Ready
                    width: parent.width; y: shelf.u*2.5; spacing: shelf.u*1.3
                    Rectangle {
                        width: parent.width; height: shelf.u*6
                        color: "#efdfbe"
                        RetroText {
                            anchors.centerIn: parent; color: "#211d22"
                            text: "VHS   " + String(sleeve.index+1).padStart(3,"0")
                            font.pixelSize: Math.round(shelf.u*3.2)
                        }
                    }
                    Repeater {
                        model: ["#db6438","#e0a242","#709e9e"]
                        Rectangle {
                            required property string modelData
                            width: labelStrip.width; height: shelf.u*1.05; color: modelData
                        }
                    }
                    RetroText {
                        width: parent.width-shelf.u*3
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: sleeve.name; color: "#fff1d7"; wrapMode: Text.Wrap
                        maximumLineCount: 4; font.pixelSize: Math.round(shelf.u*3.9)
                    }
                }
                Image {
                    id: poster
                    objectName: "moviePoster"
                    anchors.fill: parent; fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    sourceSize: Qt.size(Math.ceil(width),Math.ceil(height))
                    source: settle.running ? "" : sleeve.modelData.pixelPoster || sleeve.modelData.poster || sleeve.modelData.seriesPoster || ""
                    smooth: !sleeve.modelData.pixelPoster
                    Timer { id: settle; interval: 140; running: true }
                }
            }
        }
    }
    Column {
        y: films.y+films.height+shelf.u*1.8
        width: parent.width; spacing: shelf.u*1
        RetroText {
            width: parent.width; text: shelf.title
            font.pixelSize: Math.round(shelf.u*5.18)
            fontSizeMode: Text.Fit; minimumPixelSize: Math.round(shelf.u*3.8)
        }
        RetroText {
            width: parent.width; text: shelf.metadata; color: root.secondaryColor
            font.pixelSize: Math.round(shelf.u*3.6)
        }
        Rectangle {
            visible: shelf.progress > 0
            width: parent.width; height: shelf.u*.95
            color: root.tertiaryColor
            Rectangle { height: parent.height; width: parent.width*Math.min(1,shelf.progress); color: root.accentColor }
        }
    }
}

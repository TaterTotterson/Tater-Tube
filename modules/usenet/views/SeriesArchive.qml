pragma ComponentBehavior: Bound
import QtQuick
import Components

Item {
    id: archive
    required property var frame
    required property var rows
    readonly property alias list: tapes
    readonly property real u: frame.unit
    x: frame.inset; y: frame.bodyTop
    width: frame.span; height: frame.space

    Rectangle {
        width: parent.width; height: archive.u*10
        color: Qt.tint(root.surfaceColor, "#279995aa")
        border.color: root.accentColor; border.width: Math.max(1,archive.u*.32)
        PixelIcon {
            x: archive.u*2; anchors.verticalCenter: parent.verticalCenter
            width: archive.u*7; symbol: "tape"; ink: root.accentColor
        }
        RetroText {
            x: archive.u*11; anchors.verticalCenter: parent.verticalCenter
            text: "Series archive"; font.pixelSize: Math.round(archive.u*4.7)
        }
        RetroText {
            anchors.right: parent.right; anchors.rightMargin: archive.u*2
            anchors.verticalCenter: parent.verticalCenter
            text: tapes.count + (tapes.count === 1 ? " tape" : " tapes")
            font.pixelSize: Math.round(archive.u*3.6); color: root.accentColor
        }
    }
    RetroText {
        y: archive.u*10; height: archive.u*6.5; x: archive.u*1.85
        text: "Tape"; font.pixelSize: Math.round(archive.u*3.18); color: root.secondaryColor
    }
    RetroText {
        y: archive.u*10; height: archive.u*6.5; x: archive.u*19
        text: "Program title"; font.pixelSize: Math.round(archive.u*3.18); color: root.secondaryColor
    }
    RetroText {
        y: archive.u*10; height: archive.u*6.5
        anchors.right: parent.right; anchors.rightMargin: archive.u*1.7
        text: "Mode"; font.pixelSize: Math.round(archive.u*3.18); color: root.secondaryColor
    }
    ListView {
        id: tapes
        objectName: "seriesArchive"
        y: archive.u*16.5; width: parent.width; height: parent.height-y
        clip: true
        model: archive.visible ? archive.rows : []
        delegate: RetroRow {
            required property var modelData
            required property int index
            unit: archive.u; height: tapes.height/7
            number: "T-" + String(index+1).padStart(3,"0")
            label: modelData.title || "Series"
            selected: tapes.currentIndex === index
            band: index%2 === 0
            arrow: true
            detail: selected ? "Open" : modelData.viewOffset || modelData.viewOffsetSeconds ? "Resume" : "Series"
        }
    }
}

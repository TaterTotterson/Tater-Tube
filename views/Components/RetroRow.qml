import QtQuick

Item {
    id: cell
    property bool selected
    property string label
    property string detail
    property string symbol
    property string number
    property real numberWidth: number.length > 3 ? 19 : 11
    property bool arrow: false
    property bool band: false
    property real unit: root.sh / 100
    property real size: 4.4
    property real progress: -1
    readonly property color ink: selected ? root.surfaceColor : root.primaryColor
    readonly property color muted: selected ? ink : root.secondaryColor
    width: ListView.view ? ListView.view.width : 0
    height: unit*8
    Rectangle {
        anchors.fill: parent; anchors.bottomMargin: Math.max(1, cell.unit*.23)
        color: cell.selected ? root.accentColor : cell.band ? Qt.tint(root.surfaceColor, "#1d9b9ba0") : "transparent"
    }
    PixelIcon {
        id: glyph
        visible: !!cell.symbol; symbol: cell.symbol; ink: cell.muted
        x: cell.unit * 1.75; width: cell.unit * 5
        anchors.verticalCenter: parent.verticalCenter
    }
    RetroText {
        visible: !!cell.number
        width: cell.unit*(cell.numberWidth-3)
        fontSizeMode: Text.Fit; minimumPixelSize: Math.round(cell.unit*2.5)
        x: cell.unit*1.85
        anchors.verticalCenter: parent.verticalCenter
        text: cell.number; color: cell.muted
        font.pixelSize: Math.round(cell.unit*3.72)
    }
    Item {
        id: clipper
        x: cell.unit*(cell.symbol ? 8.85 : cell.number ? cell.numberWidth : 1.85)
        width: Math.max(0,trail.x - x - cell.unit*1.6)
        height: parent.height
        clip: true
        RetroText {
            id: name
            anchors.verticalCenter: parent.verticalCenter
            width: cell.selected && root.menuAnimationsActive !== false ? undefined : clipper.width
            color: cell.ink
            text: cell.label; font.pixelSize: Math.round(cell.unit*cell.size)
            font.letterSpacing: -cell.unit*.1
        }
        SequentialAnimation {
            running: cell.visible && cell.selected && name.width > clipper.width && root.menuAnimationsActive !== false
            loops: Animation.Infinite
            onRunningChanged: if (!running) name.x = 0
            PauseAnimation { duration: 1300 }
            NumberAnimation {
                target: name; property: "x"; to: clipper.width - name.width
                duration: Math.max(100, Math.abs(to) * 90 / Math.max(1,cell.unit))
            }
            PauseAnimation { duration: 1600 }
            PropertyAction { target: name; property: "x"; value: 0 }
        }
    }
    Row {
        id: trail
        anchors.right: parent.right; anchors.rightMargin: cell.unit*1.7
        anchors.verticalCenter: parent.verticalCenter
        spacing: cell.unit*1.4
        Rectangle {
            visible: cell.progress >= 0
            anchors.verticalCenter: parent.verticalCenter
            width: cell.unit * 12; height: cell.unit
            color: Qt.rgba(cell.ink.r, cell.ink.g, cell.ink.b, .23)
            Rectangle {
                height: parent.height; width: parent.width * Math.max(0,Math.min(1,cell.progress))
                color: cell.selected ? cell.ink : root.accentColor
            }
        }
        RetroText {
            objectName: "rowDetail"
            anchors.verticalCenter: parent.verticalCenter
            visible: !!text; text: cell.detail
            width: Math.min(implicitWidth,cell.width*.44)
            elide: Text.ElideMiddle; color: cell.muted; font.pixelSize: Math.round(cell.unit*3.63)
        }
        PixelIcon {
            anchors.verticalCenter: parent.verticalCenter
            visible: cell.selected && cell.arrow
            width: cell.unit*3.5; symbol: "play"; ink: cell.ink
        }
    }
}

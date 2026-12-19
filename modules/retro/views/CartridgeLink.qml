import QtQuick

GameLinkFrame {
    id: panel
    objectName: "cartridgeLink"
    required property string statusText
    cartridge: true

    Text {
        id: label
        objectName: "linkStatus"
        anchors.horizontalCenter: parent.horizontalCenter
        y: panel.u * 40
        height: panel.u * 7.5
        width: parent.width - panel.u * 23
        text: panel.statusText
        textFormat: Text.PlainText
        font.family: panel.fontFamily
        font.capitalization: Font.AllUppercase
        font.pixelSize: Math.round(panel.u * 5.72)
        font.letterSpacing: -panel.u * .2
        fontSizeMode: Text.Fit
        minimumPixelSize: Math.round(panel.u * 3.45)
        maximumLineCount: 1
        elide: Text.ElideRight
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        color: panel.primaryColor
    }
    Text {
        x: Math.round((panel.width + label.contentWidth) / 2 + panel.u * .6)
        anchors.baseline: label.baseline
        text: ".".repeat(1 + Math.floor(panel.frame / 4) % 3)
        font.family: label.font.family
        font.pixelSize: label.fontInfo.pixelSize
        font.letterSpacing: -panel.u * .35
        color: panel.accentColor
    }

    // The server returns one catalog, with no intermediate progress values.
    Item {
        id: sweep
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: panel.u * 4.95
        width: parent.width - panel.u * 8
        height: Math.round(panel.u * 4.5)
        readonly property int segments: 30
        readonly property int step: (panel.frame + 7) % (2 * (segments - 1))
        readonly property int center: Math.abs(step - (segments - 1))
        Repeater {
            model: sweep.segments
            Rectangle {
                required property int index
                readonly property int distance: Math.abs(index - sweep.center)
                x: Math.round(index * sweep.width / sweep.segments)
                width: Math.round((index + 1) * sweep.width / sweep.segments) - x
                       - Math.max(1, Math.round(panel.u * .4))
                height: sweep.height
                color: distance <= 4 ? panel.accentColor : panel.secondaryColor
                opacity: distance > 4 ? .25 : distance === 4 ? .35 : distance === 3 ? .68 : 1
            }
        }
    }
}

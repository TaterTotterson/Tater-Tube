import QtQuick

Rectangle {
    id: panel
    required property var frame
    property bool active: true
    readonly property real listWidth: frame.span - (visible ? width + frame.gap : 0)
    visible: active && (frame.home || artwork.ready)
    property string section: "tube"
    property string heading
    property string title
    property string summary
    property url picture
    property bool delayed: false
    property bool fit: true
    property real fraction: .48
    property real progress: -1
    property real summaryLines: 3
    readonly property real u: frame.unit
    x: frame.inset + frame.span - width
    y: frame.bodyTop; width: frame.span*fraction; height: frame.space
    color: root.currentTheme === "Off Air" ? "#222127" : Qt.tint(root.surfaceColor,"#1f98939d")
    SectionArt {
        id: artwork
        active: panel.active && panel.frame.visible
        decorative: panel.frame.home
        anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right
        height: Math.max(1,panel.height-copy.height-5*panel.u)
        section: panel.section; picture: panel.picture
        delayed: panel.delayed; fit: panel.fit
    }
    Column {
        id: copy
        anchors.left: parent.left; anchors.leftMargin: panel.u*2.5
        anchors.bottom: parent.bottom; anchors.bottomMargin: panel.u*2.5
        spacing: panel.u*1.28
        width: parent.width - panel.u*5
        Row {
            width: parent.width; spacing: panel.u
            visible: panel.heading.length > 0
            PixelIcon { width: panel.u*4; symbol: panel.section; ink: root.accentColor }
            RetroText {
                text: panel.heading
                width: parent.width-panel.u*5
                color: root.accentColor
                font.pixelSize: Math.round(panel.u*3.68)
                fontSizeMode: Text.Fit; minimumPixelSize: Math.round(panel.u*3.05)
            }
        }
        RetroText {
            width: parent.width; visible: !!text; text: panel.title
            wrapMode: Text.Wrap; maximumLineCount: 2
            font.pixelSize: Math.round(panel.u*4.6)
        }
        RetroText {
            width: parent.width; visible: !!text; text: panel.summary
            font.capitalization: Font.MixedCase
            wrapMode: Text.Wrap; maximumLineCount: panel.summaryLines
            font.pixelSize: Math.round(panel.u*(panel.title ? 3.32 : 3.68))
            color: panel.title ? root.secondaryColor : root.primaryColor
        }
        Rectangle {
            visible: panel.progress>0
            width: parent.width; height: panel.u*.78
            color: root.tertiaryColor
            Rectangle { height: parent.height; width: parent.width*Math.max(0,Math.min(1,panel.progress)); color: root.accentColor }
        }
    }
}

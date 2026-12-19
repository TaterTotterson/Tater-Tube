import QtQuick

Item {
    id: banner
    required property var frame
    property string section: "tube"
    property string heading
    property string title
    property string summary
    property string action
    property bool selected
    property string column
    property string status
    property url picture
    property bool fit: false
    readonly property real u: frame.unit
    x: frame.inset; y: frame.bodyTop
    width: frame.span; height: frame.space - frame.row*5

    Rectangle {
        width: parent.width; height: parent.height-banner.u*6.9
        color: Qt.tint(root.surfaceColor, "#289892ad")
        SectionArt {
            id: art
            anchors.right: parent.right
            height: parent.height; width: parent.width*.4
            picture: banner.picture
            fit: banner.fit; delayed: true
        }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            x: banner.u*2.5; width: parent.width - (art.ready ? art.width : 0) - 2*x
            spacing: banner.u*.78
            RetroText {
                width: parent.width
                text: banner.heading; color: root.accentColor
                font.pixelSize: Math.round(banner.u*3.4)
            }
            RetroText {
                width: parent.width; text: banner.title; font.pixelSize: Math.round(banner.u*5)
                fontSizeMode: Text.Fit; minimumPixelSize: Math.round(banner.u*3.8)
            }
            RetroText {
                width: parent.width; text: banner.summary
                color: root.secondaryColor; font.pixelSize: Math.round(banner.u*3.2)
            }
            Rectangle {
                visible: !!banner.action
                color: banner.selected ? root.accentColor : root.surfaceColor
                height: banner.u*6; width: Math.min(parent.width,button.implicitWidth+banner.u*9)
                PixelIcon {
                    width: banner.u*3.6; symbol: "play"; ink: button.color
                    x: banner.u*1.5; anchors.verticalCenter: parent.verticalCenter
                }
                RetroText {
                    id: button
                    anchors.verticalCenter: parent.verticalCenter
                    x: banner.u*6; width: parent.width-x-banner.u*1.5
                    font.pixelSize: Math.round(banner.u*3.5)
                    text: banner.action; color: banner.selected ? root.surfaceColor : root.primaryColor
                }
            }
        }
    }
    RetroText {
        anchors.bottom: parent.bottom; x: banner.u*1.85; height: banner.u*6.9
        text: banner.column; color: root.secondaryColor; font.pixelSize: Math.round(banner.u*3.35)
    }
    RetroText {
        anchors.bottom: parent.bottom; anchors.right: parent.right; anchors.rightMargin: banner.u*1.7
        height: banner.u*6.9; text: banner.status; color: root.secondaryColor; font.pixelSize: Math.round(banner.u*3.35)
    }
}

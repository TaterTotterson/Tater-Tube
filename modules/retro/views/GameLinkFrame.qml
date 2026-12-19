import QtQuick

// The two Game Center overlays share the same pixel grid and moving link.
Rectangle {
    id: panel
    property bool cartridge: false
    property bool moving: true
    property color primaryColor: "#fbfaf5"
    property color secondaryColor: "#c8c7d0"
    property color accentColor: "#ff6500"
    property color surfaceColor: "#101016"
    property string fontFamily: "sans-serif"
    property int frame: 0

    readonly property real u: Math.min(height / 63, width / 108.5)
    color: Qt.tint(surfaceColor, "#0f9797ae")
    border.width: Math.max(1, Math.round(.5 * u))
    border.color: accentColor
    Rectangle {
        anchors.fill: parent
        anchors.margins: -panel.u * .95
        z: -1
        color: panel.surfaceColor
    }

    Rectangle {
        width: parent.width; height: Math.round(panel.u * 8.4)
        color: panel.accentColor
        DialUpArt {
            id: icon
            sprite: panel.cartridge ? "cartridgeIcon" : "phone"; accent: panel.surfaceColor
            height: Math.round(panel.u * 5.2)
            x: panel.u * 2.6
            anchors.verticalCenter: parent.verticalCenter
        }
        Text {
            font.family: panel.fontFamily
            font.capitalization: Font.AllUppercase
            text: panel.cartridge ? "Tater Game Link" : "Tater Dial-Up"
            anchors.left: icon.right; anchors.leftMargin: panel.u * 2.1
            anchors.verticalCenter: parent.verticalCenter
            font.pixelSize: Math.round(panel.u * 4.05)
            color: panel.surfaceColor
        }
        Row {
            anchors.right: parent.right; anchors.rightMargin: panel.u * 3.3
            anchors.verticalCenter: parent.verticalCenter
            spacing: panel.u
            Repeater {
                model: 9
                Rectangle {
                    width: Math.round(panel.u * 1.1); height: Math.round(panel.u * 3.65)
                    rotation: 25; color: panel.surfaceColor
                }
            }
        }
    }

    Item {
        anchors.horizontalCenter: parent.horizontalCenter
        y: panel.u * (panel.cartridge ? 13 : 12)
        height: Math.round(panel.u * (panel.cartridge ? 24 : 20.4))
        width: panel.u * (panel.cartridge ? 99 : 92)
        DialUpArt {
            id: pc
            sprite: "computer"; accent: panel.accentColor
            anchors.verticalCenter: parent.verticalCenter
            height: panel.cartridge ? Math.round(panel.u * 23) : parent.height
        }
        DialUpArt {
            id: device
            sprite: panel.cartridge ? "console" : "handheld"; accent: panel.accentColor
            anchors.right: parent.right
            height: parent.height
        }
        Item {
            id: wire
            anchors.left: pc.right; anchors.right: device.left
            anchors.margins: panel.u * 2.1
            height: parent.height
            Repeater {
                model: 12
                Rectangle {
                    required property int index
                    x: Math.round(index * (wire.width - panel.u*3) / 12)
                    width: Math.round(panel.u * 1.15); height: Math.max(1, Math.round(panel.u * .78))
                    anchors.verticalCenter: parent.verticalCenter
                    color: panel.accentColor
                }
            }
            DialUpArt {
                sprite: "arrow"; accent: panel.accentColor
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                height: panel.u * 4.7
            }
            Rectangle {
                objectName: panel.cartridge ? "linkCartridge" : "transferDisk"
                readonly property real position: panel.moving ? panel.frame % 16 / 15 : .5
                x: Math.round((parent.width - width - panel.u * 3) * position)
                anchors.verticalCenter: parent.verticalCenter
                width: panel.u * (panel.cartridge ? 13.2 : 11.8); height: width
                color: panel.color
                DialUpArt {
                    sprite: panel.cartridge ? "cartridge" : "disk"; accent: panel.accentColor
                    anchors.centerIn: parent; height: Math.round(panel.u * (panel.cartridge ? 12.5 : 9.8))
                }
            }
        }
    }
}

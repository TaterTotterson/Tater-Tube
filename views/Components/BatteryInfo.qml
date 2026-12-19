import QtQuick

Row {
    id: battery
    objectName: "batteryInfo"
    property int percent: -1
    property bool charging: false
    property color foreground: "white"
    property color accent: "#ff4a00"
    property color lowColor: "#ff6050"
    property string fontFamily: "DejaVu Sans"
    property int fontSize: 24
    property var wifiStatus: typeof systemToolsBackend !== "undefined" && systemToolsBackend ? systemToolsBackend.wifi : ({})
    readonly property bool batteryAvailable: percent >= 0 && percent <= 100
    readonly property color statusColor: percent <= 15 && !charging ? lowColor : foreground
    visible: batteryAvailable || wifiStatus.available === true
    spacing: fontSize * 0.25
    height: fontSize * 1.25
    WifiInfo {
        status: battery.wifiStatus
        foreground: battery.foreground; accent: battery.accent; fontSize: battery.fontSize
    }
    Item {
        visible: battery.batteryAvailable
        width: battery.fontSize * 1.3; height: battery.height
        Rectangle {
            id: outline
            anchors.verticalCenter: parent.verticalCenter
            width: battery.fontSize * 1.1; height: battery.fontSize * 0.6
            color: "transparent"; border.width: 2; border.color: battery.statusColor
            Rectangle {
                x: 3; y: 3
                width: Math.max(0, (outline.width - 6) * battery.percent / 100)
                height: Math.max(0, outline.height - 6)
                color: battery.charging ? battery.accent : battery.statusColor
            }
        }
        Rectangle {
            x: outline.width; anchors.verticalCenter: parent.verticalCenter
            width: 3; height: battery.fontSize * 0.25; color: battery.statusColor
        }
    }
    Text {
        visible: battery.batteryAvailable
        anchors.verticalCenter: parent.verticalCenter
        text: battery.percent + "%"
        font.family: battery.fontFamily; font.pixelSize: battery.fontSize
        color: battery.statusColor
    }
    Canvas {
        id: chargeIcon
        anchors.verticalCenter: parent.verticalCenter
        visible: battery.batteryAvailable && battery.charging
        width: battery.fontSize * 0.5; height: battery.fontSize * 0.8
        property color fillColor: battery.accent
        onFillColorChanged: requestPaint()
        onPaint: {
            var ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)
            ctx.fillStyle = fillColor
            ctx.beginPath()
            ctx.moveTo(width * 0.6, 0); ctx.lineTo(0, height * 0.58)
            ctx.lineTo(width * 0.43, height * 0.58); ctx.lineTo(width * 0.28, height)
            ctx.lineTo(width, height * 0.38); ctx.lineTo(width * 0.57, height * 0.38)
            ctx.closePath(); ctx.fill()
        }
    }
}

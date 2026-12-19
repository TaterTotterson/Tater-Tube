import QtQuick

Canvas {
    id: icon
    objectName: "wifiInfo"
    property var status: ({})
    property color foreground: "white"
    property color accent: "#ff4a00"
    property int fontSize: 24
    visible: status.available === true
    width: fontSize * 1.25
    height: fontSize * 1.25
    Accessible.name: status.connected ? "Wi-Fi connected" : status.connecting ? "Wi-Fi connecting" : "Wi-Fi disconnected"
    onStatusChanged: requestPaint()
    onForegroundChanged: requestPaint()
    onAccentChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()
    onPaint: {
        var ctx = getContext("2d")
        ctx.clearRect(0, 0, width, height)
        ctx.lineWidth = Math.max(1.5, fontSize * 0.075)
        ctx.lineCap = "round"
        ctx.strokeStyle = status.connecting ? accent : foreground
        var bars = !status.connected ? 0 : status.strength < 0 ? 3 : status.strength >= 65 ? 3 : status.strength >= 30 ? 2 : 1
        for (var i = 1; i <= 3; i++) {
            ctx.globalAlpha = i <= bars ? 1 : 0.25
            ctx.beginPath()
            ctx.arc(width / 2, height * 0.76, width * 0.145 * i, -Math.PI * 0.77, -Math.PI * 0.23)
            ctx.stroke()
        }
        ctx.globalAlpha = 1
        ctx.fillStyle = status.connected || status.connecting ? accent : foreground
        ctx.beginPath(); ctx.arc(width / 2, height * 0.76, width * 0.055, 0, Math.PI * 2); ctx.fill()
        if (!status.connected && !status.connecting) {
            ctx.strokeStyle = foreground
            ctx.beginPath(); ctx.moveTo(width * 0.18, height * 0.26); ctx.lineTo(width * 0.82, height * 0.85); ctx.stroke()
        }
    }
}

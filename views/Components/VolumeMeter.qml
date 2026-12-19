import QtQuick
import QtQuick.Window
import "VolumePixels.js" as Pixels

// muOS owns the system volume. This display never handles keys or changes gain.
Item {
    id: meter
    property var backend: null
    property var player: null
    property color accent: "#ff4a00"
    property int level: 0
    property bool shown: false
    readonly property int unit: Math.max(1, Math.floor(Math.min(parent.width / 320, parent.height / 240)))
    width: Pixels.width * unit
    height: Pixels.height * unit
    x: Math.round((parent.width - width) / 2)
    y: Math.max(2 * unit, Math.round(Math.min(parent.height, parent.width * 0.8) * 0.061 - height / 2))
    z: 30000
    enabled: false
    visible: opacity > 0
    opacity: shown ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: meter.shown ? 0 : 110 } }

    function display(percent) {
        level = percent
        var layers = Pixels.frame(percent, String(accent))
        if (player && player.running && !player.isAudioOnly()) {
            // Fullscreen video owns the framebuffer. Send the same pixel geometry
            // to its OSD instead of painting the hidden Qt window.
            shown = false
            player.sendScriptMessage("240mp-device-volume", JSON.stringify({
                width: Pixels.width, height: Pixels.height, layers: layers
            }))
            return
        }
        if (meter.Window.window && !meter.Window.window.visible) return
        paint.layers = layers
        shown = true
        paint.requestPaint()
        hideTimer.restart()
    }

    Connections {
        target: meter.backend
        function onDeviceVolumeAdjusted(percent) { meter.display(percent) }
        function onSystemSuspendChanged(suspended) { meter.shown = false }
    }
    Timer { id: hideTimer; interval: 1500; onTriggered: meter.shown = false }
    Canvas {
        id: paint
        anchors.fill: parent
        property var layers: []
        antialiasing: false
        onPaint: {
            var ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)
            var u = meter.unit
            for (var i = 0; i < layers.length; ++i) {
                ctx.fillStyle = layers[i][0]
                var rects = layers[i][1]
                for (var j = 0; j < rects.length; j += 4)
                    ctx.fillRect(rects[j]*u, rects[j+1]*u, rects[j+2]*u, rects[j+3]*u)
            }
        }
    }
}

import QtQuick

// Each column always represents the same frequency, from bass to treble.
Canvas {
    id: meter
    objectName: "audioStrip"
    required property bool live
    required property color accent
    required property int song
    readonly property int bands: 14
    readonly property int columns: (bands - 1) * 3 + 1
    readonly property int rows: 12
    property var levels: []

    function resetMeter() {
        levels = []
        requestPaint()
    }
    function sample(spectrum) {
        if (!live || !visible) return
        if (!spectrum) return resetMeter()
        var values = spectrum.split(",").map(Number)
        if (values.length !== bands || !values.every(isFinite)) return
        var next = []
        for (var i = 0; i < columns; ++i) {
            // Interpolate adjacent bands in the same frame. Only the decay
            // uses a previous frame, and only at this exact column.
            var left = Math.floor(i / 3)
            var right = Math.min(left + 1, bands - 1)
            var value = values[left] + (values[right] - values[left]) * (i % 3) / 3
            var current = Math.round(rows * Math.max(0, Math.min(100, value)) / 100)
            var prior = levels[i] || [0, 0]
            next[i] = [Math.max(current, prior[0] - 3), Math.max(current, prior[1] - 1)]
        }
        levels = next
        requestPaint()
    }
    onSongChanged: resetMeter()
    onLiveChanged: resetMeter()
    onVisibleChanged: resetMeter()
    onAccentChanged: requestPaint()
    Connections {
        target: mpvController
        function onScriptMessageReceived(message,arg) {
            if (message === "240mp-audio-bands") meter.sample(arg)
        }
    }
    onPaint: {
        var ctx = getContext("2d")
        ctx.reset()
        var ramp = ctx.createLinearGradient(0,height,0,0)
        ramp.addColorStop(0,Qt.darker(accent,1.22))
        ramp.addColorStop(.55,accent)
        ramp.addColorStop(1,Qt.lighter(accent,1.8))
        var dx = width/columns
        var dy = height/rows
        for (var i=0; i<columns; ++i) {
            var data=levels[i]
            var x=Math.round(dx*i)
            var w=Math.max(1,Math.round(dx*(i+1))-x-Math.max(1,Math.round(dx*.14)))
            for (var j=0; j<rows; ++j) {
                ctx.fillStyle = data && data[1]===j+1 ? "#fff0c7" : data && j<data[0] ? ramp : "#10ffffff"
                ctx.fillRect(x,Math.round(height-dy*(j+1)),w,Math.max(1,Math.floor(dy*.8)))
            }
        }
    }
}

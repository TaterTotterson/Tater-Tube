import QtQuick
import "SectionIcons.js" as Icons

Canvas {
    id: icon
    property string symbol
    property color ink: root.primaryColor
    height: width
    onInkChanged: requestPaint()
    onSymbolChanged: requestPaint()
    onPaint: {
        const ctx = getContext("2d")
        ctx.reset()
        ctx.scale(width/24, height/24)
        ctx.fillStyle = ink
        ctx.fillRule = Qt.OddEvenFill
        ctx.path = Icons.glyphs[symbol] || Icons.glyphs.list
        ctx.fill()
    }
}

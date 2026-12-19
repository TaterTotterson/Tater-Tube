.pragma library

// One integer grid for both Qt and mpv, including the 5x7 percentage digits.
var width = 168
var height = 28
var digits = {
    "0": [14,17,19,21,25,17,14], "1": [4,12,4,4,4,4,14],
    "2": [14,17,1,2,4,8,31],     "3": [30,1,1,14,1,1,30],
    "4": [2,6,10,18,31,2,2],     "5": [31,16,16,30,1,1,30],
    "6": [14,16,16,30,17,17,14], "7": [31,1,2,4,8,8,8],
    "8": [14,17,17,14,17,17,14], "9": [14,17,17,15,1,1,14],
    "%": [25,25,2,4,8,19,19]
}

function frame(level, accent) {
    var layers = []
    function panel(color, inset, bottom) {
        var w = width - 2 * inset
        var h = bottom - inset
        layers.push([color, [inset+2,inset,w-4,h, inset,inset+2,2,h-4, width-inset-2,inset+2,2,h-4]])
    }
    panel("#07070c", 0, 28)
    panel("#787786", 1, 25)
    panel("#161620", 2, 24)

    var ink = [7,10,4,6, 11,8,2,10, 13,6,2,14]
    var lit = []
    var empty = []
    if (level === 0) {
        // Crossed-out speaker.
        lit.push(17,9,2,2, 21,9,2,2, 19,11,2,4, 17,15,2,2, 21,15,2,2)
    } else {
        ink.push(17,11,2,4)
        if (level > 33) ink.push(19,8,2,2, 21,10,2,6, 19,16,2,2)
    }
    var count = level === 0 ? 0 : Math.max(1, Math.round(level / 5))
    for (var i = 0; i < 20; ++i)
        (i < count ? lit : empty).push(29 + 4*i, 7, 3, 12)

    var text = String(level) + "%"
    for (var k = 0; k < text.length; ++k) {
        var bits = digits[text[k]]
        var x = width - 5 - 12*(text.length-k)
        for (var y = 0; y < 7; ++y) {
            for (var col = 0; col < 5;) {
                if (!(bits[y] & (16 >> col))) { ++col; continue }
                var first = col++
                while (col < 5 && (bits[y] & (16 >> col))) ++col
                ink.push(x+2*first, 6+2*y, 2*(col-first), 2)
            }
        }
    }
    layers.push(["#42424e", empty], [accent, lit], ["#fffaf2", ink])
    return layers
}

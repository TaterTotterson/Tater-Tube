import QtQuick

// Shared Dial-Up and Cartridge Link sprites. Move the item so
// its artwork stays cached between animation frames.
Canvas {
    id: art
    required property string sprite
    required property color accent
    readonly property var drawing: ({
        phone: [26, 20, [
            [accent, "M2 5h3V3h3V1h10v2h3v2h3v3h2v6h-7v-3h-2V7H9v4H7v3H0V8h2zM0 16h7v2H0zm19 0h7v2h-7z"]
        ]],
        computer: [66, 48, [
            ["#080912", "M1 42h63v5H1z"],
            ["#897f81", "M7 6h38v27H7zM17 30h20v6H17zM44 6h16v35H44zM4 34h42v7H4z"],
            ["#f7edcf", "M6 2h35v2h2v24h-2v2H6v-2H4V4h2zM44 3h14v35H44zM5 33h38v6H5z"],
            ["#c8bda6", "M6 4h35v24H6zM46 5h11v33H46zM7 35h35v4H7z"],
            ["#6c615f", "M8 6h31v19H8zM47 6h9v4h-9zM47 12h9v3h-9zM47 30h9v1h-9zm0 2h9v1h-9zm0 2h9v1h-9zM27 35h13v2H27z"],
            ["#161a23", "M10 7h27v17H10zM48 7h7v1h-7zM48 13h7v1h-7z"],
            ["#203f46", "M11 8h25v14H11z"],
            ["#65dfc6", "M13 10h2v1h2v1h2v2h-2v1h-2v1h-2v-2h2v-2h-2zm6 5h6v2h-6zM11 35h3v2h-3zM48 19h3v2h-3z"],
            [accent, "M52 19h3v2h-3zM34 26h4v1h-4z"],
            ["#a39b93", "M5 40h37v2h3v3h2v2H0v-3h2v-2h3z"],
            ["#e6decd", "M5 40h36v1h1v1H4v-1h1zM3 43h40v1H3zM1 45h44v1H1z"],
            ["#817471", "M8 41h2v1H8zm4 0h2v1h-2zm4 0h2v1h-2zm4 0h2v1h-2zm4 0h2v1h-2zm4 0h2v1h-2zm4 0h2v1h-2zm4 0h2v1h-2z"],
            ["#ebdfcf", "M52 40h5v2h2v4h-9v-4h2z"]
        ]],
        cartridgeIcon: [22, 22, [
            [accent, "M2 1h18v2H2zM0 3h4v15H0zM18 3h4v15h-4zM6 5h10v5H6zM4 12h14v4H4zM2 18h2v1h14v-1h2v3H2z"]
        ]],
        cartridge: [28, 30, [
            ["#171523", "M3 1h22v2h2v21h-2v5H3v-5H1V3h2z"],
            [accent, "M3 1h22v2h2v20h-2v3H3v-3H1V4h2z"],
            ["#ffe2a2", "M3 1h22v1H3zM2 3h1v20H2z"],
            ["#914047", "M25 3h2v20h-2zM3 23h22v4H3zM10 20h7v1h-7zm1 1h5v1h-5zm1 1h3v1h-3z"],
            ["#212035", "M6 4h16v15H6zM5 24h18v3H5z"],
            ["#ffd982", "M6 25h1v2H6zm2 0h1v2H8zm2 0h1v2h-1zm2 0h1v2h-1zm2 0h1v2h-1zm2 0h1v2h-1zm2 0h1v2h-1zm2 0h1v2h-1z"],
            ["#5a3475", "M7 5h14v12H7z"],
            ["#f6795c", "M7 10h14v5H7z"],
            ["#ffe595", "M12 7h5v5h-5z"],
            ["#2b193e", "M7 13h14v4H7zM7 11h3v2H7zM17 11h3v2h-3z"]
        ]],
        console: [78, 54, [
            ["#090a12", "M5 33h68v6H5zm22 15h44v5H27z"],
            ["#877e83", "M11 8h50v3h3v3h3v3h3v3h3v16H2V20h3v-3h2v-3h2v-3h2z"],
            ["#f4e6c9", "M11 7h50v3h3v3h3v3h3v3h3v5H2v-5h3v-3h2v-3h2v-3h2z"],
            ["#cabead", "M13 9h47v3h3v3h3v3h3v3H6v-3h2v-3h2v-3h3z"],
            ["#a29288", "M15 11h42v5H15zm6 6h31v1H21z"],
            ["#282437", "M16 12h40v2H16zM4 34h12v3H4zm54 0h13v3H58z"],
            ["#625767", "M23 3h27v2h2v9H21V5h2z"],
            ["#a99fad", "M23 4h27v9H23z"],
            ["#261f38", "M27 5h19v8H27z"],
            [accent, "M28 6h17v3H28zm6 3h8v2h-8zm-25 9h8v3H9z"],
            ["#ffe392", "M32 7h3v3h-3zm8 4h4v1h-4z"],
            ["#dbd2be", "M2 24h71v8H2z"],
            ["#514854", "M2 24h71v2H2zm34 3h32v5H36zM7 28h8v3H7zm10 0h8v3h-8zm40-10h6v3h-6z"],
            ["#171827", "M38 28h11v3H38zm16 0h11v3H54z"],
            ["#78efbe", "M28 28h4v2h-4z"],
            ["#575261", "M41 29h2v6h-8v6H13v4H9v2h4v2h16v2H11v-2H7v-6h4v-4h22v-6h8z"],
            ["#777083", "M29 36h36v2h3v2h2v10h-2v2H26v-2h-2V39h2v-2h3z"],
            ["#f6ebd2", "M29 35h36v2h3v2h2v9h-2v2H26v-2h-2v-9h2v-2h3z"],
            ["#b9b0ab", "M28 37h37v2h3v8h-2v2H28v-2h-2v-8h2z"],
            ["#2d2934", "M32 38h4v3h3v4h-3v3h-4v-3h-3v-4h3zm10 6h4v2h-4zm6 0h4v2h-4zm7-1h5v5h-5zm6-4h5v5h-5z"],
            [accent, "M55 42h4v4h-4zm6-4h4v4h-4z"]
        ]],
        disk: [24, 24, [
            [accent, "M1 1h20v2h2v20H1z"],
            ["#191721", "M5 1h14v9H5zM4 13h16v10H4z"],
            ["#d0c7ba", "M8 1h10v8H8zM5 14h14v9H5z"],
            ["#292734", "M14 2h2v5h-2zM7 16h10v1H7zm0 3h7v1H7z"]
        ]],
        arrow: [9, 15, [
            [accent, "M0 0h3v2h2v2h2v2h2v3H7v2H5v2H3v2H0v-4h2V9h2V6H2V4H0z"]
        ]],
        handheld: [68, 48, [
            ["#080912", "M3 40h62v4H3z"],
            ["#88818b", "M6 6h56v2h4v4h2v23h-2v4h-4v2H6v-2H2v-4H0V12h2V8h4z"],
            ["#e2dbc9", "M6 6h56v2h4v4h2v20h-2v4h-4v2H6v-2H2v-4H0V12h2V8h4z"],
            ["#fff5d9", "M6 6h56v2H6zM2 8h4v2H2zM0 12h2v19H0z"],
            ["#23222c", "M16 8h36v28H16zM6 12h4v4h4v4h-4v4H6v-4H2v-4h4zM5 27h7v7H5zM56 27h7v7h-7zM58 12h3v3h-3zM53 16h3v3h-3z"],
            ["#534f57", "M6 28h5v4H6zM57 28h5v4h-5z"],
            [accent, "M58 21h3v3h-3zM63 16h3v3h-3zM18 10h32v24H18z"],
            ["#ffd597", "M18 23h32v6H18zM31 15h6v1h2v5h-2v1h-6v-1h-2v-5h2z"],
            ["#643452", "M18 27h3v-3h3v-3h3v3h2v2h3v2h5v-2h3v-2h3v-3h2v3h3v2h2v8H18z"],
            ["#272637", "M18 31h7v-2h5v1h9v-2h8v2h3v4H18z"],
            ["#fff3e0", "M34 29h1v1h-1zM32 32h2v2h-2zM19 12h4v1h-4z"]
        ]]
    })[sprite]
    implicitWidth: height * drawing[0] / drawing[1]
    antialiasing: false
    smooth: false
    onDrawingChanged: requestPaint()
    onPaint: {
        const ctx = getContext("2d")
        ctx.reset()
        ctx.scale(width / drawing[0], height / drawing[1])
        for (const layer of drawing[2]) {
            ctx.fillStyle = layer[0]
            ctx.path = layer[1]
            ctx.fill()
        }
    }
}

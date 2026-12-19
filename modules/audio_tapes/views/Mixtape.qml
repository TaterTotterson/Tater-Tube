pragma ComponentBehavior: Bound
import QtQuick
import Components

Item {
    id: mix
    objectName: "mixtape"
    required property var deck
    readonly property real u: Math.min(height * (root.handheldUi ? .01 : .00865), width / 128)
    readonly property real span: Math.min(width - 8.8*u, 148*u)
    readonly property color panel: root.currentTheme === "Off Air" ? "#15141c" : root.surfaceColor
    readonly property color button: Qt.tint(panel, Qt.rgba(.6,.6,.65,.16))
    readonly property color rule: Qt.tint(panel, Qt.rgba(.6,.6,.65,.36))
    readonly property color highlight: root.accentColor
    readonly property var keys: root.hints || ({})
    readonly property var track: deck.currentTrack()
    readonly property int duration: Math.max(0,mpvController.duration || track.durationMs || 0)
    readonly property int position: deck.fastForwarding ? deck.seekPosition : Math.max(0,mpvController.position)
    readonly property real progress: duration > 0 ? Math.min(1,position / duration) : 0
    readonly property bool spinning: deck.playing && !deck.paused && mpvController.running && root.menuAnimationsActive
    property real angle: 0
    function number(n) { return String(n).padStart(2,"0") }
    function keyName(name,fallback) { return String(keys[name] || fallback).replace(/[\[\]]/g,"") }

    Rectangle { anchors.fill: parent; color: mix.panel }
    Timer {
        interval: 80
        running: mix.visible && !mix.deck.queueVisible && (mix.spinning || mix.deck.fastForwarding)
        repeat: true
        onTriggered: mix.angle = (mix.angle - (mix.deck.fastForwarding ? 23*mix.deck.seekDirection : 7)) % 360
    }
    Item {
        width: mix.span; height: 100*mix.u; anchors.centerIn: parent
        Item {
            width: parent.width; height: 11.5*mix.u
            PixelIcon {
                id: tapeIcon
                symbol: "tape"; ink: root.accentColor; width: 8.4*mix.u
                anchors.verticalCenter: parent.verticalCenter
            }
            RetroText {
                anchors.left: tapeIcon.right; anchors.leftMargin: 1.4*mix.u
                anchors.verticalCenter: parent.verticalCenter
                text: "Tape Deck"; font.pixelSize: 5.3*mix.u; font.italic: true
            }
            Row {
                anchors.verticalCenter: parent.verticalCenter; anchors.right: parent.right
                spacing: 2*mix.u
                RetroText {
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.vcrClockText || ""; font.pixelSize: 3.65*mix.u
                }
                BatteryInfo {
                    anchors.verticalCenter: parent.verticalCenter
                    readonly property var device: root.handheldUi && typeof deviceSettingsBackend !== "undefined" ? deviceSettingsBackend : null
                    percent: device ? device.batteryPercent : -1
                    charging: device ? device.charging : false
                    foreground: root.primaryColor; accent: root.accentColor
                    fontFamily: root.globalFont; fontSize: Math.round(mix.u * 3.65)
                }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: Math.max(1,mix.u*.24); color: mix.rule }
        }

        Item {
            width: parent.width; height: 45*mix.u; y: 14.3*mix.u
            visible: !mix.deck.queueVisible
            SectionArt {
                id: cover
                width: parent.height; height: width
                section: "tape"; decorative: true; active: true
                picture: mix.track.poster || (mix.deck.albums[mix.deck.currentAlbumIndex] || {}).poster || ""
            }
            Item {
                anchors.left: cover.right; anchors.leftMargin: 4*mix.u
                anchors.right: parent.right; height: parent.height
                RetroText {
                    objectName: "mixtapeTitle"
                    width: parent.width; height: 6.6*mix.u
                    text: mix.deck.currentTitle(); font.pixelSize: 6.05*mix.u
                    fontSizeMode: Text.HorizontalFit; minimumPixelSize: Math.round(4*mix.u)
                }
                RetroText {
                    y: 7.2*mix.u; width: Math.max(0,trackNumber.x-2*mix.u); height: 4.4*mix.u
                    text: mix.deck.currentArtist(); color: root.accentColor; font.pixelSize: 4.1*mix.u
                }
                RetroText {
                    id: trackNumber
                    y: 7.2*mix.u; height: 4.4*mix.u; anchors.right: parent.right
                    text: mix.number(mix.deck.queuePosition+1)+" / "+mix.number(mix.deck.tracks.length)
                    font.pixelSize: 3.4*mix.u; color: root.secondaryColor
                }
                Cassette {
                    anchors.left: parent.left; anchors.bottom: parent.bottom
                    width: Math.min(parent.width,85*mix.u); height: 30.6*mix.u
                    angle: mix.angle; progress: mix.progress; album: mix.deck.currentAlbum()
                    side: mix.deck.trackIndex < Math.ceil(mix.deck.tracks.length/2) ? "A" : "B"
                }
            }
        }
        LevelStrip {
            id: strip
            visible: !mix.deck.queueVisible
            y: 62.2*mix.u; height: 11.8*mix.u; width: parent.width
            live: mix.spinning && !mpvController.muted && mpvController.volume > 0 && !mix.deck.fastForwarding
            accent: root.accentColor
            song: mix.deck.trackIndex
        }
        Item {
            visible: mix.deck.queueVisible
            width: parent.width; height: 62.5*mix.u; y: 11.5*mix.u
            RetroText {
                text: "Play Queue"; font.pixelSize: 4.55*mix.u; height: 10*mix.u
            }
            RetroText {
                anchors.right: parent.right; height: 10*mix.u
                text: "["+mix.keyName("face_y","Y")+"] Repeat "+["Off","All","One"][mix.deck.repeatMode]
                font.pixelSize: 3.8*mix.u; color: mix.deck.repeatMode ? root.accentColor : root.secondaryColor
            }
            ListView {
                id: queue
                width: parent.width; y: 10*mix.u; height: 52.5*mix.u; clip: true
                model: mix.deck.queueVisible ? mix.deck.playOrder : []
                currentIndex: mix.deck.queueIndex
                onVisibleChanged: if (visible) positionViewAtIndex(currentIndex,ListView.Contain)
                delegate: RetroRow {
                    required property int modelData
                    required property int index
                    readonly property var item: mix.deck.tracks[modelData] || ({})
                    width: queue.width; height: 8.75*mix.u; unit: mix.u
                    number: modelData === mix.deck.trackIndex ? "" : mix.number(index+1)
                    symbol: modelData === mix.deck.trackIndex ? "play" : ""
                    label: item.title || ""
                    detail: item.durationDisplay || ""
                    selected: index === mix.deck.queueIndex
                    band: index%2 === 0
                }
            }
        }
        Item {
            width: parent.width; height: 10.5*mix.u; y: 74*mix.u
            RetroText {
                id: elapsed; anchors.verticalCenter: parent.verticalCenter
                text: mix.deck.formatTime(mix.position); font.pixelSize: 3.8*mix.u
            }
            RetroText {
                id: total; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                text: mix.duration ? mix.deck.formatTime(mix.duration) : mix.track.durationDisplay || "--:--"
                font.pixelSize: 3.8*mix.u; color: root.secondaryColor
            }
            Rectangle {
                anchors.left: elapsed.right; anchors.right: total.left; anchors.margins: 2.85*mix.u
                anchors.verticalCenter: parent.verticalCenter; height: Math.max(2,.9*mix.u); color: mix.rule
                Rectangle { height: parent.height; width: mix.progress*parent.width; color: root.accentColor }
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    x: (parent.width-width)*mix.progress; width: 1.6*mix.u; height: 3.55*mix.u
                    color: root.primaryColor
                }
            }
        }
        Rectangle { width: parent.width; y: 84.5*mix.u; height: Math.max(1,.24*mix.u); color: mix.rule }
        Row {
            y: 86.55*mix.u; width: parent.width; height: 10.85*mix.u; spacing: 1.25*mix.u
            readonly property real step: (width-spacing*4)/6.07
            Transport {
                weight: 1; keyText: mix.keyName("face_y","Y")
                selected: mix.deck.queueVisible ? mix.deck.repeatMode !== 0 : mix.deck.shuffled
                icon: mix.deck.queueVisible ? "repeat" : "shuffle"
            }
            Transport { weight: .86; icon: "prev"; selected: mix.deck.seekDirection === -1 }
            Transport {
                weight: 1.8; primary: true
                keyText: mix.keyName("select","A")
                label: mix.deck.queueVisible ? "Pick" : mix.deck.paused ? "Play" : "Pause"
            }
            Transport { weight: .86; icon: "next"; selected: mix.deck.seekDirection === 1 }
            Transport {
                weight: 1.55; keyText: mix.keyName("face_x","X")
                label: mix.deck.queueVisible ? "Deck" : "Queue"; selected: mix.deck.queueVisible
            }
        }
    }
    component Transport: Rectangle {
        id: key
        required property real weight
        property bool primary: false
        property bool selected: false
        property string keyText: ""
        property string label: ""
        property string icon: ""
        readonly property color ink: primary ? root.surfaceColor : selected ? root.accentColor : root.primaryColor
        width: weight*parent.step; height: parent.height; radius: .95*mix.u
        color: primary ? mix.highlight : selected ? Qt.tint(mix.button,Qt.rgba(mix.highlight.r,mix.highlight.g,mix.highlight.b,.13)) : mix.button
        Rectangle { width: parent.width; height: .55*mix.u; anchors.bottom: parent.bottom; color: "#35000000" }
        Rectangle { width: parent.width; height: .34*mix.u; color: "#11ffffff" }
        Row {
            anchors.centerIn: parent; spacing: 1.2*mix.u
            scale: Math.min(1,(key.width-1.7*mix.u)/Math.max(1,width))
            Rectangle {
                visible: !!key.keyText
                width: Math.max(height,caption.implicitWidth + 1.4*mix.u); height: 5.5*mix.u; radius: height/2
                anchors.verticalCenter: parent.verticalCenter; color: key.ink
                RetroText {
                    id: caption
                    text: key.keyText; anchors.centerIn: parent
                    font.pixelSize: 3.85*mix.u; color: key.primary ? root.accentColor : root.surfaceColor
                }
            }
            RetroText {
                visible: !!key.label; text: key.label; color: key.ink
                anchors.verticalCenter: parent.verticalCenter
                font.pixelSize: (key.primary ? 4.5 : 3.95)*mix.u
            }
            Canvas {
                width: 5*mix.u; height: width; visible: !!key.icon
                anchors.verticalCenter: parent.verticalCenter
                property color ink: key.ink
                property string symbol: key.icon
                onSymbolChanged: requestPaint()
                onInkChanged: requestPaint()
                onPaint: {
                    var ctx = getContext("2d")
                    ctx.reset()
                    ctx.scale(width/24, height/24)
                    ctx.fillStyle = ink
                    ctx.strokeStyle = ink
                    if (symbol === "prev" || symbol === "next") {
                        ctx.path = symbol === "prev" ? "M4 4h3v16H4zM20 4v16L8 12z" : "M17 4h3v16h-3zM4 4l12 8-12 8z"
                        ctx.fill()
                    } else {
                        ctx.lineWidth = 2.25
                        ctx.path = symbol === "repeat" ? "M3 11V8Q3 5 6 5H20M16 1L20 5L16 9M21 13V16Q21 19 18 19H4M8 15L4 19L8 23"
                            : "M2 6H5C10 6 14 18 19 18H22M18 14L22 18L18 22M2 18H5Q8 18 10 14M14 10Q16 6 19 6H22M18 2L22 6L18 10"
                        ctx.stroke()
                    }
                }
            }
        }
    }
}

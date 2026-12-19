import QtQuick

GameLinkFrame {
    id: panel
    objectName: "romDownload"
    moving: transferring
    property string gameTitle: ""
    property string setupPhase: ""
    property real received: 0
    property real total: 0
    property real speed: 0
    property bool downloading: false

    readonly property real fraction: total > 0 ? Math.max(0, Math.min(1, received / total)) : 0
    readonly property bool transferring: downloading && (total <= 0 || received < total)
    readonly property bool extracting: setupPhase === "EXTRACTING GAME DATA"
    readonly property string phase: setupPhase || (!downloading ? "PREPARING YOUR GAME"
                                     : !transferring ? "DOWNLOAD COMPLETE"
                                     : received > 0 ? "DOWNLOADING" : "DIALING...")
    readonly property string remaining: {
        if (!transferring || total <= 0 || speed <= 0 || !isFinite(speed)) return ""
        const seconds = Math.ceil((total - received) / speed)
        if (!isFinite(seconds) || seconds > 86400) return ""
        const minutes = Math.floor(seconds / 60)
        const hours = Math.floor(minutes / 60)
        return (hours ? hours + ":" + pad(minutes % 60) : minutes) + ":" + pad(seconds % 60) + " LEFT"
    }

    function pad(value) { return (value < 10 ? "0" : "") + value }
    function bytes(value) {
        if (value < 1024) return value + " B"
        if (value < 1024 * 1024) return (value / 1024).toFixed(0) + " KB"
        if (value < 1024 * 1024 * 1024) return (value / (1024 * 1024)).toFixed(1) + " MB"
        return (value / (1024 * 1024 * 1024)).toFixed(2) + " GB"
    }

    component Label: Text {
        font.family: panel.fontFamily
        font.capitalization: Font.AllUppercase
        font.pixelSize: Math.round(panel.u * 3.55)
        fontSizeMode: Text.Fit
        minimumPixelSize: Math.round(panel.u * 2.95)
        color: panel.secondaryColor
        textFormat: Text.PlainText
        elide: Text.ElideRight
        maximumLineCount: 1
        verticalAlignment: Text.AlignVCenter
    }

    Item {
        anchors.horizontalCenter: parent.horizontalCenter
        width: parent.width - 8*panel.u
        height: 23*panel.u
        anchors.bottom: parent.bottom; anchors.bottomMargin: panel.u*3.25
        Label {
            id: percent
            anchors.right: parent.right
            y: panel.u * 3.55
            text: panel.total > 0 ? Math.floor(panel.fraction * 100) + "%" : "..."
            color: panel.primaryColor
            font.pixelSize: Math.round(panel.u * 6.5)
        }
        Label {
            width: parent.width
            text: panel.phase
            font.pixelSize: Math.round(panel.u * 3.45)
            color: panel.accentColor
        }
        Label {
            y: panel.u * 4.35
            width: percent.x - panel.u * 2
            text: panel.gameTitle
            font.pixelSize: Math.round(panel.u * 5.6)
            minimumPixelSize: Math.round(panel.u * 4.15)
            font.letterSpacing: -panel.u * .18
            color: panel.primaryColor
        }

        Item {
            id: track
            width: parent.width; height: Math.round(panel.u * 4.6)
            y: Math.round(panel.u * 12.45)
            readonly property int segments: 30
            readonly property int pulse: panel.frame % 40
            readonly property real start: (pulse <= 20 ? pulse : 40 - pulse) * (segments - 5) / 20
            Repeater {
                model: track.segments
                Rectangle {
                    required property int index
                    x: Math.round(track.width * index / track.segments)
                    width: Math.round(track.width * (index+1) / track.segments) - x - Math.max(1, Math.round(panel.u*.4))
                    height: track.height
                    color: Qt.alpha(panel.secondaryColor, .25)
                    Rectangle {
                        height: parent.height; color: panel.accentColor
                        width: parent.width * (panel.total > 0
                            ? Math.min(1, Math.max(0, panel.fraction * track.segments - parent.index))
                            : parent.index >= Math.round(track.start) && parent.index < Math.round(track.start)+5 ? 1 : 0)
                    }
                }
            }
        }
        Row {
            anchors.bottom: parent.bottom
            width: parent.width
            spacing: panel.u * 1.4
            Label {
                width: parent.width - (rate.visible ? rate.width + parent.spacing : 0)
                                     - (eta.visible ? eta.width + parent.spacing : 0)
                text: panel.extracting ? "COPYING MAPS FROM YOUR DISC"
                    : panel.total > 0 ? panel.bytes(panel.received) + " / " + panel.bytes(panel.total)
                    : panel.downloading ? (panel.received ? panel.bytes(panel.received) + " RECEIVED" : "CHECKING GAME FILES...")
                    : "FIRST RUN CAN TAKE A FEW MINUTES"
            }
            Label {
                id: rate
                visible: panel.transferring && panel.speed > 0
                width: parent.width * .24
                text: panel.bytes(panel.speed) + "/s"
                horizontalAlignment: Text.AlignHCenter
            }
            Label {
                id: eta
                visible: !!text
                width: parent.width * .26
                text: panel.remaining
                color: panel.primaryColor
                horizontalAlignment: Text.AlignRight
            }
        }
    }
}

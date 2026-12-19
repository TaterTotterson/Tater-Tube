pragma ComponentBehavior: Bound
import QtQuick

// The outer safe area leaves room for CRT overscan. All inner positions use
// the same 100-unit screen height, including on 4:3 and widescreen displays.
Item {
    id: frame
    anchors.fill: parent
    property string title
    property string subtitle
    property bool home: false
    property string action: "Open"
    property string back: "Back"
    property string backButton: keys.back || "Esc"
    property string headerSymbol: "back"
    property bool showStatusLight: false
    property string extraButton: keys.change || "L/R"
    property string extraAction
    property string xAction
    property string yAction
    property string notice
    property bool transparent: false
    // Start at 16:10 so 3:2 handhelds and 720x480 composite output keep their margins.
    readonly property bool wide: height > 0 && width * 10 >= height * 16
    readonly property real safeY: root.handheldUi ? 0 : height * (wide ? .027 : .067)
    readonly property real unit: Math.min((height - 2 * safeY) / 100, width / 125)
    readonly property real inset: root.handheldUi ? unit * 4.4
                              : wide ? width * .032 : Math.max(root.contentLeft * .78, unit * 4.4)
    readonly property real span: width - 2 * inset
    readonly property real bodyTop: safeY + 14.65 * unit
    readonly property real space: height - bodyTop - safeY - 13.85 * unit
    readonly property real gap: unit * 3
    readonly property real row: space / 9
    readonly property color line: Qt.tint(root.surfaceColor, Qt.rgba(0.55,0.54,0.56,.42))
    readonly property var keys: root.hints || ({})

    Rectangle {
        anchors.fill: parent
        visible: !frame.transparent
        color: root.currentTheme === "Off Air" ? "#101015" : root.surfaceColor
        opacity: root.currentTheme === "Off Air" ? .96 : root.staticBackgroundEnabled ? .76 : 1
    }

    Item {
        id: bar
        readonly property bool showingVolume: root.handheldUi && root.deviceVolumeVisible === true
        x: frame.inset; width: frame.span
        y: frame.safeY; height: frame.unit * 12.2
        Rectangle { width: parent.width; height: Math.max(1,frame.unit*.24); anchors.bottom: parent.bottom; color: frame.line }
        RetroText {
            visible: bar.showingVolume
            anchors.verticalCenter: parent.verticalCenter
            text: "VOLUME"
            font.pixelSize: Math.round(frame.unit * 4.1)
        }
        Row {
            id: status
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: frame.unit * 2.5
            RetroText {
                anchors.verticalCenter: parent.verticalCenter
                text: root.vcrClockText || ""
                visible: !bar.showingVolume && (frame.home || frame.title.length + frame.subtitle.length < 26)
                font.pixelSize: Math.round(frame.unit * 3.52)
            }
            BatteryInfo {
                anchors.verticalCenter: parent.verticalCenter
                readonly property var device: root.handheldUi && typeof deviceSettingsBackend !== "undefined" ? deviceSettingsBackend : null
                percent: device ? device.batteryPercent : -1
                charging: device ? device.charging : false
                foreground: root.primaryColor; accent: root.accentColor
                fontFamily: root.globalFont; fontSize: Math.round(frame.unit * 3.75)
            }
        }
        Row {
            spacing: 1.5 * frame.unit
            anchors.verticalCenter: parent.verticalCenter
            visible: frame.home && !bar.showingVolume
            PixelIcon { symbol: "tape"; ink: root.accentColor; width: frame.unit*9; anchors.verticalCenter: parent.verticalCenter }
            RetroText {
                anchors.verticalCenter: parent.verticalCenter
                text: "Tater Tube"; font.italic: true; font.bold: true
                font.pixelSize: Math.round(frame.unit*5.24); font.letterSpacing: -frame.unit*.21
            }
            Row {
                anchors.verticalCenter: parent.verticalCenter
                transform: Matrix4x4 { matrix: Qt.matrix4x4(1,-.19,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1) }
                spacing: frame.unit * .62
                Rectangle { width: frame.unit * .88; height: tag.height; color: root.accentColor }
                Rectangle { width: frame.unit * 1.32; height: tag.height; color: root.accentColor }
                Rectangle {
                    id: tag
                    width: retro.implicitWidth + frame.unit*2.4; height: frame.unit*4.65
                    color: root.accentColor
                    RetroText {
                        id: retro
                        anchors.centerIn: parent
                        text: "Retro"; color: root.surfaceColor
                        font.pixelSize: Math.round(frame.unit*3.4)
                    }
                }
            }
        }
        PixelIcon {
            id: arrow
            anchors.verticalCenter: parent.verticalCenter
            visible: !frame.home && !bar.showingVolume; symbol: frame.headerSymbol; ink: root.accentColor
            width: frame.unit * (frame.headerSymbol === "games" ? 7.4 : 5.1)
        }
        Column {
            visible: !frame.home && !bar.showingVolume
            anchors.left: arrow.right; anchors.leftMargin: frame.unit * 1.8
            anchors.right: status.left; anchors.rightMargin: frame.unit * 2
            anchors.verticalCenter: parent.verticalCenter
            RetroText {
                width: parent.width; text: frame.title
                font.pixelSize: Math.round(frame.unit * (frame.subtitle ? 4.55 : 5.15))
            }
            RetroText {
                width: parent.width; text: frame.subtitle; visible: !!text
                color: root.secondaryColor; font.pixelSize: Math.round(frame.unit * 3.12)
                elide: Text.ElideMiddle
            }
        }
    }
    Item {
        id: foot
        x: frame.inset; width: frame.span
        height: frame.unit * 11.4; y: frame.height - frame.safeY - height
        Rectangle { width: parent.width; height: Math.max(1,frame.unit*.24); color: frame.line }
        Row {
            id: actions
            spacing: frame.unit * 2.65
            anchors.verticalCenter: parent.verticalCenter
            visible: !frame.notice
            scale: Math.min(1, Math.max(0,backKey.x - frame.unit*2)/Math.max(1,width))
            transformOrigin: Item.Left
            Hint { button: frame.keys.select || "Enter"; label: frame.action; primary: true }
            Hint { button: frame.extraButton; label: frame.extraAction }
            Hint { button: frame.keys.face_x || "X"; label: frame.xAction }
            Hint { button: frame.keys.face_y || "Y"; label: frame.yAction }
        }
        Rectangle {
            visible: !!frame.notice && frame.showStatusLight
            anchors.verticalCenter: parent.verticalCenter
            width: frame.unit * 1.8; height: width; color: "#7ce6ce"
        }
        RetroText {
            visible: !!frame.notice; text: frame.notice
            x: frame.showStatusLight ? frame.unit*3.4 : 0
            width: backKey.x - frame.unit*2 - x
            anchors.verticalCenter: parent.verticalCenter
            font.pixelSize: Math.round(frame.unit * 3.38)
            color: frame.showStatusLight ? root.secondaryColor : root.accentColor
            wrapMode: Text.Wrap; maximumLineCount: 2
        }
        Hint {
            id: backKey
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            button: frame.backButton; label: frame.back
        }
    }

    component Hint: Row {
        property string button
        property string label
        property bool primary: false
        visible: label.length > 0
        spacing: frame.unit * 1.15
        Rectangle {
            height: frame.unit*5.3; width: Math.max(height,key.implicitWidth + frame.unit*2.15)
            radius: height/2
            color: parent.primary ? root.accentColor : root.primaryColor
            RetroText {
                id: key; text: parent.parent.button.replace(/[\[\]]/g,"")
                color: root.surfaceColor; anchors.centerIn: parent
                font.pixelSize: Math.round(frame.unit * (text.length > 1 ? 3.05 : 3.8))
            }
        }
        RetroText {
            anchors.verticalCenter: parent.verticalCenter
            text: parent.label; font.pixelSize: Math.round(frame.unit * 3.46)
        }
    }
}

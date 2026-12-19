import QtQuick
import QtQuick.Window
import Components

Window {
    id: root
    visible: true
    width: 640; height: 480
    flags: Qt.FramelessWindowHint | Qt.Window
    color: surfaceColor
    signal setupFinished()
    readonly property real sw: width
    readonly property real sh: height
    readonly property real contentLeft: sw * 0.06
    readonly property real contentWidth: sw * 0.88
    readonly property real headerTop: sh * 0.045
    readonly property real contentTop: sh * 0.26
    readonly property real menuRowHeight: sh * 0.105
    readonly property string globalFont: "DejaVu Sans"
    readonly property color surfaceColor: "#050505"
    readonly property color primaryColor: "#ffffff"
    readonly property color secondaryColor: "#cccccc"
    readonly property color accentColor: "#ff4a00"
    VolumeMeter { backend: deviceSettingsBackend }
    readonly property bool recoveryScreen: false
    function uiFont(fraction) { return Math.round(sh * fraction * 1.12) }
    function openTaterKeyboard(target, prompt, password, accepted, canceled) {
        keyboard.open(target, prompt, password, accepted, canceled)
    }
    function dismissTaterKeyboard() { keyboard.dismiss() }
    DeviceSettings {
        id: settings
        anchors.fill: parent
        navParams: ({ section: "wifi", networkSetup: true })
        onSetupFinished: {
            root.setupFinished()
            if (deviceSettingsBackend.supervised) deviceSettingsBackend.sessionAction("restart")
        }
    }
    BatteryInfo {
        anchors.top: parent.top; anchors.topMargin: root.headerTop
        anchors.right: parent.right; anchors.rightMargin: root.contentLeft
        percent: deviceSettingsBackend.batteryPercent
        charging: deviceSettingsBackend.charging
        foreground: root.primaryColor; accent: root.accentColor
        fontFamily: root.globalFont; fontSize: root.uiFont(0.04)
    }
    TaterKeyboard {
        id: keyboard
        anchors.fill: parent; screenWidth: root.sw; screenHeight: root.sh
        handheldLayout: true; primaryColor: root.primaryColor; secondaryColor: root.secondaryColor
        surfaceColor: root.surfaceColor; accentColor: root.accentColor; fontFamily: root.globalFont
        z: 20000
    }
}

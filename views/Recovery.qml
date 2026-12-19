import QtQuick
import QtQuick.Window
import Components

Window {
    id: root
    visible: true
    width: 640; height: 480
    flags: Qt.FramelessWindowHint | Qt.Window
    color: surfaceColor
    readonly property real sw: width
    readonly property real sh: height
    readonly property real contentLeft: sw * 0.06
    readonly property real contentWidth: sw * 0.88
    readonly property real headerTop: sh * 0.045
    readonly property real contentTop: sh * 0.20
    readonly property real menuRowHeight: sh * 0.105
    readonly property string globalFont: "DejaVu Sans"
    readonly property color surfaceColor: "#050505"
    readonly property color primaryColor: "#ffffff"
    readonly property color secondaryColor: "#cccccc"
    readonly property color accentColor: "#ff4a00"
    VolumeMeter { backend: deviceSettingsBackend }
    readonly property bool recoveryScreen: true
    property string pendingAction: ""
    property int confirmationChoice: 0
    function uiFont(fraction) { return Math.round(sh * fraction * 1.12) }
    function openTaterKeyboard(target, prompt, password, accepted, canceled) {
        keyboard.open(target, prompt, password, accepted, canceled)
    }
    function dismissTaterKeyboard() { keyboard.dismiss() }
    Component.onCompleted: Qt.callLater(function() { choices.forceActiveFocus() })
    function closeSettings() {
        keyboard.dismiss()
        settings.source = ""
        choices.forceActiveFocus()
    }
    BatteryInfo {
        anchors.top: parent.top; anchors.topMargin: root.headerTop
        anchors.right: parent.right; anchors.rightMargin: root.contentLeft
        percent: deviceSettingsBackend.batteryPercent; charging: deviceSettingsBackend.charging
        foreground: root.primaryColor; accent: root.accentColor
        fontFamily: root.globalFont; fontSize: root.uiFont(0.04)
    }
    Text {
        x: root.contentLeft; y: root.headerTop
        text: "TATER RECOVERY"; color: root.accentColor
        font.family: root.globalFont; font.pixelSize: root.uiFont(0.06)
    }
    Text {
        x: root.contentLeft; y: root.sh * 0.13; width: root.contentWidth
        text: "Tater stopped repeatedly. Your settings are saved."
        color: root.secondaryColor; font.family: root.globalFont; font.pixelSize: root.uiFont(0.027)
    }
    ListView {
        id: choices
        objectName: "recoveryChoices"
        x: root.contentLeft; y: root.contentTop
        width: root.contentWidth; height: root.sh * 0.65
        focus: true
        model: [ { title: "Restart Tater", action: "restart" },
                 { title: "Device Settings", action: "settings" },
                 { title: "Restart Handheld", action: "reboot" },
                 { title: "Power Off", action: "shutdown" } ]
        delegate: Rectangle {
            width: choices.width; height: root.menuRowHeight
            color: choices.currentIndex === index ? root.accentColor : "transparent"
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: modelData.title; color: choices.currentIndex === index ? root.surfaceColor : root.primaryColor
                font.family: root.globalFont; font.pixelSize: root.uiFont(0.048)
            }
        }
        Keys.onPressed: function(event) {
            if (root.pendingAction !== "") {
                if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) root.confirmationChoice = 1 - root.confirmationChoice
                else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                    var action = root.pendingAction
                    root.pendingAction = ""
                    if (root.confirmationChoice === 1) deviceSettingsBackend.sessionAction(action)
                } else if (event.key === Qt.Key_Escape || event.key === Qt.Key_Back || event.key === Qt.Key_Backspace) root.pendingAction = ""
            } else if (event.key === Qt.Key_Up) currentIndex = Math.max(0, currentIndex - 1)
            else if (event.key === Qt.Key_Down) currentIndex = Math.min(count - 1, currentIndex + 1)
            else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                var selected = model[currentIndex].action
                if (selected === "settings") settings.setSource("DeviceSettings.qml", {})
                else if (selected === "restart") deviceSettingsBackend.sessionAction(selected)
                else { root.pendingAction = selected; root.confirmationChoice = 0 }
            } else return
            event.accepted = true
        }
    }
    Loader {
        id: settings
        objectName: "recoverySettingsLoader"
        anchors.fill: parent; visible: status === Loader.Ready
        onLoaded: item.forceActiveFocus()
    }
    Connections {
        target: settings.item
        ignoreUnknownSignals: true
        function onGoBack() { root.closeSettings() }
    }
    Rectangle {
        anchors.fill: parent; visible: root.pendingAction !== ""; color: "#ee101010"; z: 20
        Text {
            anchors.centerIn: parent; width: parent.width * 0.88
            text: "CONTINUE?\n\n" + (root.confirmationChoice === 0 ? "[ CANCEL ]    CONTINUE" : "CANCEL    [ CONTINUE ]")
            horizontalAlignment: Text.AlignHCenter; color: "white"
            font.family: root.globalFont; font.pixelSize: root.uiFont(0.045)
        }
    }
    TaterKeyboard {
        id: keyboard
        anchors.fill: parent; screenWidth: root.sw; screenHeight: root.sh
        handheldLayout: true; primaryColor: root.primaryColor; secondaryColor: root.secondaryColor
        surfaceColor: root.surfaceColor; accentColor: root.accentColor; fontFamily: root.globalFont
        z: 20000
    }
}

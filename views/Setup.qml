import QtQuick
import QtQuick.Window
import Components

Window {
    id: setup
    visible: true; width: 640; height: 480
    flags: Qt.FramelessWindowHint | Qt.Window
    color: "#050505"
    readonly property var state: deviceSettingsBackend.setupState
    readonly property bool failed: state.failed === true
    readonly property bool complete: state.complete === true
    readonly property bool updating: state.title === "TATER UPDATE"
    VolumeMeter { backend: deviceSettingsBackend }
    BatteryInfo {
        anchors.top: parent.top; anchors.topMargin: 24
        anchors.right: parent.right; anchors.rightMargin: 24
        percent: deviceSettingsBackend.batteryPercent
        charging: deviceSettingsBackend.charging
    }
    Image {
        anchors.horizontalCenter: parent.horizontalCenter
        y: parent.height * 0.17; width: 100; height: 100
        source: "../assets/images/logo.svg"; fillMode: Image.PreserveAspectFit
    }
    Text {
        y: parent.height * 0.43; width: parent.width
        text: setup.updating ? "TATER UPDATE" : "TATER SETUP"; color: "#ff4a00"
        horizontalAlignment: Text.AlignHCenter
        font.family: "DejaVu Sans"; font.pixelSize: 34; font.bold: true
    }
    Text {
        x: 38; y: parent.height * 0.56; width: parent.width - 76
        text: setup.state.message || "Preparing your SD card"
        color: "white"; horizontalAlignment: Text.AlignHCenter
        font.family: "DejaVu Sans"; font.pixelSize: 25; wrapMode: Text.WordWrap
    }
    Rectangle {
        id: track
        x: 64; y: parent.height * 0.76; width: parent.width - 128; height: 8
        color: "#333333"; clip: true; visible: !setup.failed
        Rectangle {
            width: setup.complete ? track.width : (setup.updating ? track.width * Math.max(0, Math.min(100, setup.state.percent || 0)) / 100 : track.width * 0.24)
            height: track.height; color: "#ff4a00"
            property real offset: 0
            x: setup.complete || setup.updating ? 0 : offset
            SequentialAnimation on offset {
                running: !setup.failed && !setup.complete && !setup.updating; loops: Animation.Infinite
                NumberAnimation { from: 0; to: track.width * 0.76; duration: 1300; easing.type: Easing.InOutSine }
                NumberAnimation { from: track.width * 0.76; to: 0; duration: 1300; easing.type: Easing.InOutSine }
            }
        }
    }
    Text {
        x: 38; y: parent.height * 0.84; width: parent.width - 76
        text: setup.updating ? (setup.state.detail || "Keep the handheld powered on.")
                          : setup.failed ? "Power off and check or reflash the SD card."
                          : (setup.complete ? "Starting Tater after the restart." : "One-time setup. Keep the handheld powered on.")
        color: "#cccccc"; horizontalAlignment: Text.AlignHCenter
        font.family: "DejaVu Sans"; font.pixelSize: 18; wrapMode: Text.WordWrap
    }
}

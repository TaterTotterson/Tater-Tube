import QtQuick

Rectangle {
    id: screen
    objectName: "startupScreen"
    anchors.fill: parent
    z: 20000
    color: "black"
    visible: false
    enabled: visible

    signal finished()

    function present() {
        visible = true
        forceActiveFocus()
        end.restart()
    }

    function dismiss() {
        end.stop()
        focus = false
        visible = false
        finished()
    }

    Image {
        objectName: "startupArt"
        // Only the skyline extends beyond the center 4:3 of the TV artwork.
        anchors.centerIn: parent
        width: Math.min(screen.width, screen.height * 16 / 9)
        height: Math.min(screen.height, screen.width * 3 / 4)
        clip: true
        cache: false
        fillMode: Image.PreserveAspectCrop
        source: screen.visible ? Qt.resolvedUrl("../../assets/images/startup/sunset-arcade-tv.png") : ""
    }

    Timer { id: end; interval: 1850; onTriggered: screen.dismiss() }
    Keys.onPressed: function(event) {
        event.accepted = true
        if (!event.isAutoRepeat) screen.dismiss()
    }
    MouseArea {
        anchors.fill: parent
        onClicked: screen.dismiss()
    }
}

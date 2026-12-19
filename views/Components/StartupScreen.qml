import QtQuick

Rectangle {
    id: screen
    objectName: "startupScreen"
    anchors.fill: parent
    z: 20000
    color: "black"
    clip: true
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
        // The logo is centered at (48%, 45%) in the transparent 16:9 canvas.
        // Only transparent margins extend past the edges on narrow screens.
        width: Math.min(screen.width * 4 / 3, screen.height * 16 / 9)
        height: width * 9 / 16
        x: Math.round(screen.width / 2 - width * 0.48)
        y: Math.round(screen.height / 2 - height * 0.45)
        cache: false
        fillMode: Image.PreserveAspectFit
        source: screen.visible ? Qt.resolvedUrl("../../assets/images/startup/tater-tube-retro.png") : ""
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

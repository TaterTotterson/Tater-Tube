import QtQuick

Rectangle {
    id: screen
    objectName: "startupScreen"
    anchors.fill: parent
    z: 20000
    color: "black"
    visible: false
    enabled: visible

    property bool restarting: false
    signal finished()

    function present(reboot) {
        restarting = reboot
        visible = true
        forceActiveFocus()
        start.restart()
    }

    function dismiss() {
        start.stop()
        end.stop()
        if (menuSoundPlayer) menuSoundPlayer.stopStartupCue()
        focus = false
        visible = false
        finished()
    }

    Image {
        objectName: "startupArt"
        // The TV master has safe scenery on the sides for 4:3 through 16:9.
        anchors.centerIn: parent
        width: screen.restarting ? screen.width : Math.min(screen.width, screen.height * 16 / 9)
        height: screen.restarting ? screen.height : Math.min(screen.height, screen.width * 3 / 4)
        clip: true
        cache: false
        sourceSize: Qt.size(Math.round(width), Math.round(height))
        fillMode: screen.restarting ? Image.PreserveAspectFit : Image.PreserveAspectCrop
        source: screen.visible ? Qt.resolvedUrl("../../assets/images/startup/" +
                (screen.restarting && appCore.handheldBuild ? "sunset-arcade-reboot.png" : "sunset-arcade-tv.png")) : ""
    }
    Timer {
        id: start
        interval: 1
        onTriggered: {
            const length = menuSoundPlayer ? menuSoundPlayer.playStartupCue(screen.restarting) : 0
            end.interval = Math.max(screen.restarting ? 1500 : 1850, length + 120)
            end.start()
        }
    }
    Timer { id: end; onTriggered: screen.dismiss() }
    Keys.onPressed: function(event) {
        event.accepted = true
        if (!screen.restarting && !event.isAutoRepeat) screen.dismiss()
    }
    MouseArea {
        anchors.fill: parent
        onClicked: if (!screen.restarting) screen.dismiss()
    }
}

import QtQuick

Item {
    id: art
    property string section: "tube"
    // A preview can load while its panel is collapsed.
    property bool active: visible
    property bool decorative: false
    readonly property bool illustrated: active && decorative && !ready
    property url picture
    property bool fit: true
    property bool delayed: false
    readonly property bool picks: section === "picks"
    readonly property bool ready: cover.status === Image.Ready
    clip: true

    Image {
        anchors.fill: parent
        source: art.illustrated ? "../../assets/images/sections/" + art.section + "-sky.png" : ""
        fillMode: Image.PreserveAspectCrop
        smooth: false
    }
    Image {
        objectName: "sectionIllustration"
        anchors.centerIn: parent
        anchors.horizontalCenterOffset: art.picks ? -parent.width * .09 : 0
        anchors.verticalCenterOffset: art.picks ? -parent.height * .055 : 0
        width: parent.width * (art.picks ? .73 : .89)
        height: parent.height * (art.picks ? .69 : .77)
        source: art.illustrated ? "../../assets/images/sections/" + (art.picks ? "tube" : art.section) + ".png" : ""
        asynchronous: true
        fillMode: Image.PreserveAspectFit
        smooth: false
    }
    Image {
        objectName: "picksController"
        anchors.right: parent.right; anchors.rightMargin: parent.width * .04
        anchors.bottom: parent.bottom; anchors.bottomMargin: parent.height * .04
        width: parent.width * .48
        height: width * 2/3
        source: art.illustrated && art.picks ? "../../assets/images/sections/games.png" : ""
        asynchronous: true
        smooth: false
    }
    Rectangle { anchors.fill: parent; color: root.surfaceColor; visible: art.ready && art.fit }
    Timer {
        id: settle
        interval: 180
        onTriggered: cover.source = art.picture
    }
    function loadPicture() {
        settle.stop()
        cover.source = ""
        if (!active || !picture.toString()) return
        if (delayed) settle.restart()
        else cover.source = picture
    }
    Component.onCompleted: loadPicture()
    onPictureChanged: loadPicture()
    onActiveChanged: loadPicture()
    Image {
        id: cover
        anchors.fill: parent
        sourceSize: Qt.size(Math.max(1,Math.ceil(width)),Math.max(1,Math.ceil(height)))
        fillMode: art.fit ? Image.PreserveAspectFit : Image.PreserveAspectCrop
        asynchronous: true
        visible: art.ready
    }
}

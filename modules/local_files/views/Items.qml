import QtQuick
import Components

FocusScope {
    id: itemsRoot

    property var navParams: ({})
    property var navListState: navParams.navListState || ({})
    property string folderPath: navParams.folderPath || localFilesBackend.mediaRoot()
    property string folderName: navParams.folderName || ""

    signal navigateTo(string path, var params, var listState)
    signal goBack()

    focus: true
    Keys.onPressed: function(event) {
        if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
            goBack()
            event.accepted = true
        }
    }

    // ---
    // UI
    // ---

    // Header
    AppBar {
        iconSource: moduleRoot.moduleIcon
        iconHeight: root.sh * 0.075
        title: moduleRoot.moduleName
        subtitle: folderName !== "" ? folderName : ""
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.topMargin: root.headerTop //60
        anchors.leftMargin: root.headerLeft //80
    }

    // Empty state
    Column {
        anchors.centerIn: parent
        spacing: root.sh * 0.0333333 //16
        visible: fileList.count === 0
        Text {
            text: "No items found"
            color: root.secondaryColor
            font.family: root.globalFont
            font.capitalization: Font.AllUppercase
            horizontalAlignment: Text.AlignHCenter
            anchors.horizontalCenter: parent.horizontalCenter
            font.pixelSize: root.uiFont(0.05) //24
        }
        Text {
            text: "Please add items in the local files media directory"
            color: root.tertiaryColor
            font.family: root.globalFont
            font.capitalization: Font.AllUppercase
            horizontalAlignment: Text.AlignHCenter
            anchors.horizontalCenter: parent.horizontalCenter
            font.pixelSize: root.uiFont(0.0333333) //16
        }
    }

    // File list
    ListView {
        id: fileList
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.topMargin: root.contentTop //120
        anchors.leftMargin: root.contentLeft //74
        width: root.contentWidth //492
        height: root.contentHeight //252
        keyNavigationEnabled: true
        clip: true
        focus: true

        Keys.onReturnPressed: {
            var item = model[currentIndex]
            if (!item) return
            if (item.isFolder) {
                navigateTo("Items.qml",
                    { folderPath: item.path, folderName: item.name },
                    { currentIndex: fileList.currentIndex })
            } else {
                navigateTo("Player.qml",
                    { filePath: item.path, title: item.name },
                    { currentIndex: fileList.currentIndex })
            }
        }

        delegate: Item {
            width: fileList.width
            height: root.menuRowHeight //28

            Item {
                id: textClip
                width: Math.min(rowText.implicitWidth, fileList.width)
                height: parent.height
                clip: true

                Rectangle {
                    color: root.accentColor
                    anchors.fill: rowText
                    visible: fileList.currentIndex === index
                }

                Text {
                    id: rowText
                    text: modelData.isFolder ? modelData.name + "/" : modelData.name
                    color: fileList.currentIndex === index ? root.surfaceColor : root.primaryColor
                    font.family: root.globalFont
                    font.capitalization: Font.AllUppercase
                    anchors.verticalCenter: parent.verticalCenter
                    x: 0
                    topPadding: root.sh * 0.0041667 //2
                    leftPadding: root.sw * 0.009375 //6
                    rightPadding: root.sw * 0.009375 //6
                    bottomPadding: root.sh * 0.00625 //3
                    font.pixelSize: root.uiFont(0.05) //24
                }

                SequentialAnimation {
                    running: (fileList.currentIndex === index) &&
                             (rowText.implicitWidth > textClip.width)
                    loops: Animation.Infinite
                    onRunningChanged: if (!running) rowText.x = 0
                    PauseAnimation { duration: 1500 }
                    NumberAnimation {
                        target: rowText; property: "x"
                        to: textClip.width - rowText.implicitWidth
                        duration: Math.abs(to) * 20
                    }
                    PauseAnimation { duration: 2000 }
                    PropertyAction { target: rowText; property: "x"; value: 0 }
                }
            }
        }
    }

    Component.onCompleted: {
        var loaded = localFilesBackend.getItems(folderPath)
        fileList.model = loaded
        if (loaded.length > 0) {
            var restore = (navListState.currentIndex !== undefined) ? navListState.currentIndex : 0
            fileList.currentIndex = Math.min(restore, loaded.length - 1)
            fileList.positionViewAtIndex(fileList.currentIndex, ListView.Contain)
        }
        fileList.forceActiveFocus()
    }

}

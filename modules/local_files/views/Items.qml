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
    RetroFrame {
        id: chrome
        title: moduleRoot.moduleName
        subtitle: folderName !== "" ? folderName : ""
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
        x: chrome.inset; y: chrome.bodyTop
        width: chrome.span; height: chrome.space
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

        delegate: RetroRow {
            band: index%2 === 0
            unit: chrome.unit; height: chrome.row
            selected: fileList.currentIndex === index
            symbol: modelData.isFolder ? "local" : "play"
            label: modelData.name || ""
            detail: modelData.detail || modelData.description || ""
            arrow: true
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

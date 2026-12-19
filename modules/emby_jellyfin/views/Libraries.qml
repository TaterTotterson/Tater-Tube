import QtQuick
import Components

// Main Emby/Jellyfin home screen: Continue Watching + library list
FocusScope {
    id: browseRoot

    property var navParams: ({})
    property var navListState: navParams.navListState || ({})

    signal navigateTo(string path, var params, var listState)
    signal goBack()

    property var libraries: []
    property var libraryRows: []
    property string serverName: ""

    function rebuildRows() {
        var rows = []
        if (libraries.length > 0)
            rows.push({ key: "vod_tv_mode", title: "TV MODE" })
        for (var i = 0; i < libraries.length; i++)
            rows.push(libraries[i])
        libraryRows = rows
    }

    Connections {
        target: embyBackend

        function onLibrariesLoaded(items) {
            browseRoot.libraries = items
            browseRoot.rebuildRows()
            if (libraryRows.length > 0) {
                var restore = (navListState.currentIndex !== undefined) ? navListState.currentIndex : 0
                libraryList.currentIndex = Math.min(restore, libraryRows.length - 1)
                libraryList.positionViewAtIndex(libraryList.currentIndex, ListView.Contain)
            }
        }

        function onErrorOccurred(msg) {
            console.log("[Library] Error: " + msg)
        }
    }

    Component.onCompleted: {
        browseRoot.serverName = embyBackend.get_active_server_name()
        embyBackend.load_libraries()
    }

    focus: true

    // ---
    // UI
    // ---

    // Header
    RetroFrame {
        id: chrome
        title: moduleRoot.moduleName
        subtitle: browseRoot.serverName
    }
    // Loading Indicator
    Text {
        visible: libraryRows.length === 0
        text: "LOADING..."
        color: root.tertiaryColor
        font.family: root.globalFont
        anchors.centerIn: parent
        font.pixelSize: root.uiFont(0.05) //24
    }

    // Body
    ListView {
        id: libraryList
        model: libraryRows
        x: chrome.inset; y: chrome.bodyTop
        width: chrome.span; height: chrome.space
        clip: true
        focus: true

        Keys.onUpPressed: if (currentIndex > 0) currentIndex--
        Keys.onDownPressed: if (currentIndex < count - 1) currentIndex++

        Keys.onReturnPressed: {
            var lib = libraryRows[currentIndex]
            if (!lib) return

            if (lib.key === "vod_tv_mode") {
                browseRoot.navigateTo("VodTvMenu.qml", {}, { currentIndex: libraryList.currentIndex })
            } else if (lib.key === "continue_watching") {
                browseRoot.navigateTo("Items.qml", {
                    listType: "continue_watching",
                    title: "CONTINUE WATCHING",
                    libraryName: lib.title
                }, { currentIndex: libraryList.currentIndex })
            } else {
                browseRoot.navigateTo("Library.qml", {
                    libraryName: lib.title,
                    sectionId: lib.sectionId,
                    sectionType: lib.sectionType
                }, { currentIndex: libraryList.currentIndex })
            }
        }

        Keys.onPressed: function(event) {
            if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
                browseRoot.goBack()
                event.accepted = true
            }
        }

        delegate: RetroRow {
            band: index%2 === 0
            unit: chrome.unit; height: chrome.row
            selected: libraryList.currentIndex === index
            symbol: "vod"
            label: modelData.title || ""
            detail: modelData.detail || modelData.description || ""
            arrow: true
        }
    }
}

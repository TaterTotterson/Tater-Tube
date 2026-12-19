import QtQuick
import Components

// Sub-menu for a single library: Recommended, Library, Collections, Playlists, Categories
FocusScope {
    id: subMenuRoot

    property var navParams: ({})
    property var navListState: navParams.navListState || ({})

    signal navigateTo(string path, var params, var listState)
    signal goBack()

    property string libraryName: navParams.libraryName || ""
    property string sectionId: navParams.sectionId || ""
    property string sectionType: navParams.sectionType || ""

    property var menuItems: []

    Connections {
        target: embyBackend

        function onCapabilitiesLoaded(caps) {
            var items = []
            if (caps.recommended) items.push({ label: "RECOMMENDED", action: "hubs" })
            items.push({ label: "LIBRARY", action: "library_all" })
            if (caps.collections) items.push({ label: "COLLECTIONS", action: "collections" })
            if (caps.playlists) items.push({ label: "PLAYLISTS", action: "playlists" })
            if (caps.categories) items.push({ label: "CATEGORIES", action: "categories" })
            subMenuRoot.menuItems = items
            if (items.length > 0) {
                var restore = (navListState.currentIndex !== undefined) ? navListState.currentIndex : 0
                menuList.currentIndex = Math.min(restore, items.length - 1)
                menuList.positionViewAtIndex(menuList.currentIndex, ListView.Contain)
            }
        }
    }

    Component.onCompleted: {
        embyBackend.check_section_capabilities(sectionId)
    }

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
        subtitle: libraryName
    }
    // Loading Indicator
    Text {
        visible: menuItems.length === 0
        text: "LOADING..."
        color: root.tertiaryColor
        font.family: root.globalFont
        anchors.centerIn: parent
        font.pixelSize: root.uiFont(0.05) //24
    }

    // Body
    ListView {
        id: menuList
        model: menuItems
        x: chrome.inset; y: chrome.bodyTop
        width: chrome.span; height: chrome.space
        clip: true
        focus: true

        Keys.onUpPressed: if (currentIndex > 0) currentIndex--
        Keys.onDownPressed: if (currentIndex < count - 1) currentIndex++

        Keys.onReturnPressed: {
            var item = menuItems[currentIndex]
            if (!item) return

            var params = {
                listType: item.action,
                title: item.label,
                sectionId: sectionId,
                libraryName: libraryName
            }

            subMenuRoot.navigateTo("Items.qml", params, { currentIndex: menuList.currentIndex })
        }

        Keys.onPressed: function(event) {
            if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
                subMenuRoot.goBack()
                event.accepted = true
            }
        }

        delegate: RetroRow {
            band: index%2 === 0
            unit: chrome.unit; height: chrome.row
            selected: menuList.currentIndex === index
            symbol: "vod"
            label: modelData.label || ""
            detail: modelData.detail || modelData.description || ""
            arrow: true
        }
    }
}

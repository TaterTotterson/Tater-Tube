import QtQuick
import Components

FocusScope {
    id: appRoot

    signal navigateTo(string path, var params, var listState)
    signal goBack()

    property var navParams: ({})
    property var navListState: ({})
    property var installedModuleRows: []
    readonly property var sections: ({
        "com.240mp.ota": ["air","Broadcast TV","Watch local stations from your HDHomeRun.","Channels"],
        "com.240mp.youtube_playlist": ["public","Public Access","Server playlists and YouTube TV Mode.","TV Mode"],
        "com.240mp.usenet": ["tube","Movies & TV","Browse your library or tune in to Tube TV.","TV Shows"],
        "com.240mp.audio_tapes": ["tape","Tape Deck","Browse your music and play an album."],
        "com.240mp.retro": ["games","Game Center","Browse by system, revisit favorites or play a port.","Systems"],
        "com.240mp.moonlight": ["pc","PC Link","Stream games from your PC with Moonlight."],
        "com.tater.picks": ["picks","Watch or play","Today’s movie and game recommendations."]
    })
    readonly property var sectionInfo: sections[selectedModule().id] || []
    function openSelected(shortcut) {
        const current = selectedModule()
        if (!current || !current.entry_point) return
        if (["com.240mp.usenet", "com.240mp.audio_tapes", "com.240mp.retro", "com.240mp.youtube_playlist"].indexOf(current.id) >= 0
                && appCore.get_module_auth_state("com.240mp.usenet") !== "authed") {
            appRoot.navigateTo("views/ModuleSettings.qml", {serverSettings:true, fromHome:true},
                               {currentIndex:menuList.currentIndex})
            return
        }
        appCore.recordTaterModuleOpened(current.id || "", current.name || "MODULE")
        const params = shortcut ? {
            openShows: current.id === "com.240mp.usenet",
            openTvMenu: current.id === "com.240mp.youtube_playlist",
            openChannels: current.id === "com.240mp.ota"
        } : {}
        if (current.id === "com.240mp.retro") {
            // Navigation unloads this view. Keep only the visible row data for
            // the dimmed background while Game Center fetches its catalog.
            params.homeRows = menuList.model.map(function(row) {
                return {label: row.name, symbol: (appRoot.sections[row.id] || ["list"])[0]}
            })
        }
        appRoot.navigateTo(current.entry_point, params, {currentIndex:menuList.currentIndex})
    }

    function rebuildMenu() {
        var rows = (installedModuleRows || []).slice()
        var picks = appCore.taterRecommendations || []
        if (picks.length > 0 || (typeof retroBackend !== "undefined" && retroBackend && (retroBackend.gamePicks || []).length > 0)) {
            rows.unshift({
                id: "com.tater.picks",
                name: appCore.taterPicksTitle,
                entry_point: "views/TaterPicks.qml"
            })
        }
        menuList.model = rows
        if (rows.length > 0 && menuList.currentIndex < 0)
            menuList.currentIndex = 0
        warmArt.restart()
    }

    // Only pre-render the first pair when the user lingers on Picks.
    Timer {
        id: warmArt
        interval: 1600
        onTriggered: {
            if (appRoot.selectedModule().id !== "com.tater.picks") return
            var watch = (appCore.taterRecommendations || [])[0]
            var play = typeof retroBackend !== "undefined" && retroBackend ? (retroBackend.gamePicks || [])[0] : null
            appCore.requestRetroPickArt((appCore.taterRecommendationBatch || {}).id || "",
                                        watch ? [watch.id] : [], play ? [play.id] : [], true)
        }
    }

    Connections {
        target: typeof retroBackend !== "undefined" ? retroBackend : null
        function onGamePicksChanged() {
            var id = selectedModule().id
            rebuildMenu()
            for (var i = 0; i < menuList.count; ++i)
                if (menuList.model[i].id === id) menuList.currentIndex = i
        }
    }

    function selectedModule() {
        if (!menuList.model || menuList.currentIndex < 0 || menuList.currentIndex >= menuList.count)
            return ({})
        return menuList.model[menuList.currentIndex] || ({})
    }

    Component.onCompleted: {
        appCore.setHomeScreenActive(true)
        appCore.refreshTaterRecommendations()
        appCore.scan_for_modules()
    }

    Component.onDestruction: {
        if (appCore)
            appCore.setHomeScreenActive(false)
    }

    Connections {
        target: appCore;
        function onModuleSettingChanged(mid, key, value) {
            if (key === "enabled")
                appCore.scan_for_modules()
        }
        function onModulesLoaded(moduleData) {
            installedModuleRows = moduleData
            rebuildMenu()
            if (menuList.count > 0) {
                var restore = (navListState.currentIndex !== undefined) ? navListState.currentIndex : 0
                menuList.currentIndex = Math.min(restore, menuList.count - 1)
                menuList.positionViewAtIndex(menuList.currentIndex, ListView.Contain)
            }
        }
        function onTaterRecommendationsChanged() {
            var selectedId = selectedModule().id || ""
            rebuildMenu()
            if (selectedId !== "") {
                for (var i = 0; i < menuList.count; i++) {
                    if ((menuList.model[i].id || "") === selectedId) {
                        menuList.currentIndex = i
                        return
                    }
                }
            }
        }
    }

    RetroFrame {
        id: chrome
        home: true
        action: menuList.count ? "Open" : ""
        back: "Settings"
        xAction: appRoot.sectionInfo[3] || ""
    }

    // Empty state
    Column {
        anchors.centerIn: parent
        spacing: root.sh * 0.0333333 //16
        visible: menuList.count === 0
        Text {
            text: "No modules enabled"
            color: root.secondaryColor
            font.family: root.globalFont
            font.capitalization: Font.AllUppercase
            horizontalAlignment: Text.AlignHCenter
            anchors.horizontalCenter: parent.horizontalCenter
            font.pixelSize: root.uiFont(0.05) //24
        }
        Text {
            text: "Please enable one in settings"
            color: root.tertiaryColor
            font.family: root.globalFont
            font.capitalization: Font.AllUppercase
            horizontalAlignment: Text.AlignHCenter
            anchors.horizontalCenter: parent.horizontalCenter
            font.pixelSize: root.uiFont(0.0333333) //16
        }
    }

    SectionPanel {
        id: artPanel
        frame: chrome
        active: appRoot.sectionInfo.length > 0
        section: appRoot.sectionInfo[0] || "tube"
        heading: appRoot.sectionInfo[1] || ""
        summary: appRoot.sectionInfo[2] || ""
    }

    ListView {
        id: menuList
        objectName: "homeSections"
        onCurrentIndexChanged: warmArt.restart()
        model: []
        x: chrome.inset
        y: chrome.bodyTop
        width: artPanel.listWidth
        height: chrome.space
        clip: true
        focus: true

        delegate: RetroRow {
            selected: menuList.currentIndex === index
            arrow: true
            label: modelData.name
            symbol: (appRoot.sections[modelData.id] || ["list"])[0]
            height: chrome.wide ? chrome.space / 7 : chrome.row
            unit: chrome.unit * (chrome.wide ? 1.13 : 1)
            size: 4.66
        }

        Keys.onReturnPressed: appRoot.openSelected(false)
        Keys.onEnterPressed: appRoot.openSelected(false)
        Keys.onPressed: function(event) {
            if (event.key === Qt.Key_X && chrome.xAction) {
                event.accepted = true
                if (!event.isAutoRepeat) appRoot.openSelected(true)
            } else if (root.isBackKey(event.key)) {
                event.accepted = true
                appRoot.navigateTo("views/Settings.qml", {}, { currentIndex: menuList.currentIndex })
            }
        }
    }
}

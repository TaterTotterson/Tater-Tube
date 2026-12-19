import QtQuick
import Components

FocusScope {
    id: menuRoot

    property var navParams: ({})
    property var navListState: navParams.navListState || ({})

    signal navigateTo(string path, var params, var listState)
    signal goBack()

    property string youtubeModuleId: "com.240mp.youtube_playlist"
    property string vodModuleId: "com.240mp.emby_jellyfin"
    property var rows: []

    function commercialsEnabled() {
        var value = appCore.get_setting(youtubeModuleId, "tv_mode_commercials")
        if (value === undefined || value === null || value === "")
            return true
        return value === true || value === "ON" || value === "true" || value === "1"
    }

    function midrollCommercialsEnabled() {
        var value = appCore.get_setting(vodModuleId, "vod_midroll_commercials")
        return value === true || value === "ON" || value === "true" || value === "1"
    }

    function autoChannelsEnabled() {
        var value = appCore.get_setting(vodModuleId, "vod_auto_channels")
        if (value === undefined || value === null || value === "")
            return true
        return value === true || value === "ON" || value === "true" || value === "1"
    }

    function rebuildRows() {
        const selected = menuList.currentIndex
        rows = [
            { key: "start", title: "START TV MODE" },
            { key: "auto_channels", title: "AUTO CHANNELS", detail: autoChannelsEnabled() ? "ON" : "OFF" },
            { key: "commercials", title: "COMMERCIALS", detail: commercialsEnabled() ? "ON" : "OFF" },
            { key: "midroll", title: "MID-ROLL", detail: midrollCommercialsEnabled() ? "ON" : "OFF" },
            { key: "commercial_categories", title: "COMMERCIAL CATEGORIES" }
        ]
        if (selected >= 0) menuList.currentIndex = selected
    }

    function selectRow(index) {
        if (index < 0 || index >= rows.length)
            return
        var row = rows[index] || ({})
        if (row.key === "start") {
            navigateTo("VodTvMode.qml", {}, { currentIndex: menuList.currentIndex })
        } else if (row.key === "auto_channels") {
            appCore.save_setting(vodModuleId, "vod_auto_channels",
                                 autoChannelsEnabled() ? "OFF" : "ON")
            rebuildRows()
        } else if (row.key === "commercials") {
            appCore.save_setting(youtubeModuleId, "tv_mode_commercials",
                                 commercialsEnabled() ? "OFF" : "ON")
            rebuildRows()
        } else if (row.key === "midroll") {
            appCore.save_setting(vodModuleId, "vod_midroll_commercials",
                                 midrollCommercialsEnabled() ? "OFF" : "ON")
            rebuildRows()
        } else if (row.key === "commercial_categories") {
            navigateTo("../../../views/MultiSelectSettings.qml", {
                moduleId: youtubeModuleId,
                settingKey: "vod_commercial_categories",
                settingLabel: "VOD COMMERCIALS"
            }, { currentIndex: menuList.currentIndex })
        }
    }

    Component.onCompleted: {
        rebuildRows()
        var restore = (navListState.currentIndex !== undefined) ? navListState.currentIndex : 0
        menuList.currentIndex = Math.max(0, Math.min(restore, rows.length - 1))
    }

    focus: true

    StaticBackground {
        anchors.fill: parent
        themeName: root.currentTheme
        visible: root.staticBackgroundEnabled
        running: visible
    }

    Rectangle {
        anchors.fill: parent
        color: root.staticBackgroundEnabled ? "transparent" : root.surfaceColor
    }

    RetroFrame {
        id: chrome
        action: (rows[menuList.currentIndex] || {}).detail ? "Change" : "Open"
        title: moduleRoot.moduleName
        subtitle: "TV MODE"
    }
    ListView {
        id: menuList
        model: rows
        x: chrome.inset; y: chrome.bodyTop
        width: chrome.span; height: chrome.space
        clip: true
        focus: true

        Keys.onUpPressed: if (currentIndex > 0) currentIndex--
        Keys.onDownPressed: if (currentIndex < count - 1) currentIndex++
        Keys.onReturnPressed: menuRoot.selectRow(currentIndex)
        Keys.onEnterPressed: menuRoot.selectRow(currentIndex)
        Keys.onSpacePressed: menuRoot.selectRow(currentIndex)
        Keys.onPressed: function(event) {
            if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
                menuRoot.goBack()
                event.accepted = true
            }
        }

        delegate: RetroRow {
            band: index%2 === 0
            unit: chrome.unit; height: chrome.row
            selected: menuList.currentIndex === index
            symbol: "vod"
            label: modelData.title || ""
            detail: modelData.detail || ""
            arrow: !detail
        }
    }
}

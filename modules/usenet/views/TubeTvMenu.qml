import QtQuick
import Components

FocusScope {
    id: menuRoot

    property var navParams: ({})
    property var navListState: navParams.navListState || ({})

    signal navigateTo(string path, var params, var listState)
    signal goBack()

    property string tubeModuleId: "com.240mp.usenet"
    property var rows: []

    function settingEnabled(key, fallback) {
        var value = appCore.get_setting(tubeModuleId, key)
        if (value === undefined || value === null || value === "")
            return fallback
        return value === true || value === "ON" || value === "true" || value === "1"
    }

    function guideChannelEnabled() {
        return settingEnabled("tube_tv_guide_channel", true)
    }

    function teletextEnabled() {
        return settingEnabled("tube_tv_teletext", true)
    }

    function rebuildRows() {
        const selected = menuList.currentIndex
        rows = [
            { key: "start", title: "START TV MODE" },
            { key: "guide", title: "TATER GUIDE", detail: guideChannelEnabled() ? "ON" : "OFF" },
            { key: "teletext", title: "TATERTEXT", detail: teletextEnabled() ? "ON" : "OFF" }
        ]
        if (selected >= 0) menuList.currentIndex = selected
    }

    function selectRow(index) {
        if (index < 0 || index >= rows.length)
            return
        var row = rows[index] || ({})
        if (row.key === "start") {
            navigateTo("TubeTvMode.qml", {}, { currentIndex: menuList.currentIndex })
        } else if (row.key === "guide") {
            appCore.save_setting(tubeModuleId, "tube_tv_guide_channel",
                                 guideChannelEnabled() ? "OFF" : "ON")
            rebuildRows()
        } else if (row.key === "teletext") {
            appCore.save_setting(tubeModuleId, "tube_tv_teletext",
                                 teletextEnabled() ? "OFF" : "ON")
            rebuildRows()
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
        subtitle: "TUBE TV"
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
            symbol: "tube"
            label: modelData.title || ""
            detail: modelData.detail || ""
            arrow: !detail
        }
    }
}

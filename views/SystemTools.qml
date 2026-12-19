import QtQuick
import Components

FocusScope {
    id: page
    objectName: "systemToolsPage"
    signal goBack()
    signal navigateTo(string path, var params, var listState)
    property var navParams: ({})
    property var navListState: ({})
    property string section: navParams.section || "diagnostics"
    property var backend: systemToolsBackend
    property var rows: []
    property string message: ""
    property bool confirming: false
    property bool confirmClear: false
    property var limits: ["Auto (50%, max 128 GB)", "4 GB", "8 GB", "16 GB", "32 GB", "64 GB", "128 GB", "256 GB"]
    property string cacheLimit: appCore.get_setting("com.240mp.retro", "rom_cache_limit") || limits[0]
    focus: true

    function size(bytes) {
        if (bytes === undefined || bytes < 0) return "UNKNOWN"
        var units = ["B", "KB", "MB", "GB", "TB"], n = 0
        while (bytes >= 1024 && n < units.length - 1) { bytes /= 1024; n++ }
        return bytes.toFixed(n > 1 ? 1 : 0) + " " + units[n]
    }
    function binding(key, fallback) {
        var map = inputManager.getControllerMapping().bindings || {}
        return map[key] && map[key].label ? map[key].label : fallback
    }
    function rebuild() {
        var keep = list.currentIndex
        if (section === "diagnostics") {
            rows = [{ title: backend.checking ? "Checking connections…" : "Retry Connection Checks", detail: "Checks do not change your settings.", action: "retry" }].concat(backend.checks)
        } else if (section === "storage") {
            var s = backend.storage
            rows = [
                { title: "Downloaded Games", status: size(s.used), detail: (s.count || 0) + " tracked ROM files. Least recently played downloads are removed automatically when needed." },
                { title: "Download Cache Limit", status: cacheLimit, detail: "Left / Right to change. Effective limit: " + size(s.limit), action: "limit" },
                { title: "Free Space", status: size(s.free), detail: "Tater reserves " + size(s.reserve) + " for the system and other files." },
                { title: "Clear Downloaded Games", detail: "Removes cached ROM copies. Keeps saves, engines and the originals on your server.", action: "clear" },
                { title: "Refresh Storage", status: backend.storageBusy ? "WORKING" : "", action: "refresh" }
            ]
        } else {
            rows = [
                { title: "Navigate", status: "D-PAD / STICK", detail: "Move through menus. Use the triggers to page through lists when mapped." },
                { title: "Confirm / Back", status: binding("b", "ENTER") + " / " + binding("a", "ESC"), detail: "Open an item or return. Back from the home menu opens Settings." },
                { title: "Exit a Game / Cancel Download", status: binding("home", "HOME"), detail: "Return to Tater. Native ports may also offer their own exit menu." },
                { title: "Game Exit Fallback", detail: binding("up", "D-PAD UP") + " + " + binding("l", "L1") + " + " + binding("r", "R1") + " + " + binding("x", "TOP FACE") + " together." },
                { title: "Video and Music", detail: binding("start", "SPACE") + " pauses/resumes. " + binding("a", "ESC") + " returns. Confirm or the mapped Menu button opens playback controls where available." },
                { title: "Channels and Seeking", detail: "Live TV uses Up / Down to change channels. Other players use their on-screen controls for seeking and playlists." },
                { title: "Power", detail: root.handheldUi ? "Tap Power to sleep or wake. Hold Power for normal shutdown. Use Settings → System → Device Settings → Power to adjust dimming and sleep, or power off immediately." : "Use the app's power menu to shut down safely before disconnecting power. Device Power button behavior depends on your hardware." },
                { title: "Controller Profiles", detail: "Settings → Gamepad → Controller Setup keeps each controller's mapping. It covers Tater menus and RetroArch. Native ports and PC Link can have their own game controls." }
            ]
        }
        list.currentIndex = Math.max(0, Math.min(keep, rows.length - 1))
    }
    function refresh() {
        message = ""
        if (section === "diagnostics") backend.runDiagnostics(appCore.get_settings())
        else if (section === "storage") backend.refreshStorage(cacheLimit)
        rebuild()
    }
    function adjust(delta) {
        var row = rows[list.currentIndex]
        if (!row || row.action !== "limit" || backend.storageBusy) return
        var index = Math.max(0, limits.indexOf(cacheLimit))
        cacheLimit = limits[(index + delta + limits.length) % limits.length]
        appCore.save_setting("com.240mp.retro", "rom_cache_limit", cacheLimit)
        backend.refreshStorage(cacheLimit)
        rebuild()
    }
    function activate() {
        var row = rows[list.currentIndex]
        if (!row) return
        if (row.action === "retry" && !backend.checking) refresh()
        else if (row.action === "refresh" && !backend.storageBusy) refresh()
        else if (row.action === "limit") adjust(1)
        else if (row.action === "clear" && !backend.storageBusy) { confirmClear = false; confirming = true }
    }
    Component.onCompleted: refresh()
    Component.onDestruction: { if (section === "diagnostics" && backend) backend.cancelDiagnostics() }
    Connections {
        target: page.backend
        function onChecksChanged() { if (page.section === "diagnostics") page.rebuild() }
        function onStorageChanged() { if (page.section === "storage") page.rebuild() }
        function onStorageFinished(ok, text) { if (page.section === "storage") page.message = text }
    }
    AppBar {
        title: page.section === "storage" ? "Game Storage" : page.section === "guide" ? "Quick Controls Guide" : "Connection Checks"
        anchors.top: parent.top; anchors.topMargin: root.headerTop
        anchors.left: parent.left; anchors.leftMargin: root.headerLeft
    }
    ListView {
        id: list
        x: root.contentLeft; y: root.contentTop
        width: root.contentWidth; height: root.sh * 0.82 - y
        model: page.rows; clip: true; focus: true; spacing: root.sh * 0.012
        boundsBehavior: Flickable.StopAtBounds
        onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
        delegate: Rectangle {
            required property var modelData
            required property int index
            width: list.width; height: content.height + root.sh * 0.028
            color: list.currentIndex === index ? root.accentColor : "transparent"
            Column {
                id: content
                x: root.sw * 0.012; y: root.sh * 0.014; width: parent.width - x * 2
                spacing: root.sh * 0.006
                Text {
                    width: parent.width
                    text: modelData.title + (modelData.status ? "  ·  " + modelData.status : "")
                    color: list.currentIndex === index ? root.surfaceColor : root.primaryColor
                    font.family: root.globalFont; font.pixelSize: root.uiFont(0.036)
                    wrapMode: Text.WordWrap
                }
                Text {
                    width: parent.width; visible: text.length > 0; text: modelData.detail || ""
                    color: list.currentIndex === index ? root.surfaceColor : root.secondaryColor
                    font.family: root.globalFont; font.pixelSize: root.uiFont(0.026)
                    wrapMode: Text.WordWrap
                }
            }
        }
        Keys.onPressed: function(event) {
            if (page.confirming) {
                if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) page.confirmClear = !page.confirmClear
                else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                    page.confirming = false
                    if (page.confirmClear) page.backend.clearDownloads(page.cacheLimit)
                } else if (event.key === Qt.Key_Escape || event.key === Qt.Key_Back || event.key === Qt.Key_Backspace) page.confirming = false
                else return
            } else if (event.key === Qt.Key_Up) currentIndex = Math.max(0, currentIndex - 1)
            else if (event.key === Qt.Key_Down) currentIndex = Math.min(count - 1, currentIndex + 1)
            else if (event.key === Qt.Key_Left) page.adjust(-1)
            else if (event.key === Qt.Key_Right) page.adjust(1)
            else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) page.activate()
            else if (event.key === Qt.Key_Escape || event.key === Qt.Key_Back || event.key === Qt.Key_Backspace) page.goBack()
            else return
            event.accepted = true
        }
    }
    Text {
        x: root.contentLeft; y: root.sh * 0.85; width: root.contentWidth
        text: page.message || "UP / DOWN: BROWSE    CONFIRM: SELECT    BACK: RETURN"
        color: root.secondaryColor; font.family: root.globalFont; font.pixelSize: root.uiFont(0.025)
        wrapMode: Text.WordWrap
    }
    Rectangle {
        anchors.fill: parent; visible: page.confirming; color: "#f0101010"
        Text {
            anchors.centerIn: parent; width: parent.width * 0.85; horizontalAlignment: Text.AlignHCenter
            text: "CLEAR DOWNLOADED GAMES?\n\nYour saves and original ROMs will be kept. Downloads will be needed again.\n\n" + (page.confirmClear ? "CANCEL     [ CLEAR DOWNLOADS ]" : "[ CANCEL ]     CLEAR DOWNLOADS")
            color: "white"; font.family: root.globalFont; font.pixelSize: root.uiFont(0.038); wrapMode: Text.WordWrap
        }
    }
}

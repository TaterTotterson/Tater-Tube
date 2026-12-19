import QtQuick
import Components

FocusScope {
    id: page
    objectName: "deviceSettingsPage"
    signal goBack()
    signal setupFinished()
    signal navigateTo(string path, var params, var listState)
    property var navParams: ({})
    property var navListState: ({})
    property bool restoreListSelection: true
    readonly property bool networkSetup: navParams.networkSetup === true
    property var backend: deviceSettingsBackend
    property string section: navListState.section || navParams.section || "home"
    property var history: navListState.history || []
    property var rows: []
    property string message: ""
    property var networks: []
    property var bluetoothDevices: []
    property var selectedDevice: ({})
    property var zones: []
    property string zonePrefix: ""
    property string confirmation: ""
    property string confirmedAction: ""
    property int confirmationChoice: 0
    readonly property var state: backend ? backend.state : ({})
    readonly property bool busy: backend && backend.busy
    focus: true

    function item(key, title, value, kind) {
        return { key: key, title: title, value: value || "", kind: kind || "action" }
    }
    function onOff(value) { return value ? "ON" : "OFF" }
    function size(bytes) { return (Number(bytes || 0) / 1073741824).toFixed(1) + " GB" }
    function interval(seconds) {
        return seconds === 0 ? "OFF" : (seconds < 60 ? seconds + " SEC" : seconds / 60 + " MIN")
    }
    function rebuild() {
        var keep = restoreListSelection ? (navListState.currentIndex || 0) : list.currentIndex
        var data = state || ({})
        var wifi = data.wifi || ({})
        var bt = data.bluetooth || ({})
        var out = []
        if (section === "home") {
            out = [item("wifi", "Wi-Fi", wifi.address || "", "section"),
                   item("bluetooth", "Bluetooth", onOff(bt.powered), "section"),
                   item("display", "Display", "", "section"),
                   item("sound", "Sound", "", "section"),
                   item("power", "Power", data.battery && data.battery.percent >= 0 ? data.battery.percent + "%" : "", "section"),
                   item("time", "Time", "", "section"),
                   item("storage", "Storage", "", "section"),
                   item("ssh", "SSH Access", onOff(data.ssh_enabled), "section")]
            if (backend && backend.supervised && !root.recoveryScreen) out.push(item("recovery", "Tater Recovery"))
        } else if (section === "wifi") {
            out = [item("connection", wifi.ssid || "NOT CONNECTED", wifi.address || "", "info")]
            if (networkSetup && wifi.address) out.push(item("setup_continue", "Continue to Tater"))
            out.push(item("wifi_scan", "Find Networks"), item("wifi_hidden", "Add Hidden Network"))
            if (!networkSetup) out.push(item("wifi_boot", "Connect at Boot", onOff(wifi.boot), "toggle"))
            var saved = wifi.profiles || []
            for (var n = 0; n < saved.length; n++)
                out.push({ key: "saved_wifi", title: saved[n].ssid, value: "CONNECT", profile: saved[n].profile })
            if (!networkSetup) out.push(item("wifi_disconnect", "Disconnect"))
        } else if (section === "wifi_scan") {
            for (var w = 0; w < networks.length; w++)
                out.push({ key: "network", title: networks[w].ssid, value: networks[w].profile ? "SAVED" : "", network: networks[w] })
            if (!out.length) out.push(item("none", "No Networks Found", "", "info"))
            out.push(item("wifi_scan", "Scan Again"))
        } else if (section === "bluetooth") {
            out = [item("bluetooth_enabled", "Bluetooth", onOff(bt.powered), "toggle"),
                   item("bt_scan", "Find Devices"), item("bt_devices", "Known Devices")]
        } else if (section === "bt_devices") {
            for (var b = 0; b < bluetoothDevices.length; b++)
                out.push({ key: "bt_device", title: bluetoothDevices[b].name, value: "", device: bluetoothDevices[b] })
            if (!out.length) out.push(item("none", "No Devices Found", "", "info"))
            out.push(item("bt_scan", "Scan Again"))
        } else if (section === "bt_device") {
            out = [item("bt_pair", "Pair and Connect"), item("bt_connect", "Connect"),
                   item("bt_disconnect", "Disconnect"), item("bt_remove", "Forget Device")]
        } else if (section === "display") {
            out = [item("brightness", "Brightness", data.brightness + "%", "level"),
                   item("idle_display", "Dim After", interval(data.idle_display || 0), "duration")]
        } else if (section === "sound") {
            out = [item("volume", "Device Volume", data.volume + "%", "level"),
                   item("idle_mute", "Mute While Idle", onOff(data.idle_mute), "toggle")]
        } else if (section === "power") {
            var battery = data.battery || ({})
            out = [item("battery", "Battery", battery.percent >= 0 ? battery.percent + "%" + (battery.charging ? " CHARGING" : "") : "UNKNOWN", "info"),
                   item("idle_sleep", "Sleep After", interval(data.idle_sleep || 0), "duration"),
                   item("boot_recovery", "Startup Menu", data.boot_recovery ? "RECOVERY" : "TATER", "toggle"),
                   item("suspend", "Sleep Now"), item("restart", "Restart Tater"),
                   item("reboot", "Restart Handheld"), item("shutdown", "Power Off")]
        } else if (section === "time") {
            out = [item("clock", "Clock", data.clock || "", "info"),
                   item("time_zones", "Time Zone", data.timezone || "UTC"), item("set_clock", "Set Date and Time")]
        } else if (section === "zones") {
            for (var z = 0; z < zones.length; z++)
                out.push({ key: "zone", title: zones[z].name, value: zones[z].directory ? ">" : "", zone: zones[z] })
        } else if (section === "storage") {
            var storage = data.storage || []
            for (var s = 0; s < storage.length; s++) {
                var drive = storage[s]
                out.push(item("storage_" + s, drive.title,
                              drive.mounted ? size(drive.free) + " FREE" : "NOT MOUNTED", "info"))
                if (drive.mounted) out.push(item("storage_total_" + s, "Total Space", size(drive.total), "info"))
            }
            if (typeof appCore !== "undefined" && appCore) out.push(item("game_storage", "Downloaded Games", "OPEN"))
            out.push(item("refresh", "Refresh"))
        } else if (section === "ssh") {
            out = [item("ssh_enabled", "SSH Access", onOff(data.ssh_enabled), "toggle"),
                   item("address", "Address", wifi.address || "NOT CONNECTED", "info"),
                   item("port", "Port", String(data.ssh_port || 22), "info")]
        }
        rows = out
        list.currentIndex = Math.max(0, Math.min(keep, rows.length - 1))
        restoreListSelection = false
    }
    function open(next) {
        history.push({ section: section, index: list.currentIndex, zonePrefix: zonePrefix })
        section = next
        message = ""
        list.currentIndex = 0
        rebuild()
    }
    function back() {
        if (confirmation !== "") { confirmation = ""; return }
        if (!history.length) {
            if (networkSetup) message = "CONNECT TO WI-FI BEFORE CONTINUING"
            else goBack()
            return
        }
        var previous = history.pop()
        section = previous.section
        zonePrefix = previous.zonePrefix || ""
        list.currentIndex = previous.index
        message = ""
        rebuild()
        if (section === "zones") request("zones", { prefix: zonePrefix })
    }
    function request(operation, params) {
        if (!backend || busy) return
        message = operation === "wifi_connect" ? "CONNECTING..."
                : (operation === "wifi_scan" || operation === "bluetooth_devices" ? "SCANNING..." : "APPLYING...")
        backend.request(operation, params || ({}))
    }
    function edit(prompt, password, initial, accepted) {
        input.text = initial || ""
        root.openTaterKeyboard(input, prompt, password, function() {
            var value = input.text
            input.text = ""
            accepted(value)
            Qt.callLater(function() { list.forceActiveFocus() })
        }, function() { input.text = ""; list.forceActiveFocus() })
    }
    function connectNetwork(network) {
        if (network.profile && !networkSetup) { request("wifi_connect", { profile: network.profile }); return }
        edit(network.profile ? "WI-FI PASSWORD (EMPTY TO USE SAVED)" : "WI-FI PASSWORD (EMPTY FOR OPEN NETWORK)", true, "", function(value) {
            if (network.profile && !value) request("wifi_connect", { profile: network.profile })
            else request("wifi_connect", { ssid: network.ssid, password: value })
        })
    }
    function confirm(action, title) {
        confirmedAction = action
        confirmation = title
        confirmationChoice = 0
    }
    function adjust(row, direction) {
        if (!row || busy) return
        if (row.kind === "level") {
            var minimum = row.key === "brightness" ? 5 : 0
            request("set", { key: row.key, value: Math.max(minimum, Math.min(100, Number(state[row.key] || 0) + direction * 5)) })
        } else if (row.kind === "duration") {
            var values = [0, 30, 60, 120, 300, 600, 900, 1800, 3600]
            var at = values.indexOf(Number(state[row.key] || 0))
            at = Math.max(0, Math.min(values.length - 1, at + direction))
            request("set", { key: row.key, value: values[at] })
        } else if (row.kind === "toggle") activate(row)
    }
    function activate(row) {
        if (!row || busy || row.kind === "info") return
        if (row.key === "game_storage") {
            navigateTo("views/SystemTools.qml", { section: "storage" }, { section: section, currentIndex: list.currentIndex, history: history.slice(0) })
            return
        }
        if (row.kind === "section") { open(row.key); return }
        if (row.kind === "toggle") {
            var current = row.key === "wifi_boot" ? (state.wifi || {}).boot
                        : (row.key === "bluetooth_enabled" ? (state.bluetooth || {}).powered : state[row.key])
            request("set", { key: row.key, value: !current }); return
        }
        if (row.kind === "level" || row.kind === "duration") { adjust(row, 1); return }
        if (row.key === "wifi_scan") {
            if (section !== "wifi_scan") open("wifi_scan")
            request("wifi_scan")
        } else if (row.key === "wifi_hidden") {
            edit("WI-FI NETWORK NAME", false, "", function(name) { connectNetwork({ ssid: name }) })
        } else if (row.key === "network") connectNetwork(row.network)
        else if (row.key === "saved_wifi") connectNetwork({ ssid: row.title, profile: row.profile })
        else if (row.key === "setup_continue") request("wifi_setup_complete")
        else if (row.key === "wifi_disconnect") confirm("wifi_disconnect", "DISCONNECT WI-FI?")
        else if (row.key === "bt_scan" || row.key === "bt_devices") {
            if (section !== "bt_devices") open("bt_devices")
            request("bluetooth_devices", { scan: row.key === "bt_scan" })
        } else if (row.key === "bt_device") { selectedDevice = row.device; open("bt_device") }
        else if (row.key.indexOf("bt_") === 0) {
            if (row.key === "bt_remove") confirm("bt_remove", "FORGET THIS DEVICE?")
            else request("bluetooth_action", { action: row.key.slice(3), address: selectedDevice.address })
        } else if (row.key === "time_zones") { zonePrefix = ""; open("zones"); request("zones") }
        else if (row.key === "zone") {
            if (row.zone.directory) { open("zones"); zonePrefix = row.zone.zone; request("zones", { prefix: zonePrefix }) }
            else request("set_zone", { zone: row.zone.zone })
        } else if (row.key === "set_clock") {
            edit("DATE AND TIME: YYYY-MM-DD HH:MM", false, state.clock || "", function(value) { request("set_clock", { value: value }) })
        } else if (row.key === "refresh") request("status")
        else if (row.key === "suspend") confirm("suspend", "PUT THE HANDHELD TO SLEEP?")
        else if (row.key === "recovery") backend.sessionAction("recovery")
        else confirm(row.key, row.title.toUpperCase() + "?")
    }
    function acceptConfirmation() {
        var action = confirmedAction
        confirmation = ""
        if (action === "wifi_disconnect" || action === "suspend") request(action)
        else if (action === "bt_remove") request("bluetooth_action", { action: "remove", address: selectedDevice.address })
        else if (action === "reboot" && typeof appCore !== "undefined") restartScreen.present(true)
        else if (!backend.sessionAction(action)) message = "THIS ACTION IS UNAVAILABLE IN THIS SESSION"
    }

    StartupScreen {
        id: restartScreen
        onFinished: {
            if (!page.backend.sessionAction("reboot")) {
                page.message = "THIS ACTION IS UNAVAILABLE IN THIS SESSION"
                list.forceActiveFocus()
            }
        }
    }

    Component.onCompleted: { rebuild(); request("status") }
    Connections {
        target: page.backend
        function onStateChanged() { page.rebuild() }
        function onCompleted(operation, result) {
            if (!result.ok) { page.message = result.message || "COULD NOT APPLY CHANGE"; return }
            page.message = ""
            if (operation === "wifi_setup_complete") { page.setupFinished(); return }
            if (page.networkSetup && operation === "wifi_connect") {
                page.section = "wifi"
                page.history = []
            }
            if (page.networkSetup && operation === "status") list.currentIndex = 1
            if (operation === "wifi_scan") { page.networks = result.networks || []; page.rebuild() }
            else if (operation === "bluetooth_devices") { page.bluetoothDevices = result.devices || []; page.rebuild() }
            else if (operation === "zones") { page.zones = result.zones || []; page.rebuild() }
            else if (operation === "bluetooth_action") page.message = result.connected ? "CONNECTED" : "DONE"
            else if (operation === "set_zone") {
                while (page.history.length && page.history[page.history.length - 1].section === "zones") page.history.pop()
                if (page.history.length && page.history[page.history.length - 1].section === "time") page.history.pop()
                page.section = "time"
                page.backend.request("status", {})
            }
            else if (operation !== "status" && operation !== "set") page.backend.request("status", {})
            if (result.available === false) page.message = "DEVICE SETTINGS ARE UNAVAILABLE"
        }
    }
    Rectangle { anchors.fill: parent; color: root.surfaceColor }
    Text {
        x: root.contentLeft; y: root.headerTop
        width: root.contentWidth
        text: networkSetup ? "WELCOME TO TATER" : (section === "home" ? "DEVICE SETTINGS" : section.replace(/_/g, " ").toUpperCase())
        color: root.primaryColor; font.family: root.globalFont; font.pixelSize: root.uiFont(0.06)
        elide: Text.ElideRight
    }
    Text {
        visible: page.networkSetup
        x: root.contentLeft; y: root.sh * 0.135; width: root.contentWidth
        text: "Connect to Wi-Fi to finish setup.\nYour network will reconnect automatically at boot."
        color: root.secondaryColor; font.family: root.globalFont; font.pixelSize: root.uiFont(0.028)
        wrapMode: Text.WordWrap
    }
    TextInput { id: input; visible: false }
    ListView {
        id: list
        x: root.contentLeft; y: root.contentTop
        width: root.contentWidth; height: root.sh - y - root.sh * 0.15
        model: page.rows; clip: true; focus: true
        delegate: Rectangle {
            width: list.width; height: root.menuRowHeight
            color: list.currentIndex === index ? root.accentColor : "transparent"
            Text {
                anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter
                width: parent.width * 0.63; elide: Text.ElideRight
                text: modelData.title; color: list.currentIndex === index ? root.surfaceColor : root.primaryColor
                font.family: root.globalFont; font.pixelSize: root.uiFont(0.05)
            }
            Text {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                width: parent.width * 0.36; horizontalAlignment: Text.AlignRight; elide: Text.ElideRight
                text: modelData.value || ""; color: list.currentIndex === index ? root.surfaceColor : root.secondaryColor
                font.family: root.globalFont; font.pixelSize: root.uiFont(0.04)
            }
        }
        Keys.onPressed: function(event) {
            if (page.confirmation !== "") {
                if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) page.confirmationChoice = 1 - page.confirmationChoice
                else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                    if (page.confirmationChoice === 1) page.acceptConfirmation(); else page.confirmation = ""
                } else if (event.key === Qt.Key_Escape || event.key === Qt.Key_Back || event.key === Qt.Key_Backspace) page.confirmation = ""
            } else if (event.key === Qt.Key_Escape || event.key === Qt.Key_Back || event.key === Qt.Key_Backspace) page.back()
            else if (event.key === Qt.Key_Up) list.currentIndex = Math.max(0, list.currentIndex - 1)
            else if (event.key === Qt.Key_Down) list.currentIndex = Math.min(list.count - 1, list.currentIndex + 1)
            else if (event.key === Qt.Key_Left) page.adjust(page.rows[list.currentIndex], -1)
            else if (event.key === Qt.Key_Right) page.adjust(page.rows[list.currentIndex], 1)
            else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) page.activate(page.rows[list.currentIndex])
            else return
            event.accepted = true
        }
    }
    Text {
        x: root.contentLeft; y: root.sh * 0.87; width: root.contentWidth
        text: page.message || (page.busy ? "WORKING..." : "A: SELECT   LEFT / RIGHT: CHANGE   B: BACK")
        color: root.secondaryColor; font.family: root.globalFont; font.pixelSize: root.uiFont(0.028)
        wrapMode: Text.WordWrap
    }
    Rectangle {
        anchors.fill: parent; visible: page.confirmation !== ""; color: "#ee101010"; z: 20
        Text {
            anchors.centerIn: parent; width: parent.width * 0.88; horizontalAlignment: Text.AlignHCenter
            text: page.confirmation + "\n\n" + (page.confirmationChoice === 0 ? "[ CANCEL ]    CONTINUE" : "CANCEL    [ CONTINUE ]")
            color: "white"; font.family: root.globalFont; font.pixelSize: root.uiFont(0.045); wrapMode: Text.WordWrap
        }
    }
}

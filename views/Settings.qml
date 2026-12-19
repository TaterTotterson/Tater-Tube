import QtQuick
import Components
import "FeatureMenu.js" as Features

FocusScope {
    id: settingsRoot

    signal navigateTo(string path, var params, var listState)
    signal goBack()

    property var navParams: ({})
    property var navListState: ({})

    property var appSettings: ({})
    property var installedModules: []
    property var featureValues: ({})

    // Flat model: mix of section headers and rows
    property var settingsItems: []

    property bool updateOverlayVisible: false
    property bool updateBusy: false
    property int updateChoiceIndex: 0
    property string updateMessage: ""
    property string updateDetail: ""
    property real updatePercent: -1
    property var updateOptions: []
    property var sshInfo: ({})
    property var bluetoothInfo: ({})
    property var bluetoothDevices: []
    property var argonFanInfo: ({})
    property bool bluetoothScanning: false
    property bool bluetoothBusy: false
    property int bluetoothPendingIndex: -1
    property string bluetoothPendingMode: ""
    property string bluetoothStatusMessage: ""
    property string settingsMode: "main"
    property string activeSection: ""
    property int mainSettingsIndex: 0
    property var sectionSettingsIndexes: ({})

    function hourOptions() {
        var opts = []
        for (var i = 1; i <= 12; i++) opts.push("" + i)
        return opts
    }

    function minuteOptions() {
        var opts = []
        for (var i = 0; i < 60; i++) opts.push(i < 10 ? "0" + i : "" + i)
        return opts
    }

    function buildModel() {
        var restoreSection = navListState.sectionKey || ""
        var restoreIndex = navListState.currentIndex !== undefined ? navListState.currentIndex : -1
        navListState = ({})

        if (restoreSection.length > 0) {
            buildSectionModel(restoreSection, restoreIndex)
            return
        }

        buildMainMenu(restoreIndex)
    }

    function refreshSettingsContext() {
        var cfg = appCore.get_settings()
        appSettings = cfg.app || {}
        featureValues = cfg.modules || {}
        installedModules = appCore.get_installed_modules()
    }

    function buildMainMenu(preferredIndex) {
        settingsMode = "main"
        activeSection = ""
        refreshSettingsContext()
        var items = []

        var server = featureValues["com.240mp.usenet"] || {}
        items.push({ type: "action", action: "server", label: "Tater Tube Server",
                     value: server.tater_server_url && server.tater_server_token ? "PAIRED" : "SET UP" })
        items.push({ type: "settings_category", label: "Appearance", sectionKey: "appearance" })
        items.push({ type: "settings_category", label: "Menu Sounds", sectionKey: "menu_sounds" })
        items.push({ type: "settings_category", label: "Features", sectionKey: "features" })
        items.push({ type: "settings_category", label: "Tater Bumpers", sectionKey: "tater_bumpers" })
        items.push({ type: "settings_category", label: "Gamepad", sectionKey: "bluetooth" })
        items.push({ type: "settings_category", label: "System", sectionKey: "system" })

        settingsItems = items
        selectSettingsIndex(preferredIndex >= 0 ? preferredIndex : mainSettingsIndex)
    }

    function sectionTitle(sectionKey) {
        if (sectionKey === "appearance") return "Appearance"
        if (sectionKey === "menu_sounds") return "Menu Sounds"
        if (sectionKey === "system") return "System"
        if (sectionKey === "features") return "Features"
        if (sectionKey === "tater_bumpers") return "Tater Bumpers"
        if (sectionKey === "bluetooth") return "Gamepad"
        return "Settings"
    }

    function buildSectionModel(sectionKey, preferredIndex) {
        settingsMode = "section"
        activeSection = sectionKey
        refreshSettingsContext()

        var items = []
        if (sectionKey !== "features")
            items.push({ type: "section", label: sectionTitle(sectionKey) + ":" })

        if (sectionKey === "appearance") {
            buildAppearanceItems(items)
        } else if (sectionKey === "menu_sounds") {
            buildMenuSoundItems(items)
        } else if (sectionKey === "system") {
            buildSystemItems(items)
        } else if (sectionKey === "features") {
            buildFeatureItems(items)
        } else if (sectionKey === "tater_bumpers") {
            buildTaterBumperItems(items)
        } else if (sectionKey === "bluetooth") {
            buildBluetoothItems(items)
        }

        settingsItems = items
        var savedIndex = sectionSettingsIndexes[sectionKey]
        selectSettingsIndex(preferredIndex >= 0 ? preferredIndex : (savedIndex === undefined ? 0 : savedIndex))
    }

    function buildAppearanceItems(items) {
        var colorOpts = [
            "Off Air", "TaterVision '87", "Broadcast Test", "Cable After Midnight",
            "Public Access", "Woodgrain Console", "Tater Satellite", "Haunted Tape",
            "Saturday Morning", "Video 1", "Late Night", "Synthwave", "Terminal",
            "T-120", "Amber", "Kinescope"
        ]
        var custom = appCore.getCustomColorScheme()
        if (Object.keys(custom).length === 5) colorOpts.push("Custom")
        items.push({
            type: "list_single",
            key: "color_scheme",
            label: "Theme",
            options: colorOpts,
            value: appSettings["color_scheme"] || "Off Air",
            moduleId: ""
        })
        if ((appSettings["color_scheme"] || "Off Air") === "Off Air") {
            items.push({
                type: "list_single",
                key: "off_air_highlight_color",
                label: "Highlight Color",
                options: ["Orange","Cyan","Green","Magenta","Red","Blue","Amber","White"],
                value: appSettings["off_air_highlight_color"] || "Orange",
                moduleId: ""
            })
        }
        if (root.themeLightingAvailable) {
            var lighting = appSettings["theme_lighting_enabled"]
            var lightingEnabled = !(lighting === false || lighting === 0 || lighting === "0"
                || String(lighting).toLowerCase() === "off" || String(lighting).toLowerCase() === "false")
            items.push({
                type: "toggle", key: "theme_lighting_enabled", label: "Theme Lighting",
                value: lightingEnabled ? "ON" : "OFF", enabled: lightingEnabled, moduleId: ""
            })
            if (!lightingEnabled) return
            items.push({
                type: "list_single", key: "theme_lighting_brightness", label: "LED Brightness",
                options: ["10%", "20%", "30%", "40%", "50%", "60%", "70%", "80%", "90%", "100%"],
                value: root.clampInt(appSettings["theme_lighting_brightness"], 10, 100, 30) + "%",
                moduleId: ""
            })
            var pulse = Features.isOn(appSettings.music_pulse_enabled, true)
            items.push({
                type: "toggle", key: "music_pulse_enabled", label: "Music Pulse",
                value: pulse ? "ON" : "OFF", enabled: pulse, moduleId: ""
            })
        }
    }

    function buildMenuSoundItems(items) {
        var enabledValue = appSettings["menu_sounds_enabled"]
        var enabled = enabledValue === undefined || enabledValue === null || enabledValue === ""
            ? true
            : !(enabledValue === false || enabledValue === 0 || enabledValue === "0"
                || String(enabledValue).trim().toLowerCase() === "off"
                || String(enabledValue).trim().toLowerCase() === "false")
        items.push({
            type: "toggle",
            key: "menu_sounds_enabled",
            label: "Menu Sounds",
            value: enabled ? "ON" : "OFF",
            enabled: enabled,
            moduleId: ""
        })
        items.push({
            type: "list_single",
            key: "menu_sound_pack",
            label: "Sound Pack",
            options: appCore.menuSoundPacks,
            value: appCore.menuSoundPack(),
            moduleId: ""
        })
        if (enabled) {
            var dialup = Features.isOn(appSettings.rom_dialup_sound, false)
            items.push({
                type: "toggle", key: "rom_dialup_sound", label: "ROM Download Dial-Up",
                value: dialup ? "ON" : "OFF", enabled: dialup, moduleId: ""
            })
        }
    }

    function buildSystemItems(items) {
        items.push({
            type: "list_single",
            key: "sleep_timer_mode",
            label: "Sleep Timer",
            options: ["Off","30 Min","60 Min","90 Min"],
            value: root.sleepTimerMode || "Off",
            moduleId: ""
        })

        var clockParts = root.vcrClockParts()
        items.push({
            type: "clock_part",
            part: "hour",
            label: "Clock Hour",
            options: hourOptions(),
            value: "" + clockParts.hour
        })
        items.push({
            type: "clock_part",
            part: "minute",
            label: "Clock Minute",
            options: minuteOptions(),
            value: clockParts.minute < 10 ? "0" + clockParts.minute : "" + clockParts.minute
        })
        items.push({
            type: "clock_part",
            part: "period",
            label: "Clock AM/PM",
            options: ["AM","PM"],
            value: clockParts.period
        })

        if (!appCore.handheldBuild && !appCore.steamBuild) {
            var ssh = settingsRoot.refreshSshInfo()
            items.push({
                type: "ssh_toggle",
                label: "SSH Access",
                value: settingsRoot.sshRowValue(ssh),
                available: !!ssh.available,
                enabled: !!ssh.enabled
            })

            var fan = settingsRoot.refreshArgonFanInfo()
            items.push({
                type: "argon_fan",
                label: "Argon Fan",
                value: settingsRoot.argonFanRowValue(fan),
                available: !!fan.available,
                options: ["AUTO","OFF","25%","50%","75%","100%"]
            })
        }
        if (appCore.handheldBuild)
            items.push({ type: "action", action: "device_settings",
                         label: "Device Settings", value: "OPEN" })
        items.push({ type: "action", action: "connection_checks", label: "Connection Checks", value: "OPEN" })
        items.push({ type: "action", action: "game_storage", label: "Game Storage", value: "OPEN" })
        items.push({ type: "action", action: "controls_guide", label: "Quick Controls Guide", value: "OPEN" })
        items.push({ type: "action", action: "check_updates", label: "Check For Updates", value: root.appVersion })
    }

    function buildFeatureItems(items) {
        for (var i = 0; i < installedModules.length; ++i) {
            var m = installedModules[i]
            if (!m.has_settings) continue
            var toggle = appCore.get_module_settings_schema(m.id).find(function(item) {
                return item.key === "enabled" && item.type === "toggle"
            })
            var value = toggle ? Features.isOn((featureValues[m.id] || {}).enabled, toggle.default) : false
            items.push({type: "submenu", label: m.name, moduleId: m.id,
                        canToggle: !!toggle, value: toggle ? (value ? "ON" : "OFF") : ""})
        }
        if (items.length === 0)
            items.push({type: "status", label: "No feature settings", value: ""})
    }

    function bumperSettingEnabled(key) {
        var raw = appSettings[key]
        return !(raw === false || raw === 0 || raw === "0" ||
                 String(raw || "").trim().toLowerCase() === "off" ||
                 String(raw || "").trim().toLowerCase() === "false")
    }

    function addBumperToggle(items, key, label) {
        var enabled = bumperSettingEnabled(key)
        items.push({
            type: "toggle",
            key: key,
            label: label,
            value: enabled ? "ON" : "OFF",
            enabled: enabled,
            moduleId: ""
        })
    }

    function buildTaterBumperItems(items) {
        items.push({ type: "section", label: "Live TV:" })
        addBumperToggle(items, "tater_bumpers_live_tv", "Live TV Breaks")

        items.push({ type: "section", label: "The Tube:" })
        addBumperToggle(items, "tater_bumpers_local_movies", "Before Movies")
        addBumperToggle(items, "tater_bumpers_local_series", "Between Episodes")

        items.push({ type: "section", label: "Public Access:" })
        addBumperToggle(items, "tater_bumpers_public_access_series", "Between Videos")

        items.push({ type: "section", label: "NZB Streaming:" })
        addBumperToggle(items, "tater_bumpers_nzb_movies", "While Movie Buffers")
    }

    function buildBluetoothItems(items) {
        if (appCore.handheldBuild) {
            items.push({ type: "action", action: "device_bluetooth", label: "Bluetooth Devices", value: "OPEN" })
            items.push({ type: "action", action: "map_controller", label: "Controller Setup",
                         value: inputManager.gamepadConnected ? "READY" : "NO PAD" })
            return
        }
        if (appCore.steamBuild) {
            items.push({ type: "action", action: "map_controller", label: "Controller Setup",
                         value: inputManager.gamepadConnected ? "READY" : "NO PAD" })
            return
        }
        var bt = settingsRoot.refreshBluetoothInfo()
        var knownDevices = []
        var devices = bt.devices || []
        for (var d = 0; d < devices.length; d++) {
            var device = devices[d]
            if (device.connected || device.paired)
                knownDevices.push(device)
        }

        items.push({
            type: "bluetooth_toggle",
            label: "Gamepad",
            value: settingsRoot.bluetoothRowValue(bt),
            available: !!bt.available,
            enabled: !!bt.enabled,
            powered: !!bt.powered
        })
        if (bluetoothStatusMessage.length > 0)
            items.push({ type: "status", label: bluetoothStatusMessage, value: bluetoothBusy ? "..." : "" })
        items.push({ type: "section", label: "Paired Controllers:" })
        if (knownDevices.length === 0) {
            items.push({ type: "status", label: "No Paired Controllers", value: "" })
        } else {
            for (var k = 0; k < knownDevices.length; k++) {
                var known = knownDevices[k]
                items.push({
                    type: "bluetooth_known",
                    label: settingsRoot.bluetoothDeviceName(known),
                    value: settingsRoot.bluetoothActionValue(known),
                    address: known.address || "",
                    connected: !!known.connected,
                    paired: !!known.paired,
                    trusted: !!known.trusted
                })
                items.push({
                    type: "bluetooth_forget",
                    label: "Remove " + settingsRoot.bluetoothDeviceName(known),
                    value: "",
                    address: known.address || ""
                })
            }
        }
        items.push({
            type: "action",
            action: "scan_bluetooth",
            label: "Scan Controllers",
            value: (bluetoothScanning || bluetoothBusy) ? "..." : (bt.available ? "OK" : "N/A")
        })
        items.push({
            type: "action",
            action: "map_controller",
            label: "Controller Setup",
            value: inputManager.gamepadConnected ? "READY" : "NO PAD"
        })
    }

    function sshRowValue(info) {
        if (!info || !info.available) return "N/A"
        return info.enabled ? "On" : "Off"
    }

    function refreshSshInfo() {
        sshInfo = appCore.getSshInfo()
        return sshInfo
    }

    function argonFanRowValue(info) {
        if (!info || !info.available) return "N/A"
        return info.display || "Auto"
    }

    function refreshArgonFanInfo() {
        argonFanInfo = appCore.getArgonFanInfo()
        return argonFanInfo
    }

    function bluetoothRowValue(info) {
        if (!info || !info.available) return "N/A"
        if (info.active && info.powered) return "On"
        return info.enabled ? "On" : "Off"
    }

    function refreshBluetoothInfo() {
        bluetoothInfo = appCore.getBluetoothInfo()
        return bluetoothInfo
    }

    function bluetoothDeviceName(device) {
        var name = (device && device.name) ? device.name : ((device && device.address) ? device.address : "Controller")
        name = ("" + name).trim()
        if (name.length > 18)
            return name.slice(0, 15) + "..."
        return name
    }

    function bluetoothActionValue(device) {
        if (!device) return ""
        if (device.connected) return "CONNECTED"
        if (device.paired) return "CONNECT"
        if (device.trusted) return "PAIR AGAIN"
        return "PAIR"
    }

    function isSelectableRow(row) {
        return row && row.type !== "section" && row.type !== "status"
    }

    function selectSettingsIndex(preferredIndex) {
        var idx = preferredIndex
        if (idx >= 0 && idx < settingsItems.length && isSelectableRow(settingsItems[idx])) {
            settingsList.currentIndex = idx
        } else {
            settingsList.currentIndex = settingsItems.length > 0 ? 0 : -1
            for (var i = 0; i < settingsItems.length; i++) {
                if (isSelectableRow(settingsItems[i])) {
                    settingsList.currentIndex = i
                    break
                }
            }
        }
        if (settingsList.currentIndex >= 0)
            settingsList.positionViewAtIndex(settingsList.currentIndex, ListView.Contain)
    }

    function rememberSettingsIndex(rowIndex) {
        if (settingsMode === "main") {
            mainSettingsIndex = rowIndex
        } else if (settingsMode === "section" && activeSection.length > 0) {
            var saved = Object.assign({}, sectionSettingsIndexes)
            saved[activeSection] = rowIndex
            sectionSettingsIndexes = saved
        }
    }

    function openSettingsSection(sectionKey, rowIndex) {
        mainSettingsIndex = rowIndex
        var savedIndex = sectionSettingsIndexes[sectionKey]
        buildSectionModel(sectionKey, savedIndex === undefined ? 0 : savedIndex)
    }

    function returnToSectionSettings() {
        if (activeSection.length > 0)
            buildSectionModel(activeSection, sectionSettingsIndexes[activeSection] || 0)
        else
            buildMainMenu(mainSettingsIndex)
        settingsList.forceActiveFocus()
    }

    function replaceSettingsRow(rowIndex, values) {
        var updated = settingsItems.slice()
        updated[rowIndex] = Object.assign({}, updated[rowIndex], values)
        var savedIndex = settingsList.currentIndex
        settingsItems = updated
        settingsList.currentIndex = savedIndex
    }

    function buildBluetoothScanModel(message, preferredIndex) {
        settingsMode = "bluetooth_scan"
        activeSection = "bluetooth"
        var items = []
        items.push({ type: "section", label: "Gamepad Scan:" })

        if (bluetoothScanning || bluetoothBusy) {
            items.push({
                type: "status",
                label: bluetoothStatusMessage.length > 0 ? bluetoothStatusMessage : "Scanning Controllers",
                value: "..."
            })
        } else {
            if (message && message.length > 0)
                items.push({ type: "status", label: message, value: "" })

            for (var b = 0; b < bluetoothDevices.length; b++) {
                var device = bluetoothDevices[b]
                items.push({
                    type: "bluetooth_device",
                    label: settingsRoot.bluetoothDeviceName(device),
                    value: settingsRoot.bluetoothActionValue(device),
                    address: device.address || "",
                    connected: !!device.connected,
                    paired: !!device.paired,
                    trusted: !!device.trusted
                })
                if (device.paired || device.trusted || device.connected) {
                    items.push({
                        type: "bluetooth_forget",
                        label: "Forget " + settingsRoot.bluetoothDeviceName(device),
                        value: "",
                        address: device.address || ""
                    })
                }
            }

            items.push({
                type: "action",
                action: "scan_bluetooth",
                label: bluetoothDevices.length > 0 ? "Scan Again" : "Scan Controllers",
                value: "OK"
            })
        }

        settingsItems = items
        selectSettingsIndex(preferredIndex === undefined ? 0 : preferredIndex)
    }

    function returnToMainSettings() {
        buildMainMenu(mainSettingsIndex)
        settingsList.forceActiveFocus()
    }

    function setSshEnabled(rowIndex, enabled) {
        var row = settingsItems[rowIndex]
        if (!row || !row.available) return

        replaceSettingsRow(rowIndex, { value: "..." })
        var result = appCore.setSshEnabled(enabled)
        sshInfo = result
        replaceSettingsRow(rowIndex, {
            value: settingsRoot.sshRowValue(result),
            available: !!result.available,
            enabled: !!result.enabled
        })
    }

    function setBluetoothEnabled(rowIndex, enabled) {
        var row = settingsItems[rowIndex]
        if (!row || !row.available) return

        replaceSettingsRow(rowIndex, { value: "..." })
        var result = appCore.setBluetoothEnabled(enabled)
        bluetoothInfo = result
        replaceSettingsRow(rowIndex, {
            value: settingsRoot.bluetoothRowValue(result),
            available: !!result.available,
            enabled: !!result.enabled,
            powered: !!result.powered
        })
    }

    function setArgonFanMode(rowIndex, mode) {
        var row = settingsItems[rowIndex]
        if (!row || !row.available) return

        replaceSettingsRow(rowIndex, { value: "..." })
        var result = appCore.setArgonFanMode(mode)
        argonFanInfo = result
        replaceSettingsRow(rowIndex, {
            value: settingsRoot.argonFanRowValue(result),
            available: !!result.available
        })
    }

    function scanBluetooth(rowIndex) {
        if (bluetoothScanning || bluetoothBusy) return

        rememberSettingsIndex(rowIndex)
        settingsMode = "bluetooth_scan"
        activeSection = "bluetooth"
        bluetoothScanning = true
        bluetoothStatusMessage = "Scanning Controllers"
        bluetoothDevices = []
        buildBluetoothScanModel("", 0)
        appCore.scanBluetoothDevicesAsync()
    }

    function finishBluetoothScan(result) {
        bluetoothScanning = false
        bluetoothStatusMessage = ""
        bluetoothInfo = result
        bluetoothDevices = result.devices || []
        if (settingsMode === "bluetooth_scan") {
            buildBluetoothScanModel(result.message || "NO CONTROLLERS FOUND.", 1)
        } else {
            buildModel()
        }
    }

    function beginBluetoothAction(rowIndex, message) {
        bluetoothBusy = true
        bluetoothPendingIndex = rowIndex
        bluetoothPendingMode = settingsMode
        bluetoothStatusMessage = message
        replaceSettingsRow(rowIndex, { value: "..." })
    }

    function finishBluetoothAction(action, result) {
        bluetoothBusy = false
        bluetoothInfo = result
        bluetoothDevices = result.devices || bluetoothDevices
        bluetoothStatusMessage = result.message || ""

        var rowIndex = bluetoothPendingIndex >= 0 ? bluetoothPendingIndex : 1
        var wasScan = bluetoothPendingMode === "bluetooth_scan" || settingsMode === "bluetooth_scan"
        bluetoothPendingIndex = -1
        bluetoothPendingMode = ""

        if (wasScan)
            buildBluetoothScanModel(bluetoothStatusMessage, rowIndex)
        else
            buildSectionModel("bluetooth", rowIndex)
        selectSettingsIndex(rowIndex)
    }

    function pairBluetooth(rowIndex, row) {
        if (bluetoothBusy || bluetoothScanning || !row || !row.address) return

        beginBluetoothAction(rowIndex, "Pairing Controller")
        appCore.pairBluetoothDeviceAsync(row.address)
    }

    function connectBluetooth(rowIndex, row) {
        if (bluetoothBusy || bluetoothScanning || !row || !row.address) return

        if (row.connected) {
            if (settingsMode === "bluetooth_scan")
                buildBluetoothScanModel("CONTROLLER CONNECTED.", rowIndex)
            else
                buildSectionModel("bluetooth", rowIndex)
            selectSettingsIndex(rowIndex)
            return
        }

        beginBluetoothAction(rowIndex, "Connecting Controller")
        appCore.connectBluetoothDeviceAsync(row.address)
    }

    function activateBluetoothDevice(rowIndex, row) {
        if (!row || !row.address) return

        if (row.paired || row.connected) {
            connectBluetooth(rowIndex, row)
            return
        }

        pairBluetooth(rowIndex, row)
    }

    function forgetBluetooth(rowIndex, row) {
        if (bluetoothBusy || bluetoothScanning || !row || !row.address) return

        beginBluetoothAction(rowIndex, "Removing Controller")
        appCore.forgetBluetoothDeviceAsync(row.address)
    }

    function setListSingleValue(rowIndex, row, newVal) {
        if (row.type === "clock_part") {
            setClockPartValue(rowIndex, row, newVal)
            return
        }

        if (row.type === "argon_fan") {
            setArgonFanMode(rowIndex, newVal)
            return
        }

        var updated = settingsItems.slice()
        updated[rowIndex] = Object.assign({}, row, { value: newVal })
        var savedIndex = rowIndex
        settingsItems = updated
        settingsList.currentIndex = savedIndex
        if (row.moduleId === "" && row.key === "sleep_timer_mode")
            root.setSleepTimerMode(newVal)
        else
            appCore.save_setting(row.moduleId, row.key, newVal)

        if (row.moduleId === "" && row.key === "color_scheme") {
            buildSectionModel("appearance", rowIndex)
            selectSettingsIndex(rowIndex)
        }
    }

    function setToggleValue(rowIndex, row, enabled) {
        if (!row || row.type !== "toggle") return

        replaceSettingsRow(rowIndex, {
            value: enabled ? "ON" : "OFF",
            enabled: enabled
        })
        appCore.save_setting(row.moduleId || "", row.key, enabled)
        if (row.key === "theme_lighting_enabled") {
            buildSectionModel("appearance", rowIndex)
            selectSettingsIndex(rowIndex)
        }
    }

    function setClockPartValue(rowIndex, row, newVal) {
        var parts = root.vcrClockParts()
        var hour = row.part === "hour" ? parseInt(newVal) : parts.hour
        var minute = row.part === "minute" ? parseInt(newVal) : parts.minute
        var period = row.part === "period" ? newVal : parts.period
        root.setVcrClock(hour, minute, period)
        buildSectionModel("system", rowIndex)
        settingsList.currentIndex = rowIndex
        settingsList.positionViewAtIndex(settingsList.currentIndex, ListView.Contain)
    }

    function firstSelectableAfter(idx) {
        for (var i = idx + 1; i < settingsItems.length; i++) {
            if (isSelectableRow(settingsItems[i])) return i
        }
        return settingsList.currentIndex
    }

    function firstSelectableBefore(idx) {
        for (var i = idx - 1; i >= 0; i--) {
            if (isSelectableRow(settingsItems[i])) return i
        }
        return settingsList.currentIndex
    }

    function beginUpdateCheck() {
        updatePercent = -1
        updateBusy = true
        updateChoiceIndex = 0
        updateMessage = "CHECKING FOR UPDATES..."
        updateDetail = "CURRENT " + root.appVersion
        updateOptions = []
        updateOverlayVisible = true
        appCore.checkForUpdates()
    }

    function handleUpdateCheckResult(result) {
        updateBusy = false
        var status = result.status || "error"
        var currentVersion = result.currentVersion || root.appVersion
        var latestVersion = result.latestVersion || ""
        updateMessage = result.message || "UPDATE CHECK FAILED."
        updateDetail = latestVersion.length > 0
            ? "CURRENT " + currentVersion + "  LATEST " + latestVersion
            : "CURRENT " + currentVersion
        if (result.currentRevision !== undefined)
            updateDetail = "CURRENT " + currentVersion + " / " + result.currentRevision
                    + (latestVersion.length > 0 ? "    LATEST " + latestVersion + " / " + (result.latestRevision || 0) : "")

        if (status === "available" && result.canInstall) {
            updateOptions = [
                { label: "Install Update", action: "install" },
                { label: "Cancel", action: "cancel" }
            ]
        } else {
            if (status === "available" && !result.canInstall)
                updateMessage = updateMessage + (appCore.handheldBuild ? " OTA SETUP IS REQUIRED." : appCore.steamBuild ? " RUN THE DESKTOP INSTALLER." : " INSTALL FROM THE PI IMAGE.")
            updateOptions = [{ label: "OK", action: "cancel" }]
        }
        updateChoiceIndex = 0
    }

    function handleUpdateInstallResult(result) {
        if ((result.status || "") === "started") {
            updateBusy = true
            updateMessage = result.message || "INSTALLING UPDATE. TATER TUBE WILL RESTART."
            updateDetail = appCore.handheldBuild ? "KEEP POWER CONNECTED" : appCore.steamBuild ? "KEEP TATER TUBE OPEN" : "SWITCHING TO UPDATE PROGRESS"
            updateOptions = []
        } else {
            updateBusy = false
            updateMessage = result.message || "COULD NOT START UPDATE."
            updateDetail = "CURRENT " + root.appVersion
            updateOptions = [{ label: "OK", action: "cancel" }]
            updateChoiceIndex = 0
        }
    }

    function closeUpdateOverlay() {
        updateOverlayVisible = false
        updateBusy = false
        updateOptions = []
        settingsList.forceActiveFocus()
    }

    Component.onCompleted: buildModel()

    Connections {
        target: appCore
        function onUpdateCheckFinished(result) {
            settingsRoot.handleUpdateCheckResult(result)
        }
        function onUpdateInstallFinished(result) {
            settingsRoot.handleUpdateInstallResult(result)
        }
        function onUpdateInstallProgress(state) {
            updateOverlayVisible = true
            updateBusy = true
            updateMessage = state.message || "UPDATING TATER"
            updateDetail = state.detail || "KEEP POWER CONNECTED"
            updatePercent = state.percent === undefined ? -1 : state.percent
        }
        function onBluetoothScanFinished(result) {
            settingsRoot.finishBluetoothScan(result)
        }
        function onBluetoothActionFinished(action, result) {
            settingsRoot.finishBluetoothAction(action, result)
        }
        function onAppSettingChanged(key, value) {
            if (updateOverlayVisible || bluetoothScanning || bluetoothBusy)
                return
            if (settingsMode === "section")
                buildSectionModel(activeSection, settingsList.currentIndex)
            else if (settingsMode === "main")
                buildMainMenu(settingsList.currentIndex)
        }
        function onModuleSettingChanged(mid, key, value) {
            if (updateOverlayVisible || bluetoothScanning || bluetoothBusy)
                return
            if (settingsMode === "section" && activeSection === "features")
                buildSectionModel(activeSection, settingsList.currentIndex)
        }
    }

    // Header
    RetroFrame {
        id: chrome
        title: "Settings"
        subtitle: settingsMode === "bluetooth_scan" ? "Gamepad Scan"
                  : settingsMode === "section" ? sectionTitle(activeSection) : root.appVersion
        readonly property var choice: settingsItems[settingsList.currentIndex] || ({})
        action: choice.canToggle ? "Settings" : choice.type === "toggle" ? "Change" : "Select"
        extraAction: choice.canToggle ? "On/Off" : ["list_single","clock_part","argon_fan"].includes(choice.type) ? "Change" : ""
    }

    ListView {
        id: settingsList
        model: settingsItems
        x: chrome.inset; y: chrome.bodyTop
        width: chrome.span; height: chrome.space
        clip: true
        focus: true

        Keys.onUpPressed: {
            var prev = settingsRoot.firstSelectableBefore(currentIndex)
            if (prev !== currentIndex) currentIndex = prev
        }
        Keys.onDownPressed: {
            var next = settingsRoot.firstSelectableAfter(currentIndex)
            if (next !== currentIndex) currentIndex = next
        }

        Keys.onLeftPressed: {
            var row = settingsItems[currentIndex]
            if (row && row.canToggle) {
                appCore.save_setting(row.moduleId, "enabled", false)
                return
            }
            if (row && (row.type === "list_single" || row.type === "clock_part" || row.type === "argon_fan")) {
                var opts = row.options
                var idx = opts.indexOf(row.value)
                var newIdx = (idx - 1 + opts.length) % opts.length
                settingsRoot.setListSingleValue(currentIndex, row, opts[newIdx])
            } else if (row && row.type === "toggle") {
                settingsRoot.setToggleValue(currentIndex, row, false)
            } else if (row && row.type === "ssh_toggle") {
                settingsRoot.setSshEnabled(currentIndex, false)
            } else if (row && row.type === "bluetooth_toggle") {
                settingsRoot.setBluetoothEnabled(currentIndex, false)
            }
        }

        Keys.onRightPressed: {
            var row = settingsItems[currentIndex]
            if (row && row.canToggle) {
                appCore.save_setting(row.moduleId, "enabled", true)
                return
            }
            if (row && (row.type === "list_single" || row.type === "clock_part" || row.type === "argon_fan")) {
                var opts = row.options
                var idx = opts.indexOf(row.value)
                var newIdx = (idx + 1) % opts.length
                settingsRoot.setListSingleValue(currentIndex, row, opts[newIdx])
            } else if (row && row.type === "toggle") {
                settingsRoot.setToggleValue(currentIndex, row, true)
            } else if (row && row.type === "ssh_toggle") {
                settingsRoot.setSshEnabled(currentIndex, true)
            } else if (row && row.type === "bluetooth_toggle") {
                settingsRoot.setBluetoothEnabled(currentIndex, true)
            }
        }

        Keys.onReturnPressed: {
            var row = settingsItems[currentIndex]
            if (row && row.type === "settings_category") {
                settingsRoot.openSettingsSection(row.sectionKey, currentIndex)
            } else if (row && row.action === "server") {
                settingsRoot.navigateTo("views/ModuleSettings.qml", {serverSettings:true}, {currentIndex:currentIndex})
            } else if (row && row.type === "submenu") {
                settingsRoot.rememberSettingsIndex(currentIndex)
                settingsRoot.navigateTo("views/ModuleSettings.qml", { moduleId: row.moduleId }, {
                    currentIndex: settingsList.currentIndex,
                    sectionKey: activeSection
                })
            } else if (row && row.type === "action" && (row.action === "device_settings" || row.action === "device_bluetooth")) {
                settingsRoot.navigateTo("views/DeviceSettings.qml", { section: row.action === "device_bluetooth" ? "bluetooth" : "home" }, {
                    currentIndex: settingsList.currentIndex, sectionKey: activeSection
                })
            } else if (row && row.type === "action" && (row.action === "connection_checks" || row.action === "game_storage" || row.action === "controls_guide")) {
                settingsRoot.rememberSettingsIndex(currentIndex)
                settingsRoot.navigateTo("views/SystemTools.qml", { section: row.action === "game_storage" ? "storage" : row.action === "controls_guide" ? "guide" : "diagnostics" }, {
                    currentIndex: settingsList.currentIndex, sectionKey: activeSection
                })
            } else if (row && row.type === "action" && row.action === "check_updates") {
                settingsRoot.beginUpdateCheck()
            } else if (row && row.type === "action" && row.action === "scan_bluetooth") {
                settingsRoot.scanBluetooth(currentIndex)
            } else if (row && row.type === "action" && row.action === "map_controller") {
                settingsRoot.rememberSettingsIndex(currentIndex)
                settingsRoot.navigateTo("views/ControllerMapper.qml", {}, {
                    currentIndex: settingsList.currentIndex,
                    sectionKey: activeSection
                })
            } else if (row && row.type === "toggle") {
                settingsRoot.setToggleValue(currentIndex, row, !row.enabled)
            } else if (row && row.type === "ssh_toggle") {
                settingsRoot.setSshEnabled(currentIndex, !row.enabled)
            } else if (row && row.type === "bluetooth_toggle") {
                settingsRoot.setBluetoothEnabled(currentIndex, !(row.enabled && row.powered))
            } else if (row && row.type === "argon_fan") {
                var fanOpts = row.options
                var fanIdx = fanOpts.indexOf(row.value)
                settingsRoot.setListSingleValue(currentIndex, row, fanOpts[(fanIdx + 1) % fanOpts.length])
            } else if (row && (row.type === "bluetooth_device" || row.type === "bluetooth_known")) {
                settingsRoot.activateBluetoothDevice(currentIndex, row)
            } else if (row && row.type === "bluetooth_forget") {
                settingsRoot.forgetBluetooth(currentIndex, row)
            }
        }

        Keys.onPressed: function(event) {
            if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
                if (bluetoothScanning || bluetoothBusy) {
                    event.accepted = true
                    return
                }
                if (settingsMode === "bluetooth_scan")
                    settingsRoot.returnToSectionSettings()
                else if (settingsMode === "section")
                    settingsRoot.returnToMainSettings()
                else
                    settingsRoot.goBack()
                event.accepted = true
            }
        }

        delegate: RetroRow {
            readonly property bool headerRow: modelData.type === "section"
            readonly property bool cycle: modelData.canToggle === true || ["list_single","clock_part"].includes(modelData.type)
                || (modelData.available === true && ["argon_fan","ssh_toggle","bluetooth_toggle"].includes(modelData.type))
            readonly property string value: modelData.value === undefined ? "" : String(modelData.value)
            unit: chrome.unit; height: chrome.row
            selected: !headerRow && settingsList.currentIndex === index
            band: !headerRow && index%2 === 0
            size: headerRow ? 3.4 : 4.4
            label: modelData.label || ""
            detail: cycle ? "◄ " + value + " ►" : value
            arrow: !cycle && !headerRow
            symbol: settingsRoot.settingsMode === "main" ? "list" : ""
        }
    }

    // --- UPDATE OVERLAY ---
    Rectangle {
        anchors.fill: parent
        color: root.staticBackgroundEnabled ? "transparent" : root.surfaceColor
        visible: updateOverlayVisible
        focus: updateOverlayVisible

        StaticBackground {
            anchors.fill: parent
            themeName: root.currentTheme
            visible: root.staticBackgroundEnabled
            running: visible
        }

        Keys.onUpPressed: {
            if (updateOptions.length > 0) updateChoiceIndex = Math.max(0, updateChoiceIndex - 1)
        }
        Keys.onDownPressed: {
            if (updateOptions.length > 0) updateChoiceIndex = Math.min(updateOptions.length - 1, updateChoiceIndex + 1)
        }
        Keys.onReturnPressed: {
            if (updateOptions.length > 0) {
                var act = updateOptions[updateChoiceIndex].action
                if (act === "install") {
                    updateBusy = true
                    updateMessage = "STARTING UPDATE..."
                    updateDetail = "PREPARING UPDATE CONSOLE"
                    updateOptions = []
                    appCore.installUpdate()
                } else {
                    settingsRoot.closeUpdateOverlay()
                }
            }
        }
        Keys.onPressed: function(event) {
            if (!updateBusy && (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back)) {
                settingsRoot.closeUpdateOverlay()
                event.accepted = true
            }
        }

        Rectangle {
            color: root.staticBackgroundEnabled ? "transparent" : root.surfaceColor
            anchors.centerIn: parent
            width: root.contentWidth //492
            height: root.sh * 0.4166667 //200

            Column {
                id: updateDialogColumn
                anchors.fill: parent
                spacing: root.sh * 0.0270833 //13

                Text {
                    text: "SOFTWARE UPDATE"
                    color: root.secondaryColor
                    font.family: root.globalFont
                    font.pixelSize: root.uiFont(0.0333333) //16
                    anchors.horizontalCenter: parent.horizontalCenter
                }

                Text {
                    text: updateMessage
                    color: root.primaryColor
                    font.family: root.globalFont
                    font.capitalization: Font.AllUppercase
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    width: updateDialogColumn.width
                    font.pixelSize: root.uiFont(0.0416667) //20
                    anchors.horizontalCenter: parent.horizontalCenter
                }

                Text {
                    text: updateDetail
                    color: root.tertiaryColor
                    font.family: root.globalFont
                    font.capitalization: Font.AllUppercase
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    width: updateDialogColumn.width
                    font.pixelSize: root.uiFont(0.0333333) //16
                    anchors.horizontalCenter: parent.horizontalCenter
                }

                Rectangle {
                    visible: updateBusy && updatePercent >= 0
                    width: updateDialogColumn.width
                    height: Math.max(5, root.sh * 0.014)
                    color: root.secondaryColor
                    Rectangle {
                        width: parent.width * Math.max(0, Math.min(100, updatePercent)) / 100
                        height: parent.height
                        color: root.accentColor
                    }
                }

                Column {
                    visible: updateOptions.length > 0
                    Repeater {
                        model: updateOptions
                        delegate: Item {
                            width: updateDialogColumn.width
                            height: root.menuRowHeight //28

                            Rectangle {
                                anchors.fill: updateOptionText
                                color: root.accentColor
                                visible: index === updateChoiceIndex
                            }

                            Text {
                                id: updateOptionText
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: modelData.label
                                color: index === updateChoiceIndex ? root.surfaceColor : root.primaryColor
                                font.family: root.globalFont
                                font.capitalization: Font.AllUppercase
                                topPadding: root.sh * 0.0041667 //2
                                leftPadding: root.sw * 0.009375 //6
                                rightPadding: root.sw * 0.009375 //6
                                bottomPadding: root.sh * 0.00625 //3
                                font.pixelSize: root.uiFont(0.05) //24
                            }
                        }
                    }
                }

            }
        }
    }
}

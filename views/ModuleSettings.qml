import QtQuick
import Components
import "FeatureMenu.js" as Features

FocusScope {
    id: menu
    objectName: "featureSettings"

    signal navigateTo(string path, var params, var listState)
    signal goBack()

    property var navParams: ({})
    property var navListState: ({})
    readonly property bool serverSettings: !!navParams.serverSettings
    readonly property bool firstSetup: !!navParams.firstSetup
    readonly property string moduleId: serverSettings ? tubeId : (navParams.moduleId || "")
    readonly property string tubeId: "com.240mp.usenet"
    readonly property bool games: moduleId === "com.240mp.retro"
    readonly property bool youtube: moduleId === "com.240mp.youtube_playlist"
    readonly property bool handheld: root.handheldUi
    property string moduleName: ""
    property string page: "main"
    property var schema: []
    property var rows: []
    property var values: ({})
    property var options: ({})
    property string server: ""
    property bool paired: false
    property var confirmation: ({})
    property string address: ""
    property string code: ""
    property bool pairing: false
    property string status: ""
    property bool saving: false
    property bool loaded: false
    readonly property var activeRow: rows[list.currentIndex] || ({})
    readonly property string selectedKey: activeRow.key || ""
    readonly property string heading: {
        switch (page) {
        case "advanced": return youtube ? "TV settings" : "More options"
        case "pair": return "Pair server"
        case "confirm": return "Confirm"
        default: return moduleName
        }
    }

    function message(text, duration) {
        feedback.stop()
        status = text || ""
        if (text && duration !== 0) {
            feedback.interval = duration || 4500
            feedback.start()
        }
    }

    function refresh(preferred) {
        var keep = preferred || selectedKey
        var config = appCore.get_settings().modules || {}
        values = config[moduleId] || {}
        server = ((config[tubeId] || {}).tater_server_url || "").trim()
        paired = server !== "" && !!String((config[tubeId] || {}).tater_server_token || "").trim()
        if (!serverSettings && !Features.isOn(values.enabled, "ON") && page !== "main") {
            cancelPairing()
            page = "main"
            keep = "enabled"
        }
        rebuild(keep)
    }

    function mainRows() {
        if (serverSettings) {
            var actions = [Features.row("pair", paired ? "Change server" : "Pair server", "button",
                "Shared by The Tube, Tape Deck, Public Access, Game Center and Picks.", paired ? server.replace(/^https?:\/\//i, "") : "Set up")]
            if (paired) actions.push(Features.row("unpair", "Unpair server", "confirm",
                "Disconnect this player. Your games and saves stay on the server."))
            return actions
        }
        return Features.settings(moduleId, schema, values, page, paired, handheld, appCore.steamBuild)
    }

    function rebuild(preferred) {
        var next = []
        if (page === "pair") {
            next = [
                Features.row("address", "Server address", "text", "Use the dashboard address, including its port. Example 192.168.1.5:8080", address || "Enter address"),
                Features.row("code", "Pairing code", "text", "On the server, open Players > Pair player and choose Create code.", code ? "*".repeat(code.length) : "6 digits"),
                Features.row("connect", pairing ? "Pairing..." : "Pair now", "button",
                             "One pairing for movies, music, games and YouTube playlists.")
            ]
            if (firstSetup) next.push(Features.row("later", "Set up later", "button",
                "You can pair later in Settings > Tater Tube Server."))
        } else if (page === "confirm") {
            var question = confirmation.key === "unpair" ? "Disconnect all server features on this player?"
                : confirmation.key === "restore_game_controller" ? "Replace this player's controls with the server backup?"
                : "Reset pairing with this PC?"
            next = [Features.row("cancel", "Cancel", "button", question),
                    Features.row("confirm", confirmation.label, "button", question)]
        } else {
            next = mainRows()
            if (!next.length && page === "advanced") {
                page = "main"
                next = mainRows()
            }
        }
        rows = next
        var index = 0
        for (var k = 0; k < rows.length; ++k) {
            if (rows[k].key === preferred) index = k
            if (rows[k].type === "list_single" && rows[k].options_slot && options[rows[k].key] === undefined)
                appCore.invoke_module_action(moduleId, rows[k].options_slot)
        }
        list.currentIndex = index
        list.positionViewAtIndex(index, ListView.Contain)
    }

    function openPage(name, key) {
        message("")
        page = name
        rebuild(key)
        list.forceActiveFocus()
    }

    function cancelPairing() {
        if (pairing) usenetBackend.cancel_pairing()
        pairing = false
        code = ""
    }

    function back() {
        if (page === "pair") {
            cancelPairing()
            if (firstSetup) openPage("pair", "later")
            else if (serverSettings && !paired) goBack()
            else openPage("main", "pair")
        } else if (page === "confirm") {
            openPage(serverSettings ? "main" : "advanced", confirmation.key)
        } else if (page === "main") {
            goBack()
        } else {
            openPage("main", page)
        }
    }

    function valueFor(item) {
        var v = values[item.key]
        if (item.value) return item.value
        if (item.type === "toggle") return Features.isOn(v, item.default) ? "On" : "Off"
        if (item.type === "list_single") {
            if (item.options_source === "dynamic") {
                var opts = options[item.key] || []
                for (var i = 0; i < opts.length; ++i)
                    if (opts[i].id === (v || item.default)) return opts[i].label
                return opts.length ? opts[0].label : "..."
            }
            var value = v || item.default || ""
            return item.key === "rom_cache_limit" && value.indexOf("Auto") === 0 ? "Auto" : value
        }
        if (item.type === "text") return v || item.default || "Set up"
        if (item.type === "directory_browser") return v || "Default"
        return ""
    }

    function save(key, value) {
        saving = true
        var saved = appCore.save_setting(moduleId, key, value)
        saving = false
        refresh(key)
        return saved
    }

    function change(item, direction) {
        if (item.type === "toggle") {
            save(item.key, direction === 0 ? !Features.isOn(values[item.key], item.default) : direction > 0)
        } else if (item.type === "list_single") {
            var dynamic = item.options_source === "dynamic"
            var opts = dynamic ? (options[item.key] || []) : (item.options || [])
            if (opts.length < 2) return
            var stored = values[item.key] || item.default
            var i = 0
            for (var n = 0; n < opts.length; ++n)
                if ((dynamic ? opts[n].id : opts[n]) === stored) i = n
            var next = opts[(i + (direction || 1) + opts.length) % opts.length]
            if (save(item.key, dynamic ? next.id : next) && item.apply_slot)
                appCore.invoke_module_action(moduleId, item.apply_slot)
        }
    }

    function showPairing() {
        address = server
        code = ""
        openPage("pair", address ? "code" : "address")
    }

    function connectServer() {
        if (!address) {
            rebuild("address")
            message("Enter the server address first.")
        } else if (!/^[0-9]{6}$/.test(code)) {
            rebuild("code")
            message("Enter the six-digit code from your server.")
        } else {
            pairing = true
            rebuild("connect")
            message("Pairing with your server...", 0)
            usenetBackend.pair_server(address, code)
        }
    }

    function edit(item) {
        message("")
        editor.digitsOnly = item.key === "code"
        editor.text = item.key === "address" ? address
                    : editor.digitsOnly ? "" : values[item.key] || item.default || ""
        root.openTaterKeyboard(editor, item.key === "address" ? "Server address and port" : item.label, false,
            function() {
                var value = editor.text.trim()
                editor.text = ""
                list.forceActiveFocus()
                if (item.key === "address") {
                    address = value
                    code = ""
                    rebuild("code")
                } else if (item.key === "code") {
                    code = value
                    rebuild(code.length === 6 ? "connect" : "code")
                    if (code.length !== 6) message("Enter all six digits.")
                } else {
                    save(item.key, value)
                }
            }, function() {
                editor.text = ""
                list.forceActiveFocus()
            })
    }

    function runAction(slot) {
        message("Please wait...", 8000)
        appCore.invoke_module_action(moduleId, slot)
    }

    function confirmed() {
        if (confirmation.key === "unpair") {
            if (appCore.save_tater_pairing("", "")) {
                openPage("main", "pair")
                message("Server unpaired.")
            } else message("Could not save settings.")
        } else {
            back()
            runAction(confirmation.action_slot)
        }
    }

    function activate(item) {
        if (!item || pairing) return
        if (item.key === "cancel") back()
        else if (item.key === "confirm") confirmed()
        else if (item.key === "pair") showPairing()
        else if (item.key === "later") {
            if (appCore.save_setting("", "server_setup_complete", true)) goBack()
            else message("Could not save settings. Check device storage.")
        }
        else if (item.key === "connect") connectServer()
        else if (item.type === "page") openPage(item.key)
        else if (item.type === "confirm" || item.key === "restore_game_controller" || item.key === "forget_pairing") {
            confirmation = item
            openPage("confirm", "cancel")
        } else if (item.type === "action") runAction(item.action_slot)
        else if (item.type === "text") edit(item)
        else if (item.type === "multiselect_submenu" || item.type === "directory_browser") {
            var directory = item.type === "directory_browser"
            var params = {moduleId: moduleId, settingKey: item.key, settingLabel: item.label}
            if (directory) params.currentPath = values[item.key] || appCore.homePath()
            navigateTo(directory ? "views/DirectoryBrowser.qml" : "views/MultiSelectSettings.qml",
                       params, {featurePage: page, key: item.key})
        } else change(item, 0)
    }

    Connections {
        target: appCore
        function onDynamicOptionsReady(mid, key, entries) {
            if (mid !== menu.moduleId) return
            var next = Object.assign({}, menu.options)
            next[key] = entries
            menu.options = next
            if (key === "core_install_status") menu.message("")
        }
        function onModuleSettingChanged(mid, key, value) {
            if (!menu.loaded || menu.saving || (mid !== menu.moduleId && mid !== menu.tubeId)) return
            menu.refresh()
            // Pi web setup can complete the same pairing while this menu is open.
            if ((menu.firstSetup || menu.navParams.fromHome) && key === "tater_server_token" && menu.paired) {
                menu.cancelPairing()
                menu.goBack()
            }
        }
        function onModuleAuthStateChanged(mid) {
            if (!menu.loaded || menu.saving || mid !== menu.moduleId) return
            menu.options = ({})
            menu.refresh()
            if (menu.status === "Please wait...") menu.message("Updated")
        }
        function onModuleErrorOccurred(mid, text) {
            if (mid === menu.moduleId && !menu.pairing) menu.message(text || "Action failed.")
        }
    }
    Connections {
        target: typeof usenetBackend !== "undefined" ? usenetBackend : null
        function onPairingSucceeded(url, token, name) {
            if (!menu.pairing) return
            menu.pairing = false
            menu.code = ""
            menu.saving = true
            var success = appCore.save_tater_pairing(url, token)
            menu.saving = false
            if (!success) {
                menu.rebuild("code")
                menu.message("Could not save pairing. Check device storage.")
                return
            }
            if (menu.firstSetup || menu.navParams.fromHome) { menu.goBack(); return }
            menu.openPage("main", "pair")
            menu.refresh("pair")
            menu.message("Paired with Tater Tube Server.")
        }
        function onErrorOccurred(text) {
            if (!menu.pairing) return
            menu.pairing = false
            menu.code = ""
            menu.rebuild("code")
            menu.message(text || "Pairing failed. Try a new code.", 7000)
        }
    }
    Connections {
        target: games && typeof retroBackend !== "undefined" ? retroBackend : null
        function onServerMessage(text) { if (text) menu.message(text, 5000) }
        function onSystemsLoaded(systems) { menu.message(systems.length ? "Game list updated." : "No games found.") }
    }
    Component.onCompleted: {
        moduleName = serverSettings ? "Tater Tube Server" : (appCore.get_module_info(moduleId).name || "Settings")
        schema = appCore.get_module_settings_schema(moduleId)
        page = navListState.featurePage || "main"
        refresh(navListState.key)
        if (serverSettings && !paired) showPairing()
        loaded = true
    }
    Component.onDestruction: if (pairing) usenetBackend.cancel_pairing()

    Timer { id: feedback; onTriggered: menu.status = "" }
    TextInput {
        id: editor
        visible: false
        property bool digitsOnly: false
        property bool featureEditor: true
        maximumLength: digitsOnly ? 6 : 2048
    }

    RetroFrame {
        id: chrome
        title: menu.firstSetup ? "Welcome to Tater" : menu.page === "main" ? (menu.serverSettings ? "Settings" : "Features") : menu.moduleName
        subtitle: menu.firstSetup ? "Pair Tater Tube Server" : menu.heading
        action: "Select"
        extraAction: menu.activeRow.type === "toggle" || menu.activeRow.type === "list_single" ? "Change" : ""
    }

    ListView {
        id: list
        objectName: "featureRows"
        x: chrome.inset; y: chrome.bodyTop
        width: chrome.span; height: chrome.row*7
        clip: true
        focus: true
        model: menu.rows
        boundsBehavior: Flickable.StopAtBounds
        Keys.onPressed: function(event) {
            var key = event.key
            if (key === Qt.Key_Escape || key === Qt.Key_Backspace || key === Qt.Key_Back)
                menu.back()
            else if (menu.pairing) { /* Wait for pairing or Back. */ }
            else if (key === Qt.Key_Up) currentIndex = Math.max(0, currentIndex - 1)
            else if (key === Qt.Key_Down) currentIndex = Math.min(count - 1, currentIndex + 1)
            else if (key === Qt.Key_Left || key === Qt.Key_Right)
                menu.change(menu.activeRow, key === Qt.Key_Left ? -1 : 1)
            else if (key === Qt.Key_Return || key === Qt.Key_Enter || key === Qt.Key_Space)
                menu.activate(menu.activeRow)
            else return
            event.accepted = true
        }

        delegate: Rectangle {
            required property var modelData
            required property int index
            readonly property bool selected: list.currentIndex === index
            readonly property bool cycle: modelData.type === "toggle" ||
                (modelData.type === "list_single" && modelData.key !== "core_install_status")
            readonly property color ink: selected ? root.surfaceColor : root.primaryColor
            width: list.width
            height: chrome.row
            color: selected ? root.accentColor : index%2 ? "transparent" : Qt.tint(root.surfaceColor,"#1d9b9ba0")

            Text {
                id: label
                objectName: "featureLabel"
                text: modelData.label || ""
                textFormat: Text.PlainText
                color: parent.ink
                font.family: root.globalFont
                font.capitalization: Font.AllUppercase
                anchors.verticalCenter: parent.verticalCenter
                x: root.sw * 0.01
                width: value.x - x - root.sw * 0.01
                font.pixelSize: Math.round(chrome.unit*4.4)
                elide: Text.ElideRight
            }
            Text {
                id: value
                objectName: "featureValue"
                readonly property string display: menu.valueFor(modelData)
                text: parent.cycle ? "\u25C4 " + display + " \u25BA"
                     : (modelData.key === "core_install_status" ? display : display + (display ? "  " : "") + "\u25BA")
                textFormat: Text.PlainText
                color: parent.selected ? root.surfaceColor : root.secondaryColor
                font.family: root.globalFont
                font.capitalization: Font.AllUppercase
                font.pixelSize: Math.round(chrome.unit*4.0)
                width: Math.min(implicitWidth, parent.width * 0.57)
                elide: Text.ElideRight
                anchors.right: parent.right
                anchors.rightMargin: root.sw * 0.01
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }

    Text {
        id: help
        objectName: "featureHelp"
        text: menu.status || menu.activeRow.hint || ""
        textFormat: Text.PlainText
        color: menu.status ? root.primaryColor : root.secondaryColor
        font.family: root.globalFont
        font.capitalization: Font.AllUppercase
        font.pixelSize: Math.round(chrome.unit*3.6)
        x: chrome.inset; y: list.y+list.height
        width: chrome.span; height: chrome.row*2
        wrapMode: Text.Wrap
        maximumLineCount: 2
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
}

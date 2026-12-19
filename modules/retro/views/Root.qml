import QtQuick
import Components

FocusScope {
    id: retroRoot

    signal goBack()

    property var navParams: ({})
    property string moduleId: "com.240mp.retro"
    property var _moduleInfo: appCore.get_module_info(moduleId)
    property string moduleName: _moduleInfo.name || "GAME CENTER"
    property string moduleIcon: _moduleInfo.icon || ""

    property string mode: "loading"
    property string statusText: "LOADING GAME CENTER..."
    property var systems: []
    property var games: []
    property var gameRows: []
    property string serverNotice: ""
    property var requestedGame: navParams.recommendation || null
    property var focusedGame: gameRows[gameList.currentIndex] || ({})
    readonly property var focusedSystem: systems[systemList.currentIndex] || ({})
    readonly property bool canSetControls: mode === "systems"
        ? !!focusedSystem.id && ["recent", "favorites", "ports"].indexOf(focusedSystem.id) === -1
        : mode === "games" && focusedGame.rowType === "game" && !!focusedGame.id && !focusedGame.portId
    property var controls: ({})
    property int controlIndex: 0
    property string controlError: ""

    function openControls() {
        const system = mode === "games" ? focusedGame.system || selectedSystemId : focusedSystem.id
        const game = mode === "games" ? focusedGame.id : ""
        const options = retroBackend.movementOptions(system, game)
        if (!options.choices) return
        controls = {system: system, game: game, name: game ? focusedGame.title : focusedSystem.label,
                    choices: options.choices, selected: options.selected, systemMode: options.systemMode}
        controlIndex = options.choices.indexOf(options.selected)
        controlError = ""
        mode = "controls"
    }

    function controlName(key) {
        const labels = {auto: "Automatic", dpad: "Both as D-pad", stick: "Both as Stick",
                        separate: "Separate", dualshock: "DualShock"}
        return key === "inherit" ? "Use System Setting" : labels[key] || ""
    }

    function controlHelp(key) {
        if (key === "inherit") return "Follow the system setting, currently " + controlName(controls.systemMode) + "."
        if (key === "dpad") return "Move with the D-pad or left stick. Both send digital directions."
        if (key === "stick") return "Use either control for stick movement. The D-pad moves at full speed and loses its separate actions."
        if (key === "dualshock") return "Keep both sticks analog and the D-pad separate. For older games, try Both as D-pad."
        if (key === "separate") return "Keep the D-pad and sticks independent. Each game decides what they do."
        return "Use the left stick for D-pad games and keep analog movement when the emulator requests it."
    }
    property string cover: ""
    onFocusedGameChanged: {
        cover = ""
        if ((focusedGame.pixelArt || focusedGame.art)) coverTimer.restart()
        else coverTimer.stop()
    }
    Timer {
        id: coverTimer
        interval: 175
        onTriggered: retroBackend.game_art(focusedGame.pixelArt || focusedGame.art)
    }
    function refreshServerSystems() {
        var id = selectedSystemId
        systems = retroBackend.server_systems()
        for (var i = 0; i < systems.length; ++i)
            if (systems[i].id === id) { currentSystemIndex = i; break }
    }
    function toggleFavorite() {
        if (!focusedGame.id || focusedGame.rowType !== "game") return
        var index = gameList.currentIndex
        var next = !focusedGame.favorite
        retroBackend.favorite_game(focusedGame.activityId || focusedGame.id, next)
        games[focusedGame.gameIndex].favorite = next
        if (selectedSystemId === "favorites" && !next)
            games.splice(focusedGame.gameIndex, 1)
        refreshServerSystems()
        if (games.length === 0) {
            mode = "systems"
            systemList.currentIndex = 0
            return
        }
        buildGameRows()
        setGameRowIndex(index)
    }
    property int currentSystemIndex: 0
    property int currentGameIndex: 0
    property string messageReturnMode: ""
    property string selectedSystemId: ""
    property string selectedSystemTitle: ""
    property string currentGameFolder: ""
    property bool gameSessionActive: false
    property bool preparingPort: false
    readonly property bool showingTransfer: mode === "loading" && preparingPort
    readonly property bool showingLibrary: mode === "loading" && !preparingPort
    property string downloadTitle: ""
    property string portSetupPhase: ""
    property real downloadReceived: 0
    property real downloadTotal: 0
    property real downloadSpeed: 0
    property bool downloadingRom: false
    property bool scanningLibrary: true
    property int loadingFrame: 8
    property var pendingGameActivity: ({})

    focus: true

    onGameSessionActiveChanged: {
        if (menuSoundPlayer)
            menuSoundPlayer.setContextActive("qml:retro-game", gameSessionActive)
    }

    function settingValue(key, fallback) {
        var value = appCore.get_setting(moduleId, key)
        if (value === undefined || value === null || value === "") return fallback
        return value
    }

    function truthySetting(key, fallback) {
        var value = settingValue(key, fallback)
        return value === true || value === "ON" || value === "on" || value === "true" || value === "1"
    }

    function keepDirectoryStructure() {
        return selectedSystemId !== "favorites" && selectedSystemId !== "recent" && truthySetting("keep_directory_structure", false)
    }

    function normalizedFolder(folder) {
        var value = ((folder || "") + "").replace(/\\/g, "/").trim()
        while (value.charAt(0) === "/")
            value = value.substring(1)
        while (value.length > 0 && value.charAt(value.length - 1) === "/")
            value = value.substring(0, value.length - 1)
        return value === "." ? "" : value
    }

    function childFolderFor(baseFolder, gameFolder) {
        var base = normalizedFolder(baseFolder)
        var folder = normalizedFolder(gameFolder)
        if (folder === "" || folder === base)
            return ""

        var rest = folder
        if (base !== "") {
            var prefix = base + "/"
            if (folder.indexOf(prefix) !== 0)
                return ""
            rest = folder.substring(prefix.length)
        }

        var slash = rest.indexOf("/")
        return slash < 0 ? rest : rest.substring(0, slash)
    }

    function parentFolder(folder) {
        var value = normalizedFolder(folder)
        var slash = value.lastIndexOf("/")
        return slash < 0 ? "" : value.substring(0, slash)
    }

    function compareText(left, right) {
        var a = ((left || "") + "").toUpperCase()
        var b = ((right || "") + "").toUpperCase()
        if (a < b) return -1
        if (a > b) return 1
        return 0
    }

    function compareRows(left, right) {
        return compareText(left.title, right.title)
    }

    function sortedItems(items, key) {
        var result = []
        var source = items || []
        for (var i = 0; i < source.length; i++)
            result.push(source[i])
        result.sort(function(left, right) {
            return compareText((left || {})[key], (right || {})[key])
        })
        return result
    }

    function buildGameRows() {
        var rows = []
        if (!keepDirectoryStructure()) {
            for (var i = 0; i < games.length; i++) {
                var flatGame = Object.assign({}, games[i])
                flatGame.rowType = "game"
                flatGame.gameIndex = i
                rows.push(flatGame)
            }
            gameRows = rows
            return
        }

        var base = normalizedFolder(currentGameFolder)
        var folderSeen = ({})
        var folders = []
        var directGames = []

        for (var j = 0; j < games.length; j++) {
            var game = Object.assign({}, games[j])
            game.rowType = "game"
            game.gameIndex = j

            var folder = normalizedFolder(game.folder)
            if (folder === base) {
                directGames.push(game)
                continue
            }

            var child = childFolderFor(base, folder)
            if (child !== "" && folderSeen[child] !== true) {
                folderSeen[child] = true
                folders.push({
                    rowType: "folder",
                    title: child + "/",
                    folderPath: base === "" ? child : base + "/" + child
                })
            }
        }

        folders.sort(compareRows)
        directGames.sort(compareRows)
        gameRows = folders.concat(directGames)
    }

    function setGameRowIndex(index) {
        var next = Math.max(0, Math.min(gameList.count - 1, index))
        gameList.currentIndex = next
        currentGameIndex = next
    }

    function refresh() {
        if (!retroBackend.get_setup_status().paired) {
            mode = "message"
            statusText = "PAIR IN SETTINGS > TATER TUBE SERVER"
            return
        }
        scanningLibrary = true
        statusText = "LOADING GAME LIBRARY"
        loadingFrame = 8
        mode = "loading"
        retroBackend.load_systems()
    }
    function selectSystem(index) {
        if (index < 0 || index >= systems.length) return
        messageReturnMode = "systems"
        currentSystemIndex = index
        systemList.currentIndex = index
        var system = systems[index] || ({})
        selectedSystemId = system.id || ""
        selectedSystemTitle = system.label || "RETRO"
        currentGameFolder = ""
        scanningLibrary = false
        statusText = "LOADING " + selectedSystemTitle
        loadingFrame = 8
        mode = "loading"
        retroBackend.load_games(selectedSystemId)
    }

    function launchSelectedGame() {
        var index = gameList.currentIndex
        if (index < 0 || index >= gameRows.length) return
        var row = gameRows[index] || ({})
        if (row.rowType === "folder") {
            currentGameFolder = row.folderPath || ""
            buildGameRows()
            setGameRowIndex(0)
            return
        }
        if (row.rowType !== "game") return

        currentGameIndex = index
        messageReturnMode = "games"
        var title = row.title || "GAME"
        statusText = "LOADING " + title
        gameSessionActive = true
        scanningLibrary = false
        mode = "loading"
        var activityMetadata = {
            action: "launched",
            module_id: moduleId,
            system_id: row.portId ? "ports" : (row.system || selectedSystemId),
            system_name: row.portId ? "Ports" : (row.systemName || selectedSystemTitle)
        }
        if (row.portId)
            activityMetadata.port_id = row.portId
        pendingGameActivity = {
            media_type: row.portId ? "game_port" : "game",
            media_id: row.portId || (selectedSystemId + ":" + title),
            title: title,
            metadata: activityMetadata
        }
        if (row.portId)
            retroBackend.launch_port(row.portId, row.romPath || "")
        else
            retroBackend.launch_game(row.system || selectedSystemId, row.path || "")
    }

    function pageGameList(direction) {
        if (gameRows.length === 0) return
        var rowHeight = chrome.row
        var rows = Math.max(1, Math.floor(gameList.height / rowHeight) - 1)
        var next = Math.max(0, Math.min(gameList.count - 1, gameList.currentIndex + direction * rows))
        setGameRowIndex(next)
        gameList.positionViewAtIndex(next, ListView.Contain)
    }

    function returnFromMessage() {
        var targetMode = messageReturnMode
        messageReturnMode = ""
        if (targetMode === "games" && gameRows.length > 0) {
            mode = "games"
            setGameRowIndex(currentGameIndex)
            return
        }
        if (targetMode === "systems" && systems.length > 0) {
            mode = "systems"
            systemList.currentIndex = Math.max(
                        0, Math.min(currentSystemIndex, systems.length - 1))
            return
        }
        if (gameRows.length > 0) {
            mode = "games"
            setGameRowIndex(currentGameIndex)
            return
        }
        if (systems.length > 0) {
            mode = "systems"
            systemList.currentIndex = Math.max(
                        0, Math.min(currentSystemIndex, systems.length - 1))
            return
        }
        goBack()
    }

    Keys.onPressed: function(event) {
        if (mode === "controls") {
            event.accepted = true
            if (event.key === Qt.Key_Up) controlIndex = Math.max(0, controlIndex - 1)
            else if (event.key === Qt.Key_Down) controlIndex = Math.min(controls.choices.length - 1, controlIndex + 1)
            else if (!event.isAutoRepeat && (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space)) {
                if (retroBackend.saveMovement(controls.system, controls.game, controls.choices[controlIndex]))
                    mode = controls.game ? "games" : "systems"
                else controlError = "Could not save controls. Check device storage."
            } else if (event.key === Qt.Key_Escape || event.key === Qt.Key_Back || event.key === Qt.Key_Backspace)
                mode = controls.game ? "games" : "systems"
            return
        }
        if (canSetControls && event.key === Qt.Key_X) {
            if (!event.isAutoRepeat) openControls()
            event.accepted = true
            return
        }
        if (mode === "loading" && !preparingPort
                && (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back)) {
            if (!scanningLibrary && !gameSessionActive && systems.length > 0) {
                requestedGame = null
                mode = "systems"
            } else {
                goBack()
            }
            event.accepted = true
            return
        }
        if (mode === "loading" && preparingPort
                && (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back)) {
            retroBackend.stop_game()
            event.accepted = true
            return
        }
        if (mode === "systems") {
            if (event.key === Qt.Key_Up) {
                systemList.currentIndex = Math.max(0, systemList.currentIndex - 1)
                currentSystemIndex = systemList.currentIndex
                event.accepted = true
            } else if (event.key === Qt.Key_Down) {
                systemList.currentIndex = Math.min(systemList.count - 1, systemList.currentIndex + 1)
                currentSystemIndex = systemList.currentIndex
                event.accepted = true
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                selectSystem(systemList.currentIndex)
                event.accepted = true
            } else if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
                goBack()
                event.accepted = true
            }
            return
        }

        if (mode === "games") {
            if ((event.key === Qt.Key_Menu || event.key === Qt.Key_F)) {
                if (!event.isAutoRepeat) toggleFavorite()
                event.accepted = true
            } else if (event.key === Qt.Key_Up) {
                setGameRowIndex(gameList.currentIndex - 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Down) {
                setGameRowIndex(gameList.currentIndex + 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Left || event.key === Qt.Key_PageUp) {
                pageGameList(-1)
                event.accepted = true
            } else if (event.key === Qt.Key_Right || event.key === Qt.Key_PageDown) {
                pageGameList(1)
                event.accepted = true
            } else if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
                if (keepDirectoryStructure() && normalizedFolder(currentGameFolder) !== "") {
                    currentGameFolder = parentFolder(currentGameFolder)
                    buildGameRows()
                    setGameRowIndex(0)
                } else {
                    mode = "systems"
                    systemList.currentIndex = currentSystemIndex
                }
                event.accepted = true
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                launchSelectedGame()
                event.accepted = true
            }
            return
        }

        if (mode === "message") {
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                refresh()
                event.accepted = true
            } else if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
                returnFromMessage()
                event.accepted = true
            }
        }
    }

    Component.onCompleted: refresh()

    Component.onDestruction: {
        if (menuSoundPlayer)
            menuSoundPlayer.setContextActive("qml:retro-game", false)
        if (retroBackend.running)
            retroBackend.stop_game()
    }

    Timer {
        id: settingsRefreshTimer
        interval: 1
        repeat: false
        onTriggered: refresh()
    }

    Timer {
        interval: 90
        repeat: true
        running: mode === "loading" && root.menuAnimationsActive !== false
        onTriggered: ++loadingFrame
    }

    Connections {
        target: retroBackend

        function onArtworkReady(art, url) {
            if (focusedGame.pixelArt === art) {
                if (url) cover = url
                else if (focusedGame.art) retroBackend.game_art(focusedGame.art)
            } else if (focusedGame.art === art && !cover) cover = url
        }
        function onServerMessage(message) { serverNotice = message }
        function onSystemsLoaded(items) {
            scanningLibrary = false
            systems = items
            if (systems.length === 0) {
                mode = "message"
                statusText = "NO COMPATIBLE GAMES ON SERVER"
                return
            }
            mode = "systems"
            currentSystemIndex = Math.min(currentSystemIndex, systems.length - 1)
            systemList.currentIndex = currentSystemIndex
            if (requestedGame) {
                for (var i = 0; i < systems.length; ++i) {
                    if (systems[i].id === requestedGame.gameSystem) {
                        selectSystem(i)
                        return
                    }
                }
                requestedGame = null
                serverNotice = "PICK NO LONGER AVAILABLE"
            }
        }

        function onGamesLoaded(items) {
            scanningLibrary = false
            games = selectedSystemId === "recent" ? items.slice() : sortedItems(items, "title")
            currentGameFolder = ""
            buildGameRows()
            if (gameRows.length === 0) {
                mode = "message"
                statusText = "NO ROMS IN " + selectedSystemTitle
                return
            }
            mode = "games"
            currentGameIndex = 0
            setGameRowIndex(0)
            if (requestedGame) {
                var id = requestedGame.id
                requestedGame = null
                for (var j = 0; j < games.length; ++j)
                    if (games[j].id === id) {
                        currentGameFolder = normalizedFolder(games[j].folder)
                        buildGameRows()
                        for (var k = 0; k < gameRows.length; ++k)
                            if (gameRows[k].id === id) {
                                setGameRowIndex(k)
                                launchSelectedGame()
                                return
                            }
                        break
                    }
                serverNotice = "PICK NO LONGER AVAILABLE"
            }
        }

        function onDownloadProgress(received, total, bytesPerSecond) {
            if (!preparingPort) return
            portSetupPhase = ""
            downloadingRom = true
            downloadReceived = received
            downloadTotal = total
            downloadSpeed = bytesPerSecond
        }
        function onPortSetupProgress(phase, received, total) {
            if (!preparingPort) return
            portSetupPhase = phase
            downloadingRom = false
            downloadReceived = received
            downloadTotal = total
            downloadSpeed = 0
        }
        function onGamePreparing(title) {
            loadingFrame = 0
            portSetupPhase = ""
            downloadTitle = title || "GAME"
            downloadReceived = 0
            downloadTotal = 0
            downloadSpeed = 0
            downloadingRom = false
            preparingPort = true
            scanningLibrary = false
            statusText = "PREPARING " + (title || "GAME")
            mode = "loading"
        }

        function onGameStarted(title) {
            preparingPort = false
            scanningLibrary = false
            statusText = "PLAYING " + (title || "GAME")
            mode = "playing"
            var activity = pendingGameActivity || ({})
            appCore.recordTaterActivity(
                        "game_center", activity.media_type || "game",
                        activity.media_id || "", activity.title || title || "GAME",
                        activity.metadata || ({ action: "launched", module_id: moduleId }))
            pendingGameActivity = ({})
        }

        function onGameFinished() {
            refreshServerSystems()
            if (mode === "playing" && selectedSystemId) {
                var selected = focusedGame.activityId || focusedGame.id
                var folder = currentGameFolder
                retroBackend.load_games(selectedSystemId)
                currentGameFolder = folder
                buildGameRows()
                for (var i = 0; i < gameRows.length; ++i)
                    if ((gameRows[i].activityId || gameRows[i].id) === selected) { setGameRowIndex(i); break }
            }
            preparingPort = false
            gameSessionActive = false
            if (mode === "playing" || mode === "loading")
                mode = gameRows.length > 0 ? "games" : "systems"
        }

        function onErrorOccurred(message) {
            preparingPort = false
            pendingGameActivity = ({})
            gameSessionActive = false
            scanningLibrary = false
            mode = "message"
            statusText = message || "RETRO PLAYBACK FAILED"
        }
    }

    Connections {
        target: appCore
        function onModuleSettingChanged(mid, key, value) {
            if (mid === "com.240mp.usenet" && key === "tater_server_token"
                    || mid === retroRoot.moduleId && key === "ports_path")
                settingsRefreshTimer.restart()
        }
    }

    StaticBackground {
        anchors.fill: parent
        themeName: root.currentTheme
        visible: root.staticBackgroundEnabled && mode !== "playing"
        running: visible
    }

    Rectangle {
        anchors.fill: parent
        color: root.staticBackgroundEnabled && mode !== "playing" ? "transparent" : root.surfaceColor
    }

    AppBar {
        visible: !chrome.visible && mode !== "controls"
        iconSource: moduleIcon
        iconHeight: root.sh * 0.075
        title: moduleName
        subtitle: mode === "games" || preparingPort ? selectedSystemTitle : "Tater Tube Server"
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.topMargin: root.headerTop
        anchors.leftMargin: root.headerLeft
    }

    Text {
        visible: mode === "message" || mode === "playing"
        text: mode === "playing" ? "GAME LOADING" : statusText
        color: root.primaryColor
        font.family: root.globalFont
        font.capitalization: Font.AllUppercase
        anchors.centerIn: parent
        horizontalAlignment: Text.AlignHCenter
        width: root.sw * 0.78
        wrapMode: Text.WordWrap
        font.pixelSize: root.uiFont(0.045)
    }

    function systemCount(system) {
        const value = system.gameCount
        if (value === undefined || value === null || value === "" || !isFinite(value) || value < 0)
            return "--"
        return Number(value).toLocaleString(Qt.locale(), "f", 0)
    }

    RetroFrame {
        id: chrome
        visible: mode === "systems" || mode === "games" || mode === "loading"
        title: moduleName
        subtitle: mode === "systems" ? "Tater Tube Server"
                  : showingLibrary && scanningLibrary ? "Systems" : selectedSystemTitle
        headerSymbol: mode === "loading" ? "games" : "back"
        back: showingTransfer ? "Cancel" : "Back"
        backButton: showingTransfer && root.handheldUi ? "Home" : keys.back || "Esc"
        showStatusLight: mode === "loading"
        action: mode === "games" && focusedGame.rowType === "game" ? "Play" : "Open"
        notice: mode === "loading" ? "Tater Tube Server" : serverNotice
        extraButton: "Menu / F"
        extraAction: mode === "games" && focusedGame.rowType === "game" ? "Favorite" : ""
        xAction: canSetControls ? "Controls" : ""
    }

    RetroFrame {
        id: controlFrame
        visible: mode === "controls"
        title: controls.game ? "Game Controls" : "System Controls"
        subtitle: controls.name || ""
        action: "Save"
        back: "Cancel"
        Column {
            x: controlFrame.inset; y: controlFrame.bodyTop
            width: controlFrame.span
            Repeater {
                model: controls.choices || []
                RetroRow {
                    width: controlFrame.span; height: controlFrame.row
                    unit: controlFrame.unit
                    selected: index === controlIndex
                    label: controlName(modelData)
                    detail: modelData === controls.selected ? "Active" : ""
                    band: index % 2 === 0
                }
            }
            Item { width: 1; height: controlFrame.unit * 3 }
            RetroText {
                width: parent.width; wrapMode: Text.WordWrap
                color: root.secondaryColor
                font.pixelSize: Math.round(controlFrame.unit * 3.52)
                text: controlError || (controls.choices ? controlHelp(controls.choices[controlIndex]) : "")
            }
        }
    }

    SectionPanel {
        id: gamesPanel
        active: (mode === "games" || showingTransfer) && focusedGame.rowType === "game"
        opacity: showingTransfer ? 0.27 : 1
        frame: chrome
        section: "games"
        fraction: .38
        picture: cover
        heading: focusedGame.systemName || selectedSystemTitle
        title: focusedGame.title || ""
        summaryLines: 6
        summary: {
            if (!active) return ""
            const seconds = focusedGame.seconds || 0
            const played = focusedGame.recent ? (seconds < 60 ? "<1m played" : Math.floor(seconds / 3600)
                         + "h " + Math.floor(seconds / 60) % 60 + "m played") : "Not played yet"
            return [[focusedGame.genre, focusedGame.year].filter(Boolean).join(" • "), played,
                    focusedGame.description].filter(Boolean).join("\n")
        }
    }

    ListView {
        id: systemList
        objectName: "systemList"
        visible: mode === "systems" || (showingLibrary && !scanningLibrary)
        opacity: showingLibrary ? .23 : 1
        interactive: mode === "systems"
        model: systems
        x: chrome.inset; y: chrome.bodyTop
        width: chrome.span
        height: chrome.space
        clip: true
        focus: mode === "systems"
        onCurrentIndexChanged: currentSystemIndex = currentIndex
        delegate: RetroRow {
            selected: systemList.currentIndex === index
            label: modelData.label || "System"
            detail: retroRoot.systemCount(modelData)
            unit: chrome.unit; height: chrome.row
            band: index % 2 === 0
        }
    }

    ListView {
        id: gameList
        objectName: "gameList"
        visible: mode === "games" || showingTransfer
        opacity: showingTransfer ? 0.27 : 1
        interactive: !showingTransfer
        model: gameRows
        x: chrome.inset; y: chrome.bodyTop
        width: gamesPanel.listWidth
        height: chrome.space
        clip: true
        focus: mode === "games"
        onCurrentIndexChanged: currentGameIndex = currentIndex
        delegate: RetroRow {
            selected: gameList.currentIndex === index
            symbol: modelData.favorite ? "star" : modelData.rowType === "folder" ? "local" : ""
            label: (modelData.title || "Game") + (modelData.status ? "  [" + modelData.status + "]" : "")
            unit: chrome.unit; height: chrome.row
            band: index % 2 === 0
        }
    }

    Loader {
        active: showingLibrary && scanningLibrary && !!navParams.homeRows
        anchors.fill: parent
        opacity: .23
        sourceComponent: Item {
            Column {
                x: chrome.inset; y: chrome.bodyTop
                width: chrome.span * .52 - chrome.gap
                height: chrome.space
                clip: true
                Repeater {
                    model: retroRoot.navParams.homeRows || []
                    RetroRow {
                        required property var modelData
                        selected: modelData.symbol === "games"
                        label: modelData.label
                        symbol: modelData.symbol
                        arrow: true
                        size: 4.66
                        unit: chrome.unit
                        width: parent.width; height: chrome.row
                    }
                }
            }
            SectionArt {
                section: "games"
                decorative: true
                x: chrome.inset + chrome.span * .52
                y: chrome.bodyTop
                width: chrome.span * .48
                height: chrome.space * .74
            }
        }
    }

    Loader {
        active: mode === "loading"
        anchors.centerIn: parent
        width: Math.round(Math.min(chrome.span * .92, chrome.unit * 108.5))
        height: Math.round(chrome.unit * 63)
        sourceComponent: preparingPort ? downloadPanel : libraryPanel
    }

    Component {
        id: libraryPanel
        CartridgeLink {
            statusText: retroRoot.statusText
            primaryColor: root.primaryColor
            secondaryColor: root.secondaryColor
            accentColor: root.accentColor
            surfaceColor: root.surfaceColor
            fontFamily: root.globalFont
            frame: root.menuAnimationsActive === false ? 8 : retroRoot.loadingFrame
        }
    }
    Component {
        id: downloadPanel
        RomDownloadScreen {
            gameTitle: retroRoot.downloadTitle
            setupPhase: retroRoot.portSetupPhase
            received: retroRoot.downloadReceived
            total: retroRoot.downloadTotal
            speed: retroRoot.downloadSpeed
            downloading: retroRoot.downloadingRom
            primaryColor: root.primaryColor
            secondaryColor: root.secondaryColor
            accentColor: root.accentColor
            surfaceColor: root.surfaceColor
            fontFamily: root.globalFont
            frame: root.menuAnimationsActive === false ? 8 : retroRoot.loadingFrame
        }
    }
}

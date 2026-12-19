pragma ComponentBehavior: Bound

import QtQuick
import Components

FocusScope {
    id: picks
    focus: true

    signal navigateTo(string path, var params, var listState)
    signal goBack()

    property var navParams: ({})
    property var navListState: ({})
    property var watches: []
    property var games: []
    property int watchIndex: 0
    property int gameIndex: 0
    property bool playingSide: false
    property var dismissed: []
    property string batchId: ""
    property bool welcomed: false
    property bool voiceFailed: false
    property bool welcomeEnabled: true
    property string gameCover: ""
    property string watchScene: ""
    property string playScene: ""
    readonly property string watchId: watch.id || ""
    readonly property string playId: game.id || ""
    readonly property var watch: watches[watchIndex] || ({})
    readonly property var game: games[gameIndex] || ({})
    readonly property var selected: playingSide ? game : watch
    readonly property bool both: watches.length > 0 && games.length > 0
    readonly property bool speaking: appCore.taterNarrating || appCore.taterNarrationPending
    readonly property var retro: typeof retroBackend !== "undefined" ? retroBackend : null
    readonly property string artId: game.art || ""
    readonly property string watchLine: watch.watch_suggestion || ("How about watching " + watch.title + "?")
    readonly property string summary: watch.id
        ? watchLine + (game.id ? " Or you could play " + game.title + "." : "")
        : game.id ? "How about playing " + game.title + "?" : "No more picks right now."
    readonly property real unit: Math.min(width / 640, height / 480)
    readonly property real side: root.handheldUi ? root.contentLeft : root.sw * 0.095
    readonly property real gap: Math.round(15 * unit)

    function position(items, id, fallback) {
        for (var i = 0; i < items.length; ++i)
            if (items[i].id === id) return i
        return Math.max(0, Math.min(fallback || 0, items.length - 1))
    }

    function reload(initial) {
        var oldSummary = summary
        var oldWatch = initial ? navListState.watchId : watch.id
        var oldGame = initial ? navListState.gameId : game.id
        var media = (appCore.taterRecommendations || []).filter(function(item) {
            return item.id && picks.dismissed.indexOf(item.id) < 0
        })
        var playable = retro ? (retro.gamePicks || []).slice() : []
        var nextWatch = position(media, oldWatch, initial ? navListState.watchIndex : watchIndex)
        var nextGame = position(playable, oldGame, initial ? navListState.gameIndex : gameIndex)
        var preferGame = initial ? navListState.playingSide === true : playingSide
        batchId = (appCore.taterRecommendationBatch || {}).id || ""
        watches = media
        games = playable
        watchIndex = nextWatch
        gameIndex = nextGame
        playingSide = games.length > 0 && (preferGame || watches.length === 0)
        requestScenesSoon()
        if (welcomed && oldSummary !== summary) {
            // If the second list arrived during synthesis, replace the queued
            // job. Never repeat a welcome the listener has already heard.
            var pending = appCore.taterNarrationPending
            stopVoice()
            if (pending) welcomed = false
        }
        if (!selected.id) {
            stopVoice()
            return
        }
        // Never consume the welcome until the timer actually fires. Updates
        // before it fires replace the choices without cancelling the request.
        if (!welcomed && welcomeEnabled && !welcome.running) welcome.start()
    }

    function speak() {
        if (!selected.id || !welcomeEnabled) return
        welcome.stop()
        welcomed = true
        voiceFailed = false
        appCore.speakWatchPlay(batchId, watch.id || "", game.id || "")
    }

    function stopVoice() {
        welcome.stop()
        voiceFailed = false
        if (speaking) appCore.stopTaterNarration()
    }

    function cycle(step) {
        var n = playingSide ? games.length : watches.length
        if (n <= 1) return
        if (welcomed) stopVoice()
        if (playingSide) gameIndex = (gameIndex + n + step) % n
        else watchIndex = (watchIndex + n + step) % n
    }

    function openSelected() {
        var item = selected
        if (!item.id) return
        stopVoice()
        var page = "modules/retro/views/Root.qml"
        if (!playingSide) {
            appCore.sendTaterRecommendationFeedback(item.id, "played")
            var launch = item.launch || ({})
            page = launch.type === "module" && launch.moduleId === "com.240mp.ota"
                    ? "modules/ota/views/Root.qml" : "modules/usenet/views/Root.qml"
        }
        navigateTo(page, {recommendation: item}, {
            watchId: watch.id || "", watchIndex: watchIndex,
            gameId: game.id || "", gameIndex: gameIndex,
            playingSide: playingSide, welcomed: true, dismissed: dismissed
        })
    }

    function dismiss() {
        var item = selected
        if (!item.id) return
        welcomed = true
        stopVoice()
        if (playingSide) {
            retro.dismiss_game(item.id + (item.portId ? ":" + item.portId : ""))
        } else {
            dismissed = dismissed.concat([item.id])
            appCore.sendTaterRecommendationFeedback(item.id, "not_for_me")
            reload(false)
        }
        if (!watches.length && !games.length) goBack()
    }

    Component.onCompleted: {
        var setting = appCore.get_setting("com.240mp.usenet", "tater_picks_narration")
        welcomeEnabled = !/^(off|false|0|no)$/i.test(String(setting).trim())
        welcomed = navListState.welcomed === true
        dismissed = navListState.dismissed || []
        reload(true)
        appCore.refreshTaterRecommendations()
    }
    Component.onDestruction: {
        welcome.stop()
        if (appCore) {
            appCore.stopTaterNarration()
            appCore.loadTaterPickArtwork("", "")
        }
    }

    // Browse immediately with normal art. Request the visible pair first
    // and let Core fill the other slots without blocking input or speech.
    function requestScenesSoon() {
        scenes.interval = 230
        scenes.restart()
    }
    function orderedIds(rows, index) {
        return rows.slice(index).concat(rows.slice(0, index)).map(function(row) { return row.id })
    }
    onWatchIdChanged: { watchScene = ""; requestScenesSoon() }
    onPlayIdChanged: { playScene = ""; requestScenesSoon() }
    onBatchIdChanged: watchScene = ""
    Timer {
        id: scenes
        onTriggered: {
            if (!picks.selected.id) return
            appCore.requestRetroPickArt(picks.batchId, picks.orderedIds(picks.watches, picks.watchIndex),
                                        picks.orderedIds(picks.games, picks.gameIndex), false)
        }
    }
    Timer { id: welcome; interval: 700; onTriggered: picks.speak() }
    onArtIdChanged: {
        gameCover = ""
        coverDelay.stop()
        if (artId) coverDelay.start()
    }
    Timer {
        id: coverDelay
        interval: 170
        onTriggered: if (picks.retro && picks.artId) picks.retro.game_art(picks.artId)
    }
    Connections {
        target: picks.retro
        function onGamePicksChanged() { picks.reload(false) }
        function onArtworkReady(art, url) { if (picks.artId === art) picks.gameCover = url }
    }
    Connections {
        target: appCore
        function onTaterRecommendationsChanged() { picks.reload(false) }
        function onTaterNarrationFailed() { picks.voiceFailed = true }
        function onRetroPickArtReady(batch, watchId, gameId, watchArt, gameArt, pending) {
            if (batch !== picks.batchId || watchId !== picks.watchId || gameId !== picks.playId) return
            picks.watchScene = watchArt
            picks.playScene = gameArt
            scenes.interval = pending ? 4500 : 30000
            scenes.restart()
        }
    }

    Keys.onPressed: function(event) {
        switch (event.key) {
        case Qt.Key_Left:
        case Qt.Key_Right:
        case Qt.Key_PageUp:
        case Qt.Key_PageDown:
            if (both && !event.isAutoRepeat) playingSide = !playingSide
            break
        case Qt.Key_Up: cycle(-1); break
        case Qt.Key_Down: cycle(1); break
        case Qt.Key_Return:
        case Qt.Key_Enter:
            if (!event.isAutoRepeat) openSelected()
            break
        case Qt.Key_X:
        case Qt.Key_Space:
            if (!event.isAutoRepeat) {
                if (speaking) stopVoice()
                else speak()
            }
            break
        case Qt.Key_Y:
        case Qt.Key_D:
        case Qt.Key_Delete:
        case Qt.Key_Menu:
            if (!event.isAutoRepeat) dismiss()
            break
        case Qt.Key_Backspace:
        case Qt.Key_Escape:
        case Qt.Key_Back:
            stopVoice()
            goBack()
            break
        default: return
        }
        event.accepted = true
    }

    RetroFrame {
        id: chrome
        title: appCore.taterPicksTitle
        action: picks.playingSide ? "Play" : "Watch"
        xAction: picks.welcomeEnabled ? (picks.speaking ? "Stop" : "Listen") : ""
        yAction: "Not for me"
    }
    Item {
        id: greeting
        x: picks.side
        width: picks.width - 2 * x
        y: chrome.bodyTop - chrome.unit*1.8
        height: cards.y - y
        Item {
            id: host
            anchors.right: parent.right
            height: parent.height
            width: height * 1.29
            clip: true
            Image {
                source: "../assets/images/mascots/tater-picks.png"
                y: -parent.height * 0.19
                width: parent.width
                height: width * 1.5
                sourceSize.width: Math.ceil(width)
                asynchronous: true
                fillMode: Image.PreserveAspectFit
            }
        }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            width: host.x
            spacing: 5 * picks.unit
            Text {
                color: root.accentColor
                font.family: root.globalFont
                font.pixelSize: Math.round(16 * picks.unit)
                text: picks.voiceFailed ? "VOICE UNAVAILABLE • X TO RETRY"
                    : appCore.taterNarrationPending ? "PREPARING VOICE..."
                    : appCore.taterNarrating ? "NOW SPEAKING..."
                    : appCore.taterPicksTitle.replace(/'s Picks$/, "").toUpperCase() + " SAYS"
            }
            Text {
                objectName: "picksSummary"
                width: parent.width
                text: picks.summary
                wrapMode: Text.WordWrap
                maximumLineCount: 3
                elide: Text.ElideRight
                font.family: root.globalFont
                font.pixelSize: Math.round(20 * picks.unit)
                color: root.primaryColor
            }
        }
    }

    Row {
        id: cards
        y: chrome.bodyTop + chrome.space*.34
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: picks.gap
        readonly property real cardWidth: (picks.width - 2 * picks.side - spacing) / 2
        height: chrome.space*.538
        PickCard {
            objectName: "watchCard"
            visible: picks.watches.length > 0
            playing: false
            active: !picks.playingSide
            item: picks.watch
            number: picks.watchIndex + 1
            count: picks.watches.length
        }
        PickCard {
            objectName: "playCard"
            visible: picks.games.length > 0
            playing: true
            active: picks.playingSide
            item: picks.game
            number: picks.gameIndex + 1
            count: picks.games.length
        }
    }

    component PickCard: Rectangle {
        id: card
        required property bool playing
        required property bool active
        required property var item
        required property int number
        required property int count
        width: cards.cardWidth
        height: cards.height
        color: active ? root.accentColor : root.tertiaryColor
        readonly property color ink: active ? root.surfaceColor : root.primaryColor
        readonly property real edge: Math.max(2, Math.round(2.5 * picks.unit))
        readonly property var launch: item.launch || ({})
        readonly property var art: {
            if (playing) return []
            var seen = []
            return ["episodeStill", "backdrop", "seriesPoster", "poster", "seasonPoster"].filter(function(key) {
                var url = card.launch[key]
                if (!url || !/^https?:\/\//i.test(url) || seen.indexOf(url) >= 0) return false
                seen.push(url)
                return true
            })
        }
        property int attempt: 0
        onArtChanged: attempt = 0
        readonly property string field: art[attempt] || ""
        readonly property string candidate: launch[field] || ""
        property string watchCover: ""
        onCandidateChanged: {
            watchCover = ""
            watchDelay.stop()
            if (candidate) watchDelay.start()
        }
        Timer {
            id: watchDelay
            interval: 170
            onTriggered: appCore.loadTaterPickArtwork(card.item.id, card.field)
        }
        Connections {
            target: card.playing ? null : appCore
            function onTaterPickArtworkReady(url, localFile) {
                if (url !== card.candidate) return
                if (localFile) card.watchCover = localFile
                else card.attempt++
            }
        }
        readonly property string kind: playing ? (item.media_type || item.gameSystem || "GAME")
            : item.source === "over_the_air" ? "LIVE TV"
            : ({"show":"TV SERIES","series":"TV SERIES","episode":"TV EPISODE","season":"TV SEASON",
                "movie":"MOVIE"})[item.media_type] || item.media_type || "VIDEO"
        Rectangle {
            anchors.fill: parent
            anchors.margins: card.edge
            color: card.active ? root.accentColor : root.surfaceColor
        }
        Rectangle {
            id: imageBox
            x: card.edge; y: card.edge
            width: parent.width - 2 * x
            height: card.height - 60 * picks.unit
            color: root.surfaceColor
            clip: true
            Image {
                id: picture
                anchors.fill: parent
                source: card.playing ? picks.gameCover : card.watchCover
                sourceSize: Qt.size(Math.ceil(width), Math.ceil(height))
                asynchronous: true
                fillMode: card.field === "backdrop" || card.field === "episodeStill"
                          ? Image.PreserveAspectCrop : Image.PreserveAspectFit
                onStatusChanged: if (status === Image.Error && card.attempt < card.art.length)
                                     card.attempt++
            }
            Image {
                anchors.fill: parent
                visible: picture.status !== Image.Ready
                source: "../assets/images/mascots/" + (card.playing ? "game-center"
                         : card.item.source === "over_the_air" ? "over-the-air" : "usenet") + ".png"
                sourceSize.height: Math.ceil(height)
                asynchronous: true
                fillMode: Image.PreserveAspectFit
            }
            Image {
                objectName: card.playing ? "playScene" : "watchScene"
                anchors.fill: parent
                source: card.playing ? picks.playScene : picks.watchScene
                visible: status === Image.Ready
                fillMode: Image.PreserveAspectCrop
                smooth: false
                cache: false
            }
            Rectangle {
                x: 5 * picks.unit; y: x
                width: label.width + 12 * picks.unit
                height: label.height + 7 * picks.unit
                color: root.surfaceColor
                Text {
                    id: label
                    anchors.centerIn: parent
                    font.family: root.globalFont
                    font.pixelSize: Math.round(15 * picks.unit)
                    text: (card.playing ? "PLAY " : "WATCH ") + card.number + "/" + card.count
                    color: card.active ? root.accentColor : root.primaryColor
                }
            }
        }
        Column {
            anchors.left: parent.left
            anchors.leftMargin: 10 * picks.unit
            anchors.top: imageBox.bottom
            anchors.topMargin: 6 * picks.unit
            width: card.width - 2 * anchors.leftMargin
            spacing: 3 * picks.unit
            Text {
                width: parent.width
                color: card.ink
                text: card.item.title || ""
                font.family: root.globalFont
                font.capitalization: Font.AllUppercase
                font.pixelSize: Math.round(21 * picks.unit)
                minimumPixelSize: Math.round(15 * picks.unit)
                fontSizeMode: Text.Fit
                elide: Text.ElideRight
            }
            Text {
                width: parent.width - (card.active && card.count > 1 ? 52 * picks.unit : 0)
                color: card.ink
                text: card.kind + (card.playing && card.item.genre ? " • " + card.item.genre
                      : !card.playing && card.launch.year ? " • " + card.launch.year : "")
                font.family: root.globalFont
                font.capitalization: Font.AllUppercase
                font.pixelSize: Math.round(15 * picks.unit)
                elide: Text.ElideRight
            }
        }
        Text {
            visible: card.active && card.count > 1
            anchors.right: parent.right
            anchors.rightMargin: 9 * picks.unit
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 10 * picks.unit
            text: "UP/DN"
            color: card.ink
            font.family: root.globalFont
            font.pixelSize: Math.round(13 * picks.unit)
        }
    }

    Text {
        id: why
        visible: !!picks.selected.reason
        anchors.left: parent.left
        anchors.leftMargin: picks.side
        y: cards.y + cards.height + chrome.unit*1.25
        text: "WHY THIS PICK"
        color: root.accentColor
        font.family: root.globalFont
        font.pixelSize: Math.round(16 * picks.unit)
    }
    Text {
        anchors.left: why.right
        anchors.leftMargin: 12 * picks.unit
        anchors.right: parent.right
        anchors.rightMargin: picks.side
        y: why.y
        text: picks.selected.reason || ""
        color: root.secondaryColor
        font.family: root.globalFont
        font.pixelSize: why.font.pixelSize
        wrapMode: Text.WordWrap
        maximumLineCount: 2
        elide: Text.ElideRight
    }
}

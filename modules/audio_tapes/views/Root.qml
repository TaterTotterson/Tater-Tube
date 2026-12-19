import QtQuick
import Components

FocusScope {
    id: tapeRoot

    signal goBack()

    property var navParams: ({})
    property string moduleId: "com.240mp.audio_tapes"
    property var libraries: []
    property var albums: []
    property var tracks: []
    property int currentLibraryIndex: 0
    property int currentAlbumIndex: 0
    property int trackIndex: 0
    property string mode: "loading"
    readonly property bool menuSoundSessionActive: mode === "deck"
    property string statusText: "LOADING TAPES..."
    property string currentLibraryTitle: "TAPE DECK"
    property string currentAlbumTitle: "TAPE"
    property string currentAlbumArtist: "UNKNOWN ARTIST"
    property bool playing: false
    property bool paused: false

    readonly property bool musicPulseActive: root.themeLightingAvailable && root.themeLightingEnabled
        && root.musicPulseEnabled && root.themeLightingBrightness > 0 && root.menuAnimationsActive
        && mode === "deck" && playing && !paused && !fastForwarding
        && mpvController.running && !mpvController.muted && mpvController.volume > 0
    onMusicPulseActiveChanged: {
        if (!musicPulseActive && deviceSettingsBackend)
            deviceSettingsBackend.stopMusicPulse()
    }
    property string serverRequestStage: ""
    property string messageReturnMode: ""

    focus: true

    onMenuSoundSessionActiveChanged: {
        if (menuSoundPlayer)
            menuSoundPlayer.setContextActive("qml:tape-deck", menuSoundSessionActive)
    }

    function currentTrack() {
        if (trackIndex < 0 || trackIndex >= tracks.length) return ({})
        return tracks[trackIndex] || ({})
    }

    function currentTitle() {
        var track = currentTrack()
        return track.title || "NO TAPE"
    }

    function currentArtist() {
        var track = currentTrack()
        return track.artist || currentAlbumArtist || currentLibraryTitle || "UNKNOWN ARTIST"
    }

    function currentAlbum() {
        var track = currentTrack()
        return track.album || currentAlbumTitle || "TAPE"
    }

    function setTrackViewingActivity(track) {
        mpvController.setViewingContext({
            source: "tape_deck",
            media_id: track.ratingKey || track.key || "",
            media_type: "music",
            title: track.title || "TAPE",
            series_title: track.artist || currentAlbumArtist || "",
            artist: track.artist || currentAlbumArtist || "",
            album: track.album || currentAlbumTitle || "",
            provider: "server",
            module_id: moduleId
        })
    }

    function showAvailableLibraries(items) {
        if (serverRequestStage !== "libraries") return
        serverRequestStage = ""
        libraries = items || []
        if (libraries.length === 0) {
            mode = "message"
            statusText = "NO MUSIC LIBRARIES FOUND"
            return
        }

        mode = "libraries"
        currentLibraryIndex = Math.max(0, Math.min(currentLibraryIndex, libraries.length - 1))
        libraryList.currentIndex = currentLibraryIndex
    }

    function formatTime(ms) {
        var total = Math.max(0, Math.floor((ms || 0) / 1000))
        var m = Math.floor(total / 60)
        var s = total % 60
        return m + ":" + (s < 10 ? "0" + s : "" + s)
    }

    function loadLibraries() {
        libraries = []
        albums = []
        tracks = []
        if (usenetBackend.get_auth_state() !== "authed") {
            mode = "message"
            statusText = "PAIR IN SETTINGS > TATER TUBE SERVER"
            return
        }
        mode = "loading"
        statusText = "LOADING TAPES..."
        serverRequestStage = "libraries"
        usenetBackend.load_music_libraries()
    }

    function selectLibrary(index) {
        if (index < 0 || index >= libraries.length) return
        messageReturnMode = mode === "libraries" ? "libraries" : ""
        currentLibraryIndex = index
        var library = libraries[index] || ({})
        currentLibraryTitle = library.title || "TAPE DECK"
        currentAlbumIndex = 0
        albums = []
        tracks = []
        mode = "loading"
        statusText = "SCANNING TAPES..."
        serverRequestStage = "albums"
        usenetBackend.load_music_albums(library.sectionId || library.key || library.ratingKey || "")
    }

    function selectAlbum(index) {
        if (index < 0 || index >= albums.length) return
        messageReturnMode = "albums"
        currentAlbumIndex = index
        albumList.currentIndex = index
        var album = albums[index] || ({})
        currentAlbumTitle = album.title || "TAPE"
        currentAlbumArtist = album.artist || "UNKNOWN ARTIST"
        tracks = []
        mode = "loading"
        statusText = "LOADING " + currentAlbumTitle
        serverRequestStage = "tracks"
        usenetBackend.load_music_tracks(album.ratingKey || album.key || "")
    }

    function playTrack(index) {
        if (index < 0 || index >= tracks.length) return
        messageReturnMode = "tracks"
        endWind(false)
        if (playOrder.length !== tracks.length) resetOrder(false)
        trackIndex = index
        queueIndex = queuePosition
        trackList.currentIndex = index
        var track = currentTrack()
        statusText = "THREADING TAPE..."
        if (!track.streamUrl) {
            if (playing) stopDeck(false)
            mode = "message"
            statusText = "TAPE STREAM MISSING"
            return
        }
        mode = "deck"
        playing = true
        paused = false
        setTrackViewingActivity(track)
        mpvController.loadAudioAndPlay(track.streamUrl, 0.0, "", track.title || "TAPE")
    }

    function stopDeck(returnToTracks) {
        endWind(false)
        if (mpvController.running)
            mpvController.stop()
        playing = false
        paused = false
        if (returnToTracks)
            mode = "tracks"
    }

    function returnFromMessage() {
        var targetMode = messageReturnMode
        messageReturnMode = ""
        if (targetMode === "tracks" && tracks.length > 0) {
            mode = "tracks"
            trackList.currentIndex = Math.max(0, Math.min(trackIndex, tracks.length - 1))
            return
        }
        if (targetMode === "albums" && albums.length > 0) {
            mode = "albums"
            albumList.currentIndex = Math.max(0, Math.min(currentAlbumIndex, albums.length - 1))
            return
        }
        if (targetMode === "libraries" && libraries.length > 0) {
            mode = "libraries"
            libraryList.currentIndex = Math.max(0, Math.min(currentLibraryIndex, libraries.length - 1))
            return
        }
        if (tracks.length > 0) {
            mode = "tracks"
            trackList.currentIndex = Math.max(0, Math.min(trackIndex, tracks.length - 1))
            return
        }
        if (albums.length > 0) {
            mode = "albums"
            albumList.currentIndex = Math.max(0, Math.min(currentAlbumIndex, albums.length - 1))
            return
        }
        if (libraries.length > 0) {
            mode = "libraries"
            libraryList.currentIndex = Math.max(0, Math.min(currentLibraryIndex, libraries.length - 1))
            return
        }
        goBack()
    }

    // Keep the library list in album order. Only the play queue is shuffled.
    property var playOrder: []
    property bool shuffled: false
    property int repeatMode: 0
    property bool queueVisible: false
    property int queueIndex: 0
    readonly property int queuePosition: playOrder.length === tracks.length
        ? Math.max(0, playOrder.indexOf(trackIndex)) : trackIndex
    property int seekDirection: 0
    property int seekPosition: 0
    readonly property bool fastForwarding: seekDirection !== 0 && seeking
    property bool seeking: false

    function resetOrder(shuffle) {
        var order = []
        for (var i = 0; i < tracks.length; ++i)
            if (!shuffle || i !== trackIndex) order.push(i)
        if (shuffle) {
            for (var j = order.length - 1; j > 0; --j) {
                var k = Math.floor(Math.random() * (j+1))
                var temp = order[j]
                order[j] = order[k]
                order[k] = temp
            }
            order.unshift(trackIndex)
        }
        shuffled = shuffle
        playOrder = order
        queueIndex = queuePosition
    }

    function stepTrack(delta, natural) {
        if (!tracks.length) return
        if (playOrder.length !== tracks.length) resetOrder(false)
        var next = queuePosition + delta
        if (natural && repeatMode === 2) next = queuePosition
        if (natural && next >= tracks.length && repeatMode === 0) {
            stopDeck(true)
            return
        }
        playTrack(playOrder[(next + tracks.length) % tracks.length])
    }

    function toggleQueue() {
        queueIndex = queuePosition
        queueVisible = !queueVisible
    }

    function windStep() {
        if (!seekDirection || mpvController.duration <= 0) return
        if (!seeking) seekPosition = mpvController.position
        seeking = true
        seekPosition = Math.max(0, Math.min(mpvController.duration - 1, seekPosition + 2000 * seekDirection))
    }

    function endWind(commit) {
        var delta = seekDirection
        var wasSeeking = seeking
        seekDirection = 0
        seeking = false
        if (!commit || !delta || mode !== "deck") return
        if (wasSeeking) mpvController.seekTo(seekPosition)
        else stepTrack(delta, false)
    }

    Timer {
        id: windDelay
        running: tapeRoot.seekDirection !== 0
        interval: 330
        onTriggered: tapeRoot.windStep()
    }
    Timer {
        running: tapeRoot.fastForwarding
        interval: 100
        repeat: true
        onTriggered: tapeRoot.windStep()
    }
    onActiveFocusChanged: if (!activeFocus) endWind(false)
    onModeChanged: if (mode !== "deck") {
        endWind(false)
        queueVisible = false
    }

    Keys.onReleased: function(event) {
        if (event.isAutoRepeat || !seekDirection) return
        if (event.key === (seekDirection < 0 ? Qt.Key_Left : Qt.Key_Right)) {
            endWind(true)
            event.accepted = true
        }
    }

    Keys.onPressed: function(event) {
        if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
            if (mode === "deck") {
                if (queueVisible) toggleQueue()
                else stopDeck(true)
            } else if (mode === "tracks") {
                mode = "albums"
                albumList.currentIndex = currentAlbumIndex
            } else if (mode === "albums") {
                mode = "libraries"
            } else if (mode === "message") {
                returnFromMessage()
            } else {
                goBack()
            }
            event.accepted = true
            return
        }

        if (mode === "libraries") {
            if (event.key === Qt.Key_Up) {
                libraryList.currentIndex = Math.max(0, libraryList.currentIndex - 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Down) {
                libraryList.currentIndex = Math.min(libraryList.count - 1, libraryList.currentIndex + 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Left || event.key === Qt.Key_PageUp) {
                root.pageView(libraryList, -1)
                event.accepted = true
            } else if (event.key === Qt.Key_Right || event.key === Qt.Key_PageDown) {
                root.pageView(libraryList, 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                selectLibrary(libraryList.currentIndex)
                event.accepted = true
            }
            return
        }

        if (mode === "albums") {
            if (event.key === Qt.Key_Up) {
                albumList.currentIndex = Math.max(0, albumList.currentIndex - 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Down) {
                albumList.currentIndex = Math.min(albumList.count - 1, albumList.currentIndex + 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Left || event.key === Qt.Key_PageUp) {
                root.pageView(albumList, -1)
                event.accepted = true
            } else if (event.key === Qt.Key_Right || event.key === Qt.Key_PageDown) {
                root.pageView(albumList, 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                selectAlbum(albumList.currentIndex)
                event.accepted = true
            }
            return
        }

        if (mode === "tracks") {
            if (event.key === Qt.Key_Up) {
                trackList.currentIndex = Math.max(0, trackList.currentIndex - 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Down) {
                trackList.currentIndex = Math.min(trackList.count - 1, trackList.currentIndex + 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Left || event.key === Qt.Key_PageUp) {
                root.pageView(trackList, -1)
                event.accepted = true
            } else if (event.key === Qt.Key_Right || event.key === Qt.Key_PageDown) {
                root.pageView(trackList, 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                playTrack(trackList.currentIndex)
                event.accepted = true
            }
            return
        }

        if (mode === "deck") {
            var key = event.key
            if (key === Qt.Key_Up || key === Qt.Key_Down) {
                if (!queueVisible) toggleQueue()
                else queueIndex = Math.min(tracks.length - 1, Math.max(0, queueIndex + (key === Qt.Key_Up ? -1 : 1)))
            } else if (key === Qt.Key_Left || key === Qt.Key_Right) {
                if (!event.isAutoRepeat && !seekDirection) seekDirection = key === Qt.Key_Left ? -1 : 1
            } else if (event.isAutoRepeat || seekDirection) {
                event.accepted = true
                return
            } else if (key === Qt.Key_PageUp || key === Qt.Key_PageDown) {
                stepTrack(key === Qt.Key_PageUp ? -1 : 1, false)
            } else if (key === Qt.Key_X) {
                toggleQueue()
            } else if (key === Qt.Key_Y) {
                if (queueVisible) repeatMode = (repeatMode+1)%3
                else resetOrder(!shuffled)
            } else if (key === Qt.Key_Return || key === Qt.Key_Enter || key === Qt.Key_Space || key === Qt.Key_Menu) {
                if (queueVisible && (key === Qt.Key_Return || key === Qt.Key_Enter)) {
                    if (queueIndex !== queuePosition) playTrack(playOrder[queueIndex])
                    queueVisible = false
                } else {
                    mpvController.togglePause()
                }
            } else return
            event.accepted = true
        }
    }

    Component.onCompleted: loadLibraries()

    Component.onDestruction: {
        if (musicPulseActive && deviceSettingsBackend)
            deviceSettingsBackend.stopMusicPulse()
        if (menuSoundPlayer)
            menuSoundPlayer.setContextActive("qml:tape-deck", false)
        if (mpvController.running)
            mpvController.stop()
    }

    Connections {
        target: usenetBackend

        function onMusicLibrariesLoaded(items) {
            showAvailableLibraries(items)
        }

        function onMusicAlbumsLoaded(items) {
            if (serverRequestStage !== "albums") return
            serverRequestStage = ""
            albums = items || []
            if (albums.length === 0) {
                mode = "message"
                statusText = "NO SERVER ALBUMS FOUND"
                return
            }
            mode = "albums"
            currentAlbumIndex = Math.min(currentAlbumIndex, albums.length - 1)
            albumList.currentIndex = currentAlbumIndex
        }

        function onMusicTracksLoaded(items) {
            if (serverRequestStage !== "tracks") return
            serverRequestStage = ""
            tracks = items || []
            if (tracks.length === 0) {
                mode = "message"
                statusText = "NO SERVER TRACKS FOUND"
                return
            }
            mode = "tracks"
            trackIndex = 0
            resetOrder(false)
            trackList.currentIndex = 0
        }

        function onErrorOccurred(message) {
            if (serverRequestStage === "") return
            serverRequestStage = ""
            if (mode === "loading" || mode === "deck") {
                playing = false
                mode = "message"
                statusText = message || "TATER SERVER ERROR"
            }
        }
    }

    Connections {
        target: mpvController

        function onScriptMessageReceived(message, arg) {
            if (tapeRoot.musicPulseActive && message === "240mp-audio-level")
                deviceSettingsBackend.setMusicLevel(Number(arg))
        }

        function onPausedChanged(value) {
            tapeRoot.paused = value
        }

        function onPlaybackFinishedNaturally(finalPositionMs, finalDurationMs) {
            if (mode === "deck" && playing) stepTrack(1, true)
        }

        function onPlaybackFinished(finalPositionMs, finalDurationMs) {
            if (mode === "deck" && !mpvController.running) {
                playing = false
                mode = "tracks"
            }
        }

        function onPlaybackFailed() {
            if (mode !== "deck") return
            playing = false
            mode = "message"
            statusText = "TAPE JAMMED"
        }
    }

    StaticBackground {
        anchors.fill: parent
        themeName: root.currentTheme
        visible: root.staticBackgroundEnabled
        running: visible && mode !== "deck"
    }

    Rectangle {
        anchors.fill: parent
        color: root.staticBackgroundEnabled && mode !== "deck" ? "transparent" : root.surfaceColor
    }

    AppBar {
        visible: !chrome.visible && mode !== "deck"
        title: "TAPE DECK"
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.topMargin: root.headerTop
        anchors.leftMargin: root.headerLeft
    }

    Text {
        visible: mode === "loading" || mode === "message"
        text: statusText
        color: root.primaryColor
        font.family: root.globalFont
        font.capitalization: Font.AllUppercase
        anchors.centerIn: parent
        horizontalAlignment: Text.AlignHCenter
        width: root.sw * 0.78
        wrapMode: Text.WordWrap
        font.pixelSize: root.uiFont(0.045)
    }

    RetroFrame {
        id: chrome
        visible: libraryList.visible || albumList.visible || trackList.visible
        title: "Tape Deck"
        subtitle: albumList.visible ? currentLibraryTitle : trackList.visible ? currentAlbumTitle : ""
        action: trackList.visible ? "Play" : "Open"
    }
    SectionPanel {
        id: tapes
        readonly property var tape: (mode === "libraries" ? libraries[libraryList.currentIndex] : albums[albumList.currentIndex]) || ({})
        frame: chrome
        active: libraryList.visible || albumList.visible
        section: "tape"; fraction: .4
        heading: mode === "libraries" ? "Library" : "Album"
        picture: tape.poster || ""; delayed: true
        title: tape.title || ""
        summary: tape.artist || "Tater Tube Server"
    }
    ListView {
        id: libraryList
        visible: mode === "libraries"
        model: tapeRoot.libraries
        x: chrome.inset; y: chrome.bodyTop; height: chrome.space
        width: tapes.listWidth; clip: true
        delegate: RetroRow {
            unit: chrome.unit; height: chrome.row
            symbol: "tape"; label: modelData.title || ""
            band: index%2 === 0
            detail: ""
            selected: libraryList.currentIndex === index
            arrow: true
        }
    }
    ListView {
        id: albumList
        visible: mode === "albums"
        model: tapeRoot.albums
        x: chrome.inset; y: chrome.bodyTop; height: chrome.space
        width: tapes.listWidth; clip: true
        delegate: RetroRow {
            unit: chrome.unit; height: chrome.row
            number: String(index+1).padStart(2,"0")
            label: modelData.title || ""
            band: index%2 === 0
            selected: albumList.currentIndex === index
            detail: !tapes.visible ? modelData.artist || "" : ""
        }
    }
    MediaBanner {
        id: tapeBanner
        frame: chrome; section: "tape"
        visible: trackList.visible
        readonly property var track: tracks[trackList.currentIndex] || ({})
        heading: "Track " + String(trackList.currentIndex+1).padStart(2,"0")
        title: track.title || currentAlbumTitle
        summary: track.artist || currentAlbumArtist
        picture: track.poster || (albums[currentAlbumIndex] || {}).poster || ""
        fit: true
        column: "Tracks"; status: "Length"
    }
    ListView {
        id: trackList
        visible: mode === "tracks"
        model: tapeRoot.tracks
        x: chrome.inset; y: tapeBanner.y+tapeBanner.height
        width: chrome.span; height: chrome.space-tapeBanner.height; clip: true
        delegate: RetroRow {
            unit: chrome.unit; height: chrome.row
            number: String(index+1).padStart(2,"0")
            label: modelData.title || ""
            detail: modelData.durationDisplay || ""
            band: index%2 === 0
            selected: trackList.currentIndex === index
        }
    }

    Loader {
        anchors.fill: parent
        active: tapeRoot.mode === "deck"
        sourceComponent: Component { Mixtape { deck: tapeRoot } }
    }
}

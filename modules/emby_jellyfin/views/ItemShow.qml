import QtQuick
import Components

FocusScope {
    id: showRoot

    property var navParams: ({})

    signal navigateTo(string path, var params, var listState)
    signal goBack()

    property var item: navParams.item || {}
    property string libraryName: navParams.libraryName || ""

    property var seasons: []
    property bool isLoading: false

    // Focus rows: 0 = play button, 1 = season list
    property int focusRow: 0

    // When true, the next childrenLoaded signal carries episodes to play, not seasons to display
    property bool playOnLoad: false
    property bool waitingForOnDeck: false

    Connections {
        target: embyBackend

        function onChildrenLoaded(loadedItems) {
            if (showRoot.playOnLoad) {
                showRoot.playOnLoad = false
                showRoot.playBestEpisodeFromList(loadedItems)
            } else {
                showRoot.isLoading = false
                showRoot.seasons = loadedItems
                if (loadedItems.length > 0) seasonList.currentIndex = 0
            }
        }

        function onInProgressEpisodeLoaded(episodeItem) {
            if (!showRoot.waitingForOnDeck) return
            showRoot.waitingForOnDeck = false
            if (episodeItem && episodeItem.ratingKey) {
                // Found an in-progress episode — RSUM it directly
                showRoot.navigateTo("Item.qml", { item: episodeItem, libraryName: showRoot.libraryName }, {})
            } else {
                // No in-progress episode — fall back to first-unwatched logic
                showRoot.startPlayFallback()
            }
        }

        function onErrorOccurred(msg) {
            showRoot.isLoading = false
            showRoot.playOnLoad = false
            showRoot.waitingForOnDeck = false
            console.log("[ShowItem] Error: " + msg)
        }
    }

    function startPlayFallback() {
        if (seasons.length === 0) return
        var targetSeason = null
        for (var i = 0; i < seasons.length; i++) {
            if (seasons[i].viewedLeafCount < seasons[i].leafCount) {
                targetSeason = seasons[i]; break
            }
        }
        if (!targetSeason) targetSeason = seasons[0]
        showRoot.playOnLoad = true
        embyBackend.load_children(targetSeason.ratingKey)
    }

    function playBestEpisodeFromList(epList) {
        if (epList.length === 0) return
        var target = null
        for (var i = 0; i < epList.length; i++) {
            if (epList[i].viewOffset > 0) { target = epList[i]; break }
        }
        if (!target) {
            for (var j = 0; j < epList.length; j++) {
                if (!epList[j].viewCount || epList[j].viewCount === 0) { target = epList[j]; break }
            }
        }
        if (!target) target = epList[0]
        showRoot.navigateTo("Item.qml", { item: target, libraryName: libraryName }, {})
    }

    Component.onCompleted: {
        isLoading = true
        focusRow = 0
        if (item.ratingKey) embyBackend.load_children(item.ratingKey)
    }

    focus: true

    Keys.onUpPressed: {
        if (focusRow === 1) {
            if (seasonList.currentIndex > 0) {
                seasonList.currentIndex--
            } else {
                focusRow = 0
            }
        }
    }
    Keys.onDownPressed: {
        if (focusRow === 0) {
            if (seasons.length > 0) focusRow = 1
        } else {
            if (seasonList.currentIndex < seasons.length - 1)
                seasonList.currentIndex++
        }
    }
    Keys.onReturnPressed: {
        if (focusRow === 0) {
            if (seasons.length === 0) return
            showRoot.waitingForOnDeck = true
            embyBackend.load_on_deck_for(item.ratingKey)
        } else {
            var season = seasons[seasonList.currentIndex]
            if (!season) return
            showRoot.navigateTo("ItemSeason.qml", {
                item: season,
                showTitle: item.title,
                libraryName: libraryName
            }, { currentIndex: seasonList.currentIndex })
        }
    }
    Keys.onPressed: function(event) {
        if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
            goBack()
            event.accepted = true
        }
    }

    // ---
    // UI
    // ---

    RetroFrame {
        id: chrome
        title: "Series"; subtitle: libraryName
        action: focusRow ? "Open" : item.viewOffset ? "Resume" : "Play"
        notice: isLoading ? "Loading..." : ""
    }
    MediaBanner {
        id: banner
        frame: chrome; section: "vod"
        heading: "Series"
        title: item.title || ""
        summary: [item.year, seasons.length + (seasons.length === 1 ? " season" : " seasons")].filter(Boolean).join(" • ")
        selected: focusRow === 0; action: item.viewOffset ? "Resume" : "Play"
        picture: item.backdrop || item.poster || ""; fit: !item.backdrop
        column: "Seasons"; status: "Progress"
    }
    ListView {
        id: seasonList
        model: seasons; clip: true
        x: chrome.inset; y: banner.y+banner.height
        width: chrome.span; height: chrome.space-banner.height-summaryContainer.height
        delegate: RetroRow {
            unit: chrome.unit; height: chrome.row
            selected: focusRow === 1 && seasonList.currentIndex === index
            band: index%2 === 0; symbol: "tube"
            label: modelData.title || ""
            detail: modelData.leafCount ? (modelData.viewedLeafCount || 0) + "/" + modelData.leafCount : "Open"
            progress: modelData.leafCount ? (modelData.viewedLeafCount || 0)/modelData.leafCount : -1
        }
    }
    Item {
        id: summaryContainer
        x: chrome.inset; y: seasonList.y+seasonList.height
        width: chrome.span; height: item.summary ? chrome.row : 0
        clip: true
        RetroText {
            id: summaryText
            width: parent.width; text: item.summary || ""
            wrapMode: Text.WordWrap; font.capitalization: Font.MixedCase
            font.pixelSize: Math.round(chrome.unit*3.4)
        }
        SequentialAnimation {
            running: summaryText.implicitHeight > summaryContainer.height && root.menuAnimationsActive !== false
            loops: Animation.Infinite
            onRunningChanged: if (!running) summaryText.y = 0
            PauseAnimation { duration: 3000 }
            NumberAnimation {
                target: summaryText; property: "y"
                to: summaryContainer.height - summaryText.implicitHeight
                duration: Math.abs(to) * 120
            }
            PauseAnimation { duration: 4000 }
            PropertyAction { target: summaryText; property: "y"; value: 0 }
        }
    }
}

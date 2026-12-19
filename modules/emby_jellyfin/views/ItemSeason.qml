import QtQuick
import Components

FocusScope {
    id: seasonRoot

    property var navParams: ({})

    signal navigateTo(string path, var params, var listState)
    signal goBack()

    property var item: navParams.item || {}
    property string showTitle: navParams.showTitle || item.grandparentTitle || ""
    property string libraryName: navParams.libraryName || ""

    property var episodes: []
    property bool isLoading: false

    // Focus rows: 0 = play button, 1 = episode list
    property int focusRow: 0

    Connections {
        target: embyBackend

        function onChildrenLoaded(loadedItems) {
            seasonRoot.isLoading = false
            seasonRoot.episodes = loadedItems
            if (loadedItems.length > 0) {
                episodeList.currentIndex = 0
            }
        }

        function onErrorOccurred(msg) {
            seasonRoot.isLoading = false
            console.log("[SeasonItem] Error: " + msg)
        }
    }

    Component.onCompleted: {
        isLoading = true
        focusRow = 0
        if (item.ratingKey) embyBackend.load_children(item.ratingKey)
    }

    focus: true

    Keys.onUpPressed: {
        if (focusRow === 1) {
            if (episodeList.currentIndex > 0) {
                episodeList.currentIndex--
            } else {
                focusRow = 0
            }
        }
    }
    Keys.onDownPressed: {
        if (focusRow === 0) {
            if (episodes.length > 0) focusRow = 1
        } else {
            if (episodeList.currentIndex < episodes.length - 1)
                episodeList.currentIndex++
        }
    }
    Keys.onReturnPressed: {
        if (focusRow === 0) {
            playBestEpisode()
        } else {
            var ep = episodes[episodeList.currentIndex]
            if (!ep) return
            seasonRoot.navigateTo("Item.qml", {
                item: ep,
                libraryName: libraryName
            }, { currentIndex: episodeList.currentIndex })
        }
    }
    Keys.onPressed: function(event) {
        if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
            goBack()
            event.accepted = true
        }
    }

    function playBestEpisode() {
        if (episodes.length === 0) return
        var target = null
        // 1. In-progress episode (viewOffset > 0)
        for (var i = 0; i < episodes.length; i++) {
            if (episodes[i].viewOffset > 0) { target = episodes[i]; break }
        }
        // 2. First unwatched episode (viewCount === 0)
        if (!target) {
            for (var j = 0; j < episodes.length; j++) {
                if (!episodes[j].viewCount || episodes[j].viewCount === 0) { target = episodes[j]; break }
            }
        }
        // 3. All watched — start from beginning
        if (!target) {
            target = episodes[0]
        }
        var ep = Object.assign({}, target)
        // For cases 2 and 3 ensure we start from beginning
        if (!ep.viewOffset) ep.viewOffset = 0
        seasonRoot.navigateTo("Item.qml", {
            item: ep,
            libraryName: libraryName
        }, {})
    }

    // ---
    // UI
    // ---

    readonly property bool inProgress: episodes.some(function(ep) { return ep.viewOffset > 0 })
    RetroFrame {
        id: chrome
        title: "Episodes"; subtitle: libraryName
        action: focusRow ? "Open" : inProgress ? "Resume" : "Play"
        notice: isLoading ? "Loading..." : ""
    }
    MediaBanner {
        id: banner
        frame: chrome; section: "vod"
        heading: item.index === 0 ? "Specials" : item.index ? "Season " + item.index : item.title || "Season"
        title: showTitle
        summary: [item.originallyAvailableAt ? item.originallyAvailableAt.substring(0,4) : item.year,
                  episodes.length + (episodes.length === 1 ? " episode" : " episodes")].filter(Boolean).join(" • ")
        selected: focusRow === 0; action: inProgress ? "Resume" : "Play"
        picture: item.backdrop || item.poster || ""; fit: !item.backdrop
        column: "Episode title"; status: "Status"
    }
    ListView {
        id: episodeList
        model: episodes; clip: true
        x: chrome.inset; y: banner.y+banner.height
        width: chrome.span; height: chrome.space-banner.height
        delegate: RetroRow {
            unit: chrome.unit; height: chrome.row
            selected: focusRow === 1 && episodeList.currentIndex === index
            band: index%2 === 0
            label: {
                const season = modelData.parentIndex != null ? "S"+modelData.parentIndex : ""
                const ep = modelData.index ? "E"+modelData.index : ""
                return (season || ep ? season+ep+": " : "") + (modelData.title || "")
            }
            detail: modelData.viewOffset > 0 ? "Resume" : modelData.viewCount ? "Watched" : modelData.durationDisplay || ""
            progress: modelData.viewOffset && modelData.duration ? modelData.viewOffset/modelData.duration : -1
        }
    }
}

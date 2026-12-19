pragma ComponentBehavior: Bound

import QtQuick
import Components

FocusScope {
    id: seasonRoot

    property var navParams: ({})
    property var navListState: navParams.navListState || ({})

    signal navigateTo(string path, var params, var listState)
    signal goBack

    property var item: navParams.item || {}
    property string showTitle: navParams.showTitle || item.seriesTitle || ""
    property string libraryName: navParams.libraryName || "LOCAL"
    property var episodes: []
    property bool isLoading: false
    property int focusRow: 0
    property string errorText: ""

    function numericValue(value, fallback) {
        var number = Number(value);
        return isFinite(number) ? number : (fallback || 0);
    }

    function hasResume(row) {
        return numericValue(row && row.viewOffset, 0) > 0 || numericValue(row && row.viewOffsetSeconds, 0) > 0;
    }

    function isEpisode(row) {
        return row && (row.type || "") === "localFile" && (row.streamUrl || "") !== "";
    }

    function bestEpisode(rows) {
        rows = rows || [];
        for (var i = 0; i < rows.length; i++) {
            if (isEpisode(rows[i]) && hasResume(rows[i]))
                return rows[i];
        }
        for (var j = 0; j < rows.length; j++) {
            if (isEpisode(rows[j]))
                return rows[j];
        }
        return null;
    }

    function episodeLabel(row) {
        if (!row)
            return "";
        var title = row.title || "";
        if (title.match(/^S\d+E\d+/i))
            return title;
        var path = row.path || "";
        var match = path.match(/s(\d+)[ ._-]*e(\d+)/i);
        if (match)
            return "S" + match[1] + "E" + match[2] + ": " + title;
        return title;
    }

    function playEpisode(row) {
        if (!row)
            return;
        if ((row.type || "") === "localFolder") {
            openFolder(row);
            return;
        }
        if (!isEpisode(row)) {
            errorText = "EPISODE STREAM MISSING";
            return;
        }
        var episode = Object.assign({}, row);
        if (!episode.seriesTitle)
            episode.seriesTitle = showTitle;
        navigateTo("LocalPlayer.qml", {
            item: episode,
            title: episode.title || "EPISODE"
        }, {
            currentIndex: episodeList.currentIndex
        });
    }

    function playBestEpisode() {
        var episode = bestEpisode(episodes);
        if (episode) {
            playEpisode(episode);
            return;
        }
        if (episodes.length > 0 && (episodes[0].type || "") === "localFolder") {
            openFolder(episodes[0]);
            return;
        }
        errorText = "NO EPISODES FOUND";
    }

    function openFolder(row) {
        if (!row)
            return;
        errorText = "";
        isLoading = true;
        usenetBackend.load_local_items(row.categoryId || item.categoryId || "", row.path || "", row.sourceIndex !== undefined ? row.sourceIndex : (item.sourceIndex || 0), row.title || "Season");
    }

    Connections {
        target: usenetBackend

        function onItemsLoaded(categoryTitle, rows) {
            seasonRoot.isLoading = false;
            seasonRoot.episodes = rows || [];
            seasonRoot.errorText = seasonRoot.episodes.length === 0 ? "NO EPISODES FOUND" : "";
            if (seasonRoot.episodes.length > 0) {
                var restore = (navListState.currentIndex !== undefined) ? navListState.currentIndex : 0;
                episodeList.currentIndex = Math.min(restore, seasonRoot.episodes.length - 1);
                episodeList.positionViewAtIndex(episodeList.currentIndex, ListView.Contain);
            }
        }

        function onErrorOccurred(message) {
            seasonRoot.isLoading = false;
            seasonRoot.errorText = message || "SEASON LOAD FAILED";
        }
    }

    Component.onCompleted: {
        isLoading = true;
        focusRow = 0;
        errorText = "";
        usenetBackend.load_local_items(item.categoryId || "", item.path || "", item.sourceIndex || 0, item.title || "Season");
    }

    focus: true

    Keys.onUpPressed: {
        if (focusRow === 1) {
            if (episodeList.currentIndex > 0)
                episodeList.currentIndex--;
            else
                focusRow = 0;
        }
    }
    Keys.onDownPressed: {
        if (focusRow === 0) {
            if (episodes.length > 0)
                focusRow = 1;
        } else if (episodeList.currentIndex < episodes.length - 1) {
            episodeList.currentIndex++;
        }
    }
    Keys.onLeftPressed: {
        if (focusRow === 1 && episodeList.count > 0) {
            var rows = Math.max(1, Math.floor(episodeList.height / chrome.row) - 1);
            episodeList.currentIndex = Math.max(0, episodeList.currentIndex - rows);
            episodeList.positionViewAtIndex(episodeList.currentIndex, ListView.Contain);
        }
    }
    Keys.onRightPressed: {
        if (focusRow === 1 && episodeList.count > 0) {
            var rows = Math.max(1, Math.floor(episodeList.height / chrome.row) - 1);
            episodeList.currentIndex = Math.min(episodeList.count - 1, episodeList.currentIndex + rows);
            episodeList.positionViewAtIndex(episodeList.currentIndex, ListView.Contain);
        }
    }
    Keys.onEnterPressed: focusRow === 0 ? playBestEpisode() : playEpisode(episodes[episodeList.currentIndex])
    Keys.onReturnPressed: {
        if (focusRow === 0) {
            playBestEpisode();
        } else {
            playEpisode(episodes[episodeList.currentIndex]);
        }
    }
    Keys.onPressed: function (event) {
        if (event.key === Qt.Key_X && chrome.xAction) {
            if (hasResume(highlighted))
                playEpisode(Object.assign({},highlighted,{viewOffset:0,viewOffsetSeconds:0}))
            else playBestEpisode();
            event.accepted = true;
        } else if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
            goBack();
            event.accepted = true;
        }
    }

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

    readonly property var suggested: bestEpisode(episodes)
    readonly property var highlighted: (focusRow === 0 ? suggested : episodes[episodeList.currentIndex]) || ({})
    RetroFrame {
        id: chrome
        title: "Episodes"
        subtitle: libraryName
        action: highlighted.type === "localFolder" ? "Open" : hasResume(highlighted) ? "Resume" : "Play"
        xAction: hasResume(highlighted) ? "Restart"
                 : focusRow && suggested && highlighted.streamUrl !== suggested.streamUrl
                   ? (hasResume(suggested) ? "Resume" : "Play first") : ""
        notice: isLoading ? "Loading..." : errorText
    }
    MediaBanner {
        id: banner
        frame: chrome
        heading: item.title || "Season"
        title: showTitle || item.seriesTitle || ""
        summary: episodes.length + (episodes.length === 1 ? " episode" : " episodes")
        selected: focusRow === 0
        action: suggested ? (hasResume(suggested) ? "Resume " : "Play ") + episodeLabel(suggested) : "Open"
        picture: highlighted.episodeStill || item.backdrop || highlighted.backdrop
                 || item.seasonPoster || item.poster || item.seriesPoster || ""
        fit: !(highlighted.episodeStill || item.backdrop || highlighted.backdrop)
        column: "Episode title"; status: "Status"
    }
    ListView {
        id: episodeList
        x: chrome.inset; y: banner.y+banner.height
        width: chrome.span; height: chrome.space-banner.height
        model: episodes; clip: true
        delegate: ProgramRow {
            unit: chrome.unit; height: chrome.row
            selected: seasonRoot.focusRow === 1 && episodeList.currentIndex === index
            label: seasonRoot.episodeLabel(modelData)
        }
    }
}

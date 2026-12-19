pragma ComponentBehavior: Bound

import QtQuick
import Components

FocusScope {
    id: showRoot

    property var navParams: ({})
    property var navListState: navParams.navListState || ({})

    signal navigateTo(string path, var params, var listState)
    signal goBack

    property var item: navParams.item || {}
    property string libraryName: navParams.libraryName || "LOCAL"
    property var rows: []
    property bool isLoading: false
    property string errorText: ""

    readonly property bool rowsAreEpisodes: rows.length > 0 && (rows[0].type || "") === "localFile"
    readonly property bool rowsAreSeries: containsSeries(rows)

    function containsSeries(sourceRows) {
        for (var i = 0; i < (sourceRows || []).length; i++) {
            var row = sourceRows[i] || {};
            if ((row.type || "") === "localFolder"
                    && String(row.mediaType || "").toLowerCase() === "show")
                return true;
        }
        return false;
    }

    function activeList() {
        return rowsAreSeries ? archive.list : childList;
    }

    function numericValue(value, fallback) {
        var number = Number(value);
        return isFinite(number) ? number : (fallback || 0);
    }

    function hasResume(row) {
        return numericValue(row && row.viewOffset, 0) > 0 || numericValue(row && row.viewOffsetSeconds, 0) > 0;
    }

    readonly property var quickEpisode: {
        if (rowsAreSeries) return (rows[archive.list.currentIndex] || {}).resumeItem || null
        if (rowsAreEpisodes) return rows.find(hasResume) || rows[0]
        return item.resumeItem || null
    }

    function playEpisode(row) {
        if (!row)
            return;
        var episode = Object.assign({}, row);
        if (!episode.seriesTitle)
            episode.seriesTitle = item.title || "";
        navigateTo("LocalPlayer.qml", {
            item: episode,
            title: episode.title || "EPISODE"
        }, {
            currentIndex: activeList().currentIndex
        });
    }

    function openRow(row) {
        if (!row)
            return;
        var type = String(row.type || "");
        if (type === "localFile") {
            playEpisode(row);
            return;
        }
        if (type === "localFolder") {
            if (String(row.mediaType || "").toLowerCase() === "show") {
                navigateTo("LocalShow.qml", {
                    item: row,
                    libraryName: libraryName
                }, {
                    currentIndex: activeList().currentIndex
                });
                return;
            }
            navigateTo("LocalSeason.qml", {
                item: row,
                showTitle: item.title || "",
                libraryName: libraryName
            }, {
                currentIndex: activeList().currentIndex
            });
            return;
        }
        errorText = "SEASON UNAVAILABLE";
    }

    function childLabel(row) {
        if (!row)
            return "";
        var title = row.title || "";
        if ((row.type || "") !== "localFile")
            return title;
        if (title.match(/^S\d+E\d+/i))
            return title;
        var path = row.path || "";
        var match = path.match(/s(\d+)[ ._-]*e(\d+)/i);
        if (match)
            return "S" + match[1] + "E" + match[2] + ": " + title;
        return title;
    }

    function showSubtitle() {
        var parts = [];
        if (rows.length > 0) {
            if (rowsAreEpisodes)
                parts.push(rows.length + (rows.length === 1 ? " EPISODE" : " EPISODES"));
            else
                parts.push(rows.length + (rows.length === 1 ? " SEASON" : " SEASONS"));
        }
        if ((item.path || "") !== "")
            parts.push(item.path);
        return parts.join(" - ");
    }

    Connections {
        target: usenetBackend

        function onItemsLoaded(categoryTitle, loadedRows) {
            showRoot.isLoading = false;
            showRoot.rows = loadedRows || [];
            showRoot.errorText = showRoot.rows.length === 0 ? "NO SEASONS FOUND" : "";
            if (showRoot.rows.length > 0) {
                var restore = (navListState.currentIndex !== undefined) ? navListState.currentIndex : 0;
                var list = showRoot.activeList();
                list.currentIndex = Math.min(restore, showRoot.rows.length - 1);
                list.positionViewAtIndex(list.currentIndex, ListView.Contain);
            }
        }

        function onErrorOccurred(message) {
            showRoot.isLoading = false;
            showRoot.errorText = message || "SERIES LOAD FAILED";
        }
    }

    Component.onCompleted: {
        isLoading = true;
        errorText = "";
        usenetBackend.load_local_items(item.categoryId || "", item.path || "", item.sourceIndex || 0, item.title || "Show");
    }

    focus: true

    Keys.onUpPressed: {
        var list = activeList();
        if (list.currentIndex > 0)
            list.currentIndex--;
    }
    Keys.onDownPressed: {
        var list = activeList();
        if (list.currentIndex < rows.length - 1)
            list.currentIndex++;
    }
    Keys.onLeftPressed: {
        var list = activeList();
        if (list.count > 0) {
            var rowHeight = rowsAreSeries ? list.height/7 : chrome.row;
            var pageRows = Math.max(1, Math.floor(list.height / rowHeight) - 1);
            list.currentIndex = Math.max(0, list.currentIndex - pageRows);
            list.positionViewAtIndex(list.currentIndex, ListView.Contain);
        }
    }
    Keys.onRightPressed: {
        var list = activeList();
        if (list.count > 0) {
            var rowHeight = rowsAreSeries ? list.height/7 : chrome.row;
            var pageRows = Math.max(1, Math.floor(list.height / rowHeight) - 1);
            list.currentIndex = Math.min(list.count - 1, list.currentIndex + pageRows);
            list.positionViewAtIndex(list.currentIndex, ListView.Contain);
        }
    }
    Keys.onEnterPressed: openRow(rows[activeList().currentIndex])
    Keys.onReturnPressed: {
        openRow(rows[activeList().currentIndex]);
    }
    Keys.onPressed: function (event) {
        if (event.key === Qt.Key_X && quickEpisode && quickEpisode.streamUrl) {
            event.accepted = true
            playEpisode(quickEpisode)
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

    RetroFrame {
        id: chrome
        title: rowsAreSeries ? item.title || "TV Shows" : "Series"
        subtitle: libraryName
        action: rowsAreEpisodes ? (hasResume(rows[childList.currentIndex]) ? "Resume" : "Play") : "Open"
        xAction: quickEpisode && quickEpisode.streamUrl ? (hasResume(quickEpisode) ? "Resume" : "Play first") : ""
        notice: isLoading ? "Loading..." : errorText
    }
    SeriesArchive {
        id: archive
        visible: rowsAreSeries
        frame: chrome; rows: showRoot.rows
    }
    MediaBanner {
        id: banner
        visible: !rowsAreSeries
        frame: chrome
        heading: "Series"
        title: item.title || ""
        summary: showSubtitle()
        action: chrome.xAction ? chrome.xAction + " " + (quickEpisode.title || "") : ""
        picture: item.pixelPoster || item.backdrop || item.seriesPoster || item.poster || ""
        fit: !!item.pixelPoster || !item.backdrop
        column: rowsAreEpisodes ? "Episode title" : "Seasons"
        status: "Status"
    }
    ListView {
        id: childList
        visible: !rowsAreSeries
        x: chrome.inset; y: banner.y+banner.height
        width: chrome.span; height: chrome.space-banner.height
        model: visible ? rows : []
        clip: true
        delegate: ProgramRow {
            unit: chrome.unit; height: chrome.row
            selected: childList.currentIndex === index
            label: showRoot.childLabel(modelData)
        }
    }
}

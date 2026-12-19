pragma ComponentBehavior: Bound

import QtQuick
import Components
import "../../shared/TaterBumpers.js" as TaterBumpers

FocusScope {
    id: usenetRoot

    signal goBack()
    signal navigateTo(string path, var params, var listState)

    property var navParams: ({})
    property string moduleId: "com.240mp.usenet"
    property var _moduleInfo: appCore.get_module_info(moduleId)
    property string moduleName: _moduleInfo.name || "THE TUBE"
    property string moduleIcon: _moduleInfo.icon || ""

    property string mode: "loading"
    property bool menuSoundSessionActive: false
    property string statusText: "LOADING THE TUBE..."
    property var categories: []
    property var subcategories: []
    property var categoryStack: []
    property var itemStack: []
    property var libraryRequest: null
    property int restoreItem: 0
    property var shortcutRows: []
    property var categoryRows: mode === "subcategories" ? subcategories : shortcutRows.concat(categories)
    property var items: []
    property var streams: []
    readonly property bool browsingSeries: mode === "items"
                                                   && items.length > 0
                                                   && String((items[0] || {}).mediaType || "").toLowerCase() === "show"
    readonly property bool browsingMovies: mode === "items" && items.length > 0
        && items[0].mediaType === "movie" && (items[0].type === "localFile" || items[0].type === "discovery")
    readonly property bool useMovieShelf: browsingMovies && items.some(row => row.pixelPoster || row.poster || row.seriesPoster)
    property bool movieDetails: false
    onBrowsingMoviesChanged: if (!browsingMovies) movieDetails = false
    readonly property bool localMovie: browsingMovies && preview.entry.type === "localFile"
    readonly property bool resumable: itemViewOffsetMs(preview.entry) > 0
    readonly property var resumeEpisode: browsingSeries && preview.entry.resumeItem
                                           && preview.entry.resumeItem.streamUrl ? preview.entry.resumeItem : null
    property bool showShortcut: navParams.openShows === true && !navParams.navListState
    property int currentCategoryIndex: 0
    property int currentSubcategoryIndex: 0
    property int currentItemIndex: 0
    property int currentStreamIndex: 0
    property string currentGroupTitle: ""
    property string currentCategoryTitle: ""
    property string searchQuery: ""
    property string pendingSearchMediaType: ""
    property string pendingRequestId: ""
    property string pendingTitle: ""
    property bool playbackStarted: false
    property string streamInfoText: ""
    property bool currentStreamUsesServer: false
    property var currentPlaybackItem: ({})
    property int currentPlaybackBaseOffsetMs: 0
    property bool currentPlaybackCompleted: false
    property var pendingPlaybackItem: ({})
    property bool nzbMovieBumperActive: false
    property bool nzbStreamResponseReady: false
    property string messageReturnMode: ""

    focus: true

    onMenuSoundSessionActiveChanged: {
        if (menuSoundPlayer)
            menuSoundPlayer.setContextActive("qml:usenet-stream", menuSoundSessionActive)
    }

    function settingValue(key, fallback) {
        var value = appCore.get_setting(moduleId, key)
        if (value === undefined || value === null || value === "") return fallback
        return value
    }

    function newRequestId() {
        return Date.now().toString() + "-" + Math.floor(Math.random() * 1000000).toString()
    }

    function setListIndex(list, index) {
        if (!list || list.count <= 0) return
        list.currentIndex = Math.max(0, Math.min(list.count - 1, index))
        list.positionViewAtIndex(list.currentIndex, ListView.Contain)
    }

    function pageList(list, direction) {
        if (!list || list.count <= 0) return
        if (list === shelf.list) {
            setListIndex(list, list.currentIndex + direction * shelf.columns)
            return
        }
        var rowHeight = list === archive.list ? list.height/7 : chrome.row
        var rows = Math.max(1, Math.floor(list.height / rowHeight) - 1)
        setListIndex(list, list.currentIndex + direction * rows)
    }

    function activeItemList() {
        return browsingSeries ? archive.list : useMovieShelf ? shelf.list : itemList
    }

    // Resolve the real server category, including nested Local groups. Custom
    // names without a recognizable TV category fall back to the regular menu.
    function tvPath(rows) {
        for (let i = 0; i < rows.length; ++i) {
            const row = rows[i]
            if (row.type === "local" && [row.category, row.title, row.mediaType,
                    String(row.id || "").replace(/^local:/,"")].some(function(value) {
                return /^(tv|tvshows?|tvseries|television|series|shows?)$/i.test(String(value || "").replace(/[ ._-]/g,""))
            })) return [i]
            if (row.children && row.children.length) {
                const path = tvPath(row.children)
                if (path.length) return [i].concat(path)
            }
        }
        return []
    }

    function listState() {
        return {categories, subcategories, categoryStack, currentGroupTitle, currentCategoryIndex,
                currentSubcategoryIndex, itemStack, libraryRequest, items: libraryRequest ? [] : items,
                currentCategoryTitle, currentItemIndex}
    }

    function loadLibrary(request) {
        libraryRequest = request
        if (request.type === "continue") usenetBackend.load_continue_watching()
        else if (request.type === "localDiscover") usenetBackend.load_items(request.id, currentCategoryTitle)
        else usenetBackend.load_local_items(request.id, request.path || "",
                                           request.sourceIndex ?? -1, currentCategoryTitle)
    }

    function openLocal(row) {
        navigateTo("LocalPlayer.qml", {item: row, title: row.title || "Local"}, listState())
    }

    function refresh() {
        var status = usenetBackend.get_setup_status()
        if (!status.configured) {
            mode = "message"
            statusText = "PAIR IN SETTINGS > TATER TUBE SERVER"
            return
        }
        loadCategories()
    }

    function loadCategories() {
        if (mode === "categories" || mode === "subcategories" ||
                mode === "items" || mode === "search")
            messageReturnMode = mode
        mode = "loading"
        statusText = "LOADING CATEGORIES..."
        usenetBackend.load_categories()
    }

    function showSearch() {
        mode = "search"
        statusText = "SEARCH STREAM"
        searchField.text = searchQuery
        searchFocusTimer.restart()
    }

    function runSearch() {
        var query = (searchField.text || "").trim()
        searchForTitle(query, "")
    }

    function searchForTitle(query, mediaTypeHint) {
        libraryRequest = null
        query = (query || "").trim()
        searchQuery = query
        if (query.length < 3) {
            pendingSearchMediaType = ""
            statusText = "ENTER 3 OR MORE LETTERS"
            searchFocusTimer.restart()
            return
        }
        pendingSearchMediaType = String(mediaTypeHint || "").toLowerCase()
        currentCategoryTitle = "Search: " + query
        messageReturnMode = mode
        mode = "loading"
        statusText = "SEARCHING " + query
        usenetBackend.search_items(query)
    }

    function cleanUpper(value) {
        return String(value || "").trim().toUpperCase()
    }

    function queryValue(url, key) {
        var escaped = String(key || "").replace(/[.*+?^${}()|[\]\\]/g, "\\$&")
        var match = String(url || "").match(new RegExp("[?&]" + escaped + "=([^&]*)"))
        if (!match)
            return ""
        return decodeURIComponent(String(match[1]).replace(/\+/g, " "))
    }

    function profileLabel(value) {
        var profile = cleanUpper(value).replace(/_/g, " ")
        if (profile === "CRT 480P")
            return "CRT 480P"
        if (profile === "HDMI 1080P")
            return "HDMI 1080P"
        if (profile === "HDMI 4K")
            return "HDMI 4K"
        return profile
    }

    function formatRate(bytesPerSecond) {
        var value = Number(bytesPerSecond || 0)
        if (!isFinite(value) || value <= 0)
            return ""
        if (value >= 1024 * 1024)
            return (value / (1024 * 1024)).toFixed(1) + " MB/S"
        if (value >= 1024)
            return Math.round(value / 1024) + " KB/S"
        return Math.round(value) + " B/S"
    }

    function plannedStreamInfo(playbackUrl) {
        if (queryValue(playbackUrl, "transcode") === "0")
            return "SERVER STREAM | DIRECT PLAY"

        var profile = profileLabel(queryValue(playbackUrl, "profile"))
        var parts = ["SERVER TRANSCODE", "HW AUTO"]
        if (profile !== "")
            parts.push(profile)
        return parts.join(" | ")
    }

    function numericValue(value, fallback) {
        var number = Number(value)
        return isFinite(number) ? number : (fallback || 0)
    }

    function itemViewOffsetMs(item) {
        if (!item)
            return 0
        var offset = numericValue(item.viewOffset, 0)
        if (offset <= 0)
            offset = numericValue(item.viewOffsetSeconds, 0) * 1000
        return Math.max(0, Math.round(offset))
    }

    function itemDurationMs(item) {
        if (!item)
            return 0
        var duration = numericValue(item.duration, 0)
        if (duration > 0)
            return Math.round(duration * 1000)
        duration = numericValue(item.durationSeconds, 0)
        return duration > 0 ? Math.round(duration * 1000) : 0
    }

    function urlWithStartOffset(url, offset) {
        if (!url || !offset || offset <= 0)
            return url
        var hashIndex = url.indexOf("#")
        var base = hashIndex >= 0 ? url.slice(0, hashIndex) : url
        var hash = hashIndex >= 0 ? url.slice(hashIndex) : ""
        var separator = base.indexOf("?") >= 0 ? "&" : "?"
        return base + separator + "start=" + encodeURIComponent(offset.toFixed(3)) + hash
    }

    function itemDetail(row) {
        if (itemViewOffsetMs(row) > 0)
            return "RSUM"
        return row.sizeText || row.date || ""
    }

    function hasPlaybackStateItem() {
        return currentPlaybackItem
                && ((currentPlaybackItem.playStateId || "") !== ""
                    || (currentPlaybackItem.path || "") !== "")
                && (currentPlaybackItem.type || "") === "localFile"
    }

    function currentPlaybackPositionMs() {
        var position = numericValue(mpvController.position, 0)
        if (currentPlaybackBaseOffsetMs > 0 && position < currentPlaybackBaseOffsetMs)
            position += currentPlaybackBaseOffsetMs
        return Math.max(0, Math.round(position))
    }

    function currentPlaybackDurationMs() {
        var duration = numericValue(mpvController.duration, 0)
        var itemDuration = itemDurationMs(currentPlaybackItem)
        if (duration <= 0 || (itemDuration > 0 && duration < currentPlaybackPositionMs()))
            duration = itemDuration
        return Math.max(0, Math.round(duration))
    }

    function saveCurrentPlayState(completed) {
        if (!hasPlaybackStateItem() || currentPlaybackCompleted)
            return
        var positionMs = currentPlaybackPositionMs()
        var durationMs = currentPlaybackDurationMs()
        currentPlaybackCompleted = completed === true
        usenetBackend.save_play_state({
            playStateId: currentPlaybackItem.playStateId || "",
            seriesId: currentPlaybackItem.seriesStateId || "",
            title: currentPlaybackItem.title || "LOCAL",
            seriesTitle: currentPlaybackItem.seriesTitle || "",
            mediaType: currentPlaybackItem.mediaType || "",
            categoryId: currentPlaybackItem.categoryId || "",
            sourceIndex: currentPlaybackItem.sourceIndex || 0,
            path: currentPlaybackItem.path || "",
            positionMs: completed ? durationMs : positionMs,
            durationMs: durationMs,
            completed: completed === true
        })
    }

    function streamInfoFromActiveStream(row) {
        if (!row)
            return ""

        var status = cleanUpper(row["status"])
        var speed = formatRate(row["bytes_per_second"])
        var profile = profileLabel(row["transcode_name"] || row["transcode_profile"])
        var codec = cleanUpper(row["video_codec"])
        var accel = cleanUpper(row["hardware_acceleration"])
        var parts = []

        if (row["transcoded"] === true) {
            if (row["hardware_active"] === true && accel !== "")
                parts.push("HW " + accel)
            else
                parts.push("SOFTWARE")
            if (codec !== "")
                parts.push(codec)
            if (profile !== "")
                parts.push(profile)
        } else {
            parts.push(status === "STARTING" || status === "BUFFERING"
                       ? "SERVER STREAM" : "DIRECT PLAY")
        }

        if (speed !== "")
            parts.push(speed)
        if (status !== "" && status !== "TRANSCODING")
            parts.push(status)
        return parts.join(" | ")
    }

    function updateStreamOverlayInfo(info) {
        var text = cleanUpper(info)
        if (text === "")
            return
        streamInfoText = text
        if (mpvController.running)
            mpvController.sendScriptMessage("240mp-ota-stream-info", streamInfoText)
    }

    function refreshActiveStreamInfo() {
        if (!currentStreamUsesServer || !playbackStarted || mode !== "playing" || !mpvController.running)
            return
        usenetBackend.load_active_streams()
    }

    function browseCategory(row) {
        if (!row) return
        if (row.type === "tubeTv" || row.type === "localTvMenu") {
            navigateTo("TubeTvMenu.qml", {}, { currentIndex: categoryList.currentIndex })
            return
        }
        libraryRequest = null
        messageReturnMode = mode
        currentCategoryTitle = row.fullTitle || row.title || "CATEGORY"
        mode = "loading"
        restoreItem = 0
        if (row.type === "trending") {
            statusText = "LOADING " + currentCategoryTitle
            usenetBackend.load_trending(row.category || "", row.time || "", currentCategoryTitle)
        } else if (row.type === "discover") {
            statusText = "LOADING " + currentCategoryTitle
            usenetBackend.load_discover(row.id || "", currentCategoryTitle)
        } else if (row.type === "continue") {
            statusText = "LOADING CONTINUE WATCHING"
            loadLibrary({type: row.type})
        } else if (row.type === "local") {
            statusText = "LOADING " + currentCategoryTitle
            itemStack = []
            loadLibrary({type: row.type, id: row.id || ""})
        } else if (row.type === "localDiscover") {
            statusText = "LOADING " + currentCategoryTitle
            itemStack = []
            loadLibrary({type: row.type, id: row.id || ""})
        } else {
            statusText = "BROWSING " + currentCategoryTitle
            usenetBackend.load_items(row.id || "", currentCategoryTitle)
        }
    }

    function selectCategory(index) {
        if (index < 0 || index >= categoryRows.length) return
        var row = categoryRows[index] || ({})
        if (row.type === "tubeTv" || row.type === "localTvMenu") {
            if (mode === "subcategories") currentSubcategoryIndex = index
            else currentCategoryIndex = index
            browseCategory(row)
            return
        }
        if (row.type === "search") {
            if (mode === "subcategories") currentSubcategoryIndex = index
            else currentCategoryIndex = index
            showSearch()
            return
        }
        if (row.type === "continue") {
            if (mode === "subcategories") currentSubcategoryIndex = index
            else currentCategoryIndex = index
            browseCategory(row)
            return
        }
        var children = row.children || []
        if (children.length > 0) {
            if (mode === "subcategories") {
                categoryStack = categoryStack.concat([{
                    rows: subcategories,
                    title: currentGroupTitle,
                    index: index
                }])
                currentSubcategoryIndex = index
            } else {
                categoryStack = []
                currentCategoryIndex = index
            }
            currentGroupTitle = row.title || "CATEGORY"
            subcategories = children
            currentSubcategoryIndex = 0
            mode = "subcategories"
            setListIndex(categoryList, currentSubcategoryIndex)
            return
        }

        if (mode === "subcategories") currentSubcategoryIndex = index
        else currentCategoryIndex = index
        browseCategory(row)
    }

    function returnToCategoryMenu() {
        if (subcategories.length > 0) {
            mode = "subcategories"
            setListIndex(categoryList, currentSubcategoryIndex)
            return
        }
        mode = "categories"
        setListIndex(categoryList, currentCategoryIndex)
    }

    function returnFromMessage() {
        var targetMode = messageReturnMode
        messageReturnMode = ""
        if (targetMode === "search") {
            showSearch()
            return
        }
        if (targetMode === "items" && items.length > 0) {
            mode = "items"
            setListIndex(activeItemList(), currentItemIndex)
            return
        }
        if (targetMode === "subcategories" && subcategories.length > 0) {
            mode = "subcategories"
            setListIndex(categoryList, currentSubcategoryIndex)
            return
        }
        if (targetMode === "categories" &&
                (categories.length > 0 || shortcutRows.length > 0)) {
            mode = "categories"
            setListIndex(categoryList, currentCategoryIndex)
            return
        }
        if (items.length > 0) {
            mode = "items"
            setListIndex(activeItemList(), currentItemIndex)
            return
        }
        if (subcategories.length > 0) {
            mode = "subcategories"
            setListIndex(categoryList, currentSubcategoryIndex)
            return
        }
        if (categories.length > 0 || shortcutRows.length > 0) {
            mode = "categories"
            setListIndex(categoryList, currentCategoryIndex)
            return
        }
        goBack()
    }

    function resetCategoryDrilldown() {
        subcategories = []
        categoryStack = []
        itemStack = []
        currentSubcategoryIndex = 0
        currentGroupTitle = ""
        currentCategoryTitle = ""
    }

    function selectItem(index) {
        if (index < 0 || index >= items.length) return
        currentItemIndex = index
        var row = items[index] || ({})
        if (row.type === "discovery") {
            searchForTitle(row.searchQuery || row.title || "", row.mediaType || "")
            return
        }
        if (row.type === "localFolder") {
            if ((row.mediaType || "") === "show") {
                navigateTo("LocalShow.qml", {
                    item: row,
                    libraryName: currentCategoryTitle
                }, listState())
                return
            }
            if ((row.mediaType || "") === "season") {
                navigateTo("LocalSeason.qml", {
                    item: row,
                    showTitle: currentCategoryTitle,
                    libraryName: currentCategoryTitle
                }, listState())
                return
            }
            itemStack = itemStack.concat([{
                title: currentCategoryTitle,
                rows: items,
                request: libraryRequest,
                index: index
            }])
            currentCategoryTitle = row.title || "Local"
            messageReturnMode = "items"
            mode = "loading"
            statusText = "LOADING " + currentCategoryTitle
            loadLibrary({type:"local", id:row.categoryId || "", path:row.path || "", sourceIndex:row.sourceIndex || 0})
            return
        }
        if (row.type === "localFile") {
            openLocal(row)
            return
        }
        pendingPlaybackItem = row
        menuSoundSessionActive = true
        messageReturnMode = "items"
        nzbStreamResponseReady = false
        streams = []
        pendingRequestId = newRequestId()
        pendingTitle = row.title || "THE TUBE"
        mode = "loading"
        statusText = "TUNING " + pendingTitle
        if (isNzbMovieItem(row) &&
                TaterBumpers.enabledByDefault(
                    appCore.get_setting("", "tater_bumpers_nzb_movies")) &&
                usenetBackend.tater_bumper_enabled("nzb_movies", true))
            playNzbMovieBumper()
        usenetBackend.request_streams(pendingRequestId, row)
    }

    function isNzbMovieItem(item) {
        if (!item || (item.type || "") === "localFile")
            return false
        var mediaType = String(item.mediaType || "").toLowerCase()
        if (mediaType === "movie")
            return true
        if (mediaType === "series" || mediaType === "episode" ||
                mediaType === "tv" || mediaType === "audio")
            return false
        var categoryText = String(item.category || "") + " " + currentCategoryTitle
        return categoryText.toLowerCase().indexOf("movie") >= 0
    }

    function playNzbMovieBumper() {
        var bumper = TaterBumpers.next(appCore, "nzb-movie")
        if (!bumper || !bumper.url)
            return
        nzbMovieBumperActive = true
        playbackStarted = true
        currentStreamUsesServer = false
        currentPlaybackItem = ({})
        currentPlaybackBaseOffsetMs = 0
        mode = "playing"
        statusText = "TATER TUBE"
        streamInfoText = "NZB BUFFERING | TATER BUMPER"
        mpvController.setViewingContext({ suppress_viewing_event: true })
        mpvController.loadAndPlay(bumper.url, 0.0, 0, -1, [], false, -1, 0.0,
                                  "", false, "tube", false, "TATER TUBE")
    }

    function beginPreparedNzbPlayback() {
        if (!nzbStreamResponseReady)
            return
        if (streams.length === 1) {
            playStream(streams[0], streams[0].title || pendingTitle,
                       pendingPlaybackItem)
            return
        }
        playbackStarted = false
        currentStreamUsesServer = false
        mode = "streams"
        setListIndex(streamList, 0)
    }

    function finishNzbMovieBumper() {
        nzbMovieBumperActive = false
        playbackStarted = false
        if (nzbStreamResponseReady) {
            beginPreparedNzbPlayback()
            return
        }
        mode = "loading"
        statusText = "BUFFERING " + (pendingTitle || "MOVIE")
    }

    function playStream(stream, title, item) {
        if (!stream || !stream.url) {
            menuSoundSessionActive = false
            mode = "message"
            statusText = "STREAM URL MISSING"
            return
        }
        var playbackItem = item || pendingPlaybackItem || ({})
        nzbMovieBumperActive = false
        nzbStreamResponseReady = false
        playbackStarted = true
        currentPlaybackCompleted = false
        currentPlaybackItem = playbackItem
        pendingPlaybackItem = ({})
        currentPlaybackBaseOffsetMs = 0
        mode = "playing"
        statusText = "PLAYING " + (title || stream.title || "THE TUBE")
        var rawUrl = stream.url
        var startOffsetMs = itemViewOffsetMs(playbackItem)
        var startOffset = startOffsetMs / 1000.0
        if (startOffset > 0 && usenetBackend.uses_server_seek()) {
            rawUrl = urlWithStartOffset(rawUrl, startOffset)
            currentPlaybackBaseOffsetMs = startOffsetMs
            startOffset = 0.0
        }
        var playbackUrl = usenetBackend.playback_url(rawUrl, Math.round(root.sw), Math.round(root.sh))
        currentStreamUsesServer = true
        updateStreamOverlayInfo(plannedStreamInfo(playbackUrl))
        mpvController.setViewingContext({
            module_id: moduleId,
            source: (playbackItem.type === "localFile") ? "local_media" : "stream",
            media_id: (playbackItem.playStateId || playbackItem.ratingKey ||
                       playbackItem.key || playbackItem.guid)
                      || (title || stream.title || "THE TUBE"),
            media_type: playbackItem.mediaType || "video",
            title: playbackItem.title || title || stream.title || "THE TUBE",
            series_title: playbackItem.seriesTitle || "",
            season: playbackItem.season || 0,
            episode: playbackItem.episode || 0
        })
        mpvController.loadAndPlay(playbackUrl, startOffset, 0, -1, [], false, -1, 0.0,
                                  "", false, "tube", false, title || stream.title || "THE TUBE")
    }

    function stopPlayback() {
        menuSoundSessionActive = false
        pendingRequestId = ""
        pendingPlaybackItem = ({})
        nzbMovieBumperActive = false
        nzbStreamResponseReady = false
        saveCurrentPlayState(false)
        playbackStarted = false
        currentStreamUsesServer = false
        currentPlaybackItem = ({})
        currentPlaybackBaseOffsetMs = 0
        mpvController.stop()
        mode = items.length > 0 ? "items" : (subcategories.length > 0 ? "subcategories" : "categories")
    }

    function returnFromItems() {
        if (itemStack.length > 0) {
            var previous = itemStack[itemStack.length - 1]
            itemStack = itemStack.slice(0, itemStack.length - 1)
            currentCategoryTitle = previous.title || currentCategoryTitle
            libraryRequest = previous.request
            items = previous.rows || []
            mode = "items"
            setListIndex(activeItemList(), previous.index || 0)
            return
        }
        returnToCategoryMenu()
    }

    function rowsWithLocalContinueWatching(rows) {
        var next = []
        for (var i = 0; i < (rows || []).length; i++) {
            var row = Object.assign({}, rows[i] || ({}))
            if (row.type === "localRoot") {
                var children = (row.children || []).slice()
                var hasContinue = false
                for (var c = 0; c < children.length; c++) {
                    if ((children[c] || ({})).type === "continue") {
                        hasContinue = true
                        break
                    }
                }
                if (!hasContinue) {
                    children.unshift({
                        type: "continue",
                        title: "CONTINUE WATCHING",
                        detail: "LOCAL",
                        fullTitle: "Local / Continue Watching"
                    })
                }
                row.children = children
                row.count = children.length
            }
            next.push(row)
        }
        return next
    }

    Keys.onPressed: function(event) {
        if (mode === "search") {
            if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
                returnToCategoryMenu()
                event.accepted = true
            }
            return
        }

        if (mode === "categories" || mode === "subcategories") {
            if (event.key === Qt.Key_Up) {
                setListIndex(categoryList, categoryList.currentIndex - 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Down) {
                setListIndex(categoryList, categoryList.currentIndex + 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Left || event.key === Qt.Key_PageUp) {
                pageList(categoryList, -1)
                event.accepted = true
            } else if (event.key === Qt.Key_Right || event.key === Qt.Key_PageDown) {
                pageList(categoryList, 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                selectCategory(categoryList.currentIndex)
                event.accepted = true
            } else if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
                if (mode === "subcategories") {
                    if (categoryStack.length > 0) {
                        var previous = categoryStack[categoryStack.length - 1]
                        categoryStack = categoryStack.slice(0, categoryStack.length - 1)
                        subcategories = previous.rows || []
                        currentGroupTitle = previous.title || "CATEGORY"
                        currentSubcategoryIndex = previous.index || 0
                        setListIndex(categoryList, currentSubcategoryIndex)
                    } else {
                        mode = "categories"
                        setListIndex(categoryList, currentCategoryIndex)
                    }
                } else {
                    goBack()
                }
                event.accepted = true
            }
            return
        }

        if (mode === "items") {
            var activeList = activeItemList()
            if (movieDetails) {
                event.accepted = true
                if (root.isBackKey(event.key)) movieDetails = false
                else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                    openLocal(preview.entry)
                else if (event.key === Qt.Key_X && resumable)
                    openLocal(Object.assign({},preview.entry,{viewOffset:0,viewOffsetSeconds:0}))
            } else if (event.key === Qt.Key_X && (localMovie || resumeEpisode)) {
                event.accepted = true
                openLocal(resumeEpisode || preview.entry)
            } else if (useMovieShelf && (event.key === Qt.Key_Left || event.key === Qt.Key_Right)) {
                setListIndex(activeList, activeList.currentIndex + (event.key === Qt.Key_Left ? -1 : 1))
                event.accepted = true
            } else if (event.key === Qt.Key_Up) {
                setListIndex(activeList, activeList.currentIndex - 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Down) {
                setListIndex(activeList, activeList.currentIndex + 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Left || event.key === Qt.Key_PageUp) {
                pageList(activeList, -1)
                event.accepted = true
            } else if (event.key === Qt.Key_Right || event.key === Qt.Key_PageDown) {
                pageList(activeList, 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                if (localMovie) movieDetails = true
                else selectItem(activeList.currentIndex)
                event.accepted = true
            } else if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
                returnFromItems()
                event.accepted = true
            }
            return
        }

        if (mode === "streams") {
            if (event.key === Qt.Key_Up) {
                setListIndex(streamList, streamList.currentIndex - 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Down) {
                setListIndex(streamList, streamList.currentIndex + 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                currentStreamIndex = streamList.currentIndex
                playStream(streams[currentStreamIndex],
                           streams[currentStreamIndex].title || pendingTitle,
                           pendingPlaybackItem)
                event.accepted = true
            } else if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
                menuSoundSessionActive = false
                pendingPlaybackItem = ({})
                nzbStreamResponseReady = false
                mode = "items"
                setListIndex(activeItemList(), currentItemIndex)
                event.accepted = true
            }
            return
        }

        if (mode === "playing") {
            if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
                stopPlayback()
                event.accepted = true
            } else if (event.key === Qt.Key_Menu) {
                mpvController.sendKey("MENU")
                event.accepted = true
            } else if (event.key === Qt.Key_Space) {
                mpvController.sendKey("SPACE")
                event.accepted = true
            } else if (event.key === Qt.Key_Left) {
                mpvController.sendKey("LEFT")
                event.accepted = true
            } else if (event.key === Qt.Key_Right) {
                mpvController.sendKey("RIGHT")
                event.accepted = true
            } else if (event.key === Qt.Key_Up) {
                mpvController.sendKey("UP")
                event.accepted = true
            } else if (event.key === Qt.Key_Down) {
                mpvController.sendKey("DOWN")
                event.accepted = true
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                mpvController.sendKey("ENTER")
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

    Component.onCompleted: {
        usenetBackend.load_tater_bumper_settings()
        const previous = navParams.navListState
        if (previous && previous.items && usenetBackend.get_setup_status().configured) {
            showShortcut = false
            categories = previous.categories
            subcategories = previous.subcategories
            categoryStack = previous.categoryStack
            currentGroupTitle = previous.currentGroupTitle
            currentCategoryIndex = previous.currentCategoryIndex
            currentSubcategoryIndex = previous.currentSubcategoryIndex
            itemStack = previous.itemStack
            currentCategoryTitle = previous.currentCategoryTitle
            if (previous.libraryRequest) {
                // Refresh playback positions and expiring media links on Back.
                restoreItem = previous.currentItemIndex
                messageReturnMode = subcategories.length ? "subcategories" : "categories"
                loadLibrary(previous.libraryRequest)
            } else {
                items = previous.items
                mode = "items"
                currentItemIndex = previous.currentItemIndex
                setListIndex(activeItemList(), previous.currentItemIndex)
            }
        } else refresh()
    }

    Component.onDestruction: {
        if (menuSoundPlayer)
            menuSoundPlayer.setContextActive("qml:usenet-stream", false)
        if (playbackStarted) {
            saveCurrentPlayState(false)
            mpvController.stop()
        }
    }

    Timer {
        id: searchFocusTimer
        interval: 1
        repeat: false
        onTriggered: {
            if (mode === "search") searchField.forceActiveFocus()
        }
    }

    Timer {
        id: streamInfoPollTimer
        interval: 3000
        repeat: true
        running: usenetRoot.currentStreamUsesServer && usenetRoot.playbackStarted
                 && usenetRoot.mode === "playing"
        onTriggered: usenetRoot.refreshActiveStreamInfo()
    }

    Timer {
        id: playStateTimer
        interval: 15000
        repeat: true
        running: usenetRoot.playbackStarted && usenetRoot.hasPlaybackStateItem()
                 && usenetRoot.mode === "playing"
        onTriggered: usenetRoot.saveCurrentPlayState(false)
    }

    Connections {
        target: usenetBackend

        function onCategoriesLoaded(rows) {
            categories = rowsWithLocalContinueWatching(rows || [])
            shortcutRows = []
            resetCategoryDrilldown()
            if (categories.length === 0 && shortcutRows.length === 0) {
                mode = "message"
                statusText = "NO CATEGORIES FOUND"
                return
            }
            mode = "categories"
            setListIndex(categoryList, currentCategoryIndex)
            if (showShortcut) {
                showShortcut = false
                const path = tvPath(categoryRows)
                for (const index of path) selectCategory(index)
            }
        }

        function onItemsLoaded(categoryTitle, rows) {
            currentCategoryTitle = categoryTitle || currentCategoryTitle
            var loadedRows = rows || []
            if (pendingSearchMediaType !== "") {
                var annotatedRows = []
                for (var i = 0; i < loadedRows.length; i++) {
                    var annotated = Object.assign({}, loadedRows[i] || ({}))
                    if (!annotated.mediaType || annotated.mediaType === "nzb")
                        annotated.mediaType = pendingSearchMediaType
                    annotatedRows.push(annotated)
                }
                loadedRows = annotatedRows
                pendingSearchMediaType = ""
            }
            items = loadedRows
            if (items.length === 0) {
                mode = "message"
                statusText = "NO ITEMS IN " + currentCategoryTitle
                return
            }
            mode = "items"
            currentItemIndex = Math.min(restoreItem, items.length-1)
            setListIndex(activeItemList(), currentItemIndex)
            restoreItem = 0
        }

        function onStreamsReady(requestId, title, rows) {
            if (requestId !== pendingRequestId)
                return
            streams = rows || []
            nzbStreamResponseReady = true
            if (title)
                pendingTitle = title
            if (nzbMovieBumperActive)
                return
            beginPreparedNzbPlayback()
        }

        function onActiveStreamsLoaded(streams) {
            if (!usenetRoot.currentStreamUsesServer || usenetRoot.mode !== "playing")
                return
            var rows = streams || []
            if (rows.length === 0)
                return
            usenetRoot.updateStreamOverlayInfo(usenetRoot.streamInfoFromActiveStream(rows[0]))
        }

        function onErrorOccurred(message) {
            menuSoundSessionActive = false
            pendingRequestId = ""
            pendingPlaybackItem = ({})
            pendingSearchMediaType = ""
            nzbStreamResponseReady = false
            if (nzbMovieBumperActive) {
                nzbMovieBumperActive = false
                playbackStarted = false
                if (mpvController.running)
                    mpvController.stop()
            }
            mode = "message"
            statusText = message || "THE TUBE FAILED"
        }
    }

    Connections {
        target: appCore
        function onModuleSettingChanged(mid, key, value) {
            if (mid !== usenetRoot.moduleId)
                return
            if (key !== "tater_server_url" && key !== "tater_server_token")
                return
            if (mode === "message")
                refresh()
        }
    }

    Connections {
        target: mpvController

        function onPlaybackFinished(finalPositionMs, finalDurationMs) {
            if (nzbMovieBumperActive) {
                finishNzbMovieBumper()
                return
            }
            if (mode === "playing") {
                menuSoundSessionActive = false
                saveCurrentPlayState(false)
                playbackStarted = false
                currentStreamUsesServer = false
                currentPlaybackItem = ({})
                currentPlaybackBaseOffsetMs = 0
                mode = items.length > 0 ? "items" : (subcategories.length > 0 ? "subcategories" : "categories")
            }
        }

        function onPlaybackFinishedNaturally(finalPositionMs, finalDurationMs) {
            if (nzbMovieBumperActive) {
                finishNzbMovieBumper()
                return
            }
            if (mode === "playing") {
                menuSoundSessionActive = false
                saveCurrentPlayState(true)
                playbackStarted = false
                currentStreamUsesServer = false
                currentPlaybackItem = ({})
                currentPlaybackBaseOffsetMs = 0
                mode = items.length > 0 ? "items" : (subcategories.length > 0 ? "subcategories" : "categories")
                if (mpvController.running)
                    mpvController.stop()
            }
        }

        function onPlaybackFailed() {
            if (nzbMovieBumperActive) {
                finishNzbMovieBumper()
                return
            }
            if (mode === "playing") {
                menuSoundSessionActive = false
                saveCurrentPlayState(false)
                playbackStarted = false
                currentStreamUsesServer = false
                currentPlaybackItem = ({})
                currentPlaybackBaseOffsetMs = 0
                messageReturnMode = "items"
                mode = "message"
                statusText = "THE TUBE PLAYBACK FAILED"
                if (mpvController.running)
                    mpvController.stop()
            }
        }

        function onScriptMessageReceived(message, arg) {
            if (mode !== "playing")
                return
            if (message === "240mp-ota-file-loaded") {
                updateStreamOverlayInfo(streamInfoText)
                refreshActiveStreamInfo()
            }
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
        visible: mode !== "playing" && !chrome.visible
        iconSource: moduleIcon
        iconHeight: root.sh * 0.075
        title: moduleName
        subtitle: mode === "items" ? currentCategoryTitle : (mode === "subcategories" ? currentGroupTitle : "SERVER")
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

    Column {
        id: searchForm
        visible: mode === "search"
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.topMargin: root.contentTop
        anchors.leftMargin: root.contentLeft
        width: root.contentWidth
        spacing: root.sh * 0.025

        Text {
            text: statusText
            color: root.secondaryColor
            font.family: root.globalFont
            font.capitalization: Font.AllUppercase
            font.pixelSize: root.uiFont(0.031)
            width: searchForm.width
            elide: Text.ElideRight
        }

        Rectangle {
            width: searchForm.width
            height: root.sh * 0.076
            color: root.accentColor

            Text {
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.leftMargin: root.sw * 0.009375
                text: "SEARCH"
                color: root.surfaceColor
                font.family: root.globalFont
                font.capitalization: Font.AllUppercase
                font.pixelSize: root.uiFont(0.026)
            }

            TextInput {
                id: searchField
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.leftMargin: root.sw * 0.009375
                anchors.rightMargin: root.sw * 0.009375
                height: root.sh * 0.047
                color: root.surfaceColor
                selectedTextColor: root.surfaceColor
                selectionColor: root.tertiaryColor
                font.family: root.globalFont
                font.pixelSize: root.uiFont(0.04)
                clip: true

                function openInputKeyboard() {
                    root.openTaterKeyboard(
                                searchField, "SEARCH", false,
                                function() { runSearch() },
                                function() { searchField.forceActiveFocus() })
                }

                Keys.onReturnPressed: searchField.openInputKeyboard()
                Keys.onEnterPressed: searchField.openInputKeyboard()
                Keys.onPressed: function(event) {
                    if (event.key === Qt.Key_Escape || event.key === Qt.Key_Back) {
                        mode = "categories"
                        setListIndex(categoryList, currentCategoryIndex)
                        event.accepted = true
                    }
                }

                TapHandler {
                    onTapped: searchField.openInputKeyboard()
                }
            }
        }
    }

    RetroFrame {
        id: chrome
        focus: visible
        visible: ["categories","subcategories","items","streams"].includes(mode)
        title: browsingSeries ? "TV Shows" : moduleName
        subtitle: mode === "streams" ? pendingTitle : mode === "items" ? (browsingSeries || useMovieShelf ? "" : currentCategoryTitle)
                  : mode === "subcategories" ? currentGroupTitle : ""
        action: localMovie && !movieDetails ? "Details" : mode === "streams" ? "Play"
                : mode === "items" && preview.entry.type === "localFile" ? (resumable ? "Resume" : "Play") : "Open"
        xAction: resumeEpisode ? "Resume" : !localMovie ? "" : movieDetails ? (resumable ? "Restart" : "")
                 : resumable ? "Resume" : "Play"
    }
    SectionPanel {
        id: preview
        frame: chrome
        active: itemList.visible && !movieDetails
        fraction: .43
        readonly property var entry: items[currentItemIndex] || ({})
        heading: entry.mediaType || moduleName
        title: entry.title || ""
        summary: entry.overview || entry.description || itemDetail(entry)
        picture: entry.pixelPoster || entry.poster || entry.episodeStill || entry.seriesPoster || ""
        delayed: true
        progress: itemDurationMs(entry) ? itemViewOffsetMs(entry)/itemDurationMs(entry) : -1
    }
    ListView {
        id: categoryList
        objectName: "tubeCategories"
        visible: mode === "categories" || mode === "subcategories"
        model: categoryRows
        x: chrome.inset; y: chrome.bodyTop
        width: chrome.span; height: chrome.space
        clip: true
        onCurrentIndexChanged: {
            if (mode === "subcategories") currentSubcategoryIndex = currentIndex
            else if (mode === "categories") currentCategoryIndex = currentIndex
        }
        delegate: RetroRow {
            required property var modelData
            required property int index
            unit: chrome.unit; height: chrome.row
            label: modelData.title || "Category"
            symbol: modelData.type === "continue" ? "play" : modelData.type === "localRoot" ? "local"
                    : modelData.children ? "list" : "tube"
            band: index%2 === 0
            detail: modelData.count ? modelData.count + (modelData.count === 1 ? " category" : " categories") : modelData.detail || ""
            selected: categoryList.currentIndex === index
            arrow: true
        }
    }
    SeriesArchive {
        id: archive
        visible: browsingSeries
        frame: chrome; rows: usenetRoot.items
    }
    MovieShelf {
        id: shelf
        visible: useMovieShelf
        opacity: movieDetails ? 0 : 1
        frame: chrome; rows: usenetRoot.items
        heading: currentCategoryTitle || "Movies"
        title: preview.entry.title || ""
        metadata: [preview.entry.year, preview.entry.durationDisplay, preview.entry.genre,
                   preview.entry.sizeText || preview.entry.date, itemViewOffsetMs(preview.entry) > 0 ? "Resume" : ""]
                    .filter(Boolean).join(" • ")
        progress: preview.progress
    }
    MovieDetails {
        visible: localMovie && movieDetails
        frame: chrome; entry: preview.entry
        metadata: shelf.metadata; progress: preview.progress
    }
    Connections {
        target: usenetRoot.activeItemList()
        function onCurrentIndexChanged() {
            const index = usenetRoot.activeItemList().currentIndex
            if (mode === "items" && index >= 0) currentItemIndex = index
        }
    }
    ListView {
        id: itemList
        objectName: "tubeItems"
        visible: mode === "items" && !browsingSeries && !useMovieShelf
        opacity: movieDetails ? 0 : 1
        model: visible ? items : []
        x: chrome.inset; y: chrome.bodyTop
        width: preview.listWidth; height: chrome.space
        clip: true
        delegate: RetroRow {
            required property var modelData
            required property int index
            unit: chrome.unit; height: chrome.row
            label: modelData.title || "Item"
            detail: usenetRoot.itemDetail(modelData) || modelData.durationDisplay || ""
            progress: itemDurationMs(modelData) && itemViewOffsetMs(modelData) ? itemViewOffsetMs(modelData)/itemDurationMs(modelData) : -1
            selected: itemList.currentIndex === index
            band: index%2 === 0
        }
    }
    ListView {
        id: streamList
        visible: mode === "streams"
        model: streams
        x: chrome.inset; y: chrome.bodyTop; width: chrome.span; height: chrome.space
        clip: true
        onCurrentIndexChanged: currentStreamIndex = currentIndex
        delegate: RetroRow {
            required property var modelData
            required property int index
            unit: chrome.unit; height: chrome.row
            label: modelData.title || modelData.name || "Stream"
            symbol: "play"; selected: streamList.currentIndex === index
            band: index%2 === 0
        }
    }
}

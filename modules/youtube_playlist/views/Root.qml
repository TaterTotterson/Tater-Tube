import QtQuick
import Components
import "../../shared/TaterBumpers.js" as TaterBumpers

FocusScope {
    id: mixRoot

    signal goBack()

    property var navParams: ({})
    property string moduleId: "com.240mp.youtube_playlist"
    property var _moduleInfo: appCore.get_module_info(moduleId)
    property string moduleName: _moduleInfo.name || "PUBLIC ACCESS"
    property string moduleIcon: _moduleInfo.icon || ""

    property string mode: "loading"
    readonly property bool menuSoundSessionActive: mode === "playing" || mode === "resolving" || mode === "tv"
    property string statusText: "LOADING PLAYLISTS..."
    property string playlistTitle: "YOUTUBE PLAYLIST"
    property string playlistInput: ""
    property var playlists: []
    property var commercialCategoryRows: []
    property var playlistRows: []
    property var tvMenuRows: []
    property bool openTvAfterSync: false
    property int libraryIndex: 0
    property var currentPlaylist: ({})
    property var videos: []
    property var videoRows: []
    property var playbackVideos: []
    property int currentPlaylistIndex: 0
    property int currentVideoIndex: 0
    property int playbackVideoIndex: 0
    property bool playingTaterBumper: false
    property int pendingBumperVideoIndex: -1
    property bool loadingPlaylist: false
    property bool stoppingPlayback: false
    property int videoResolveSerial: 0
    property string pendingVideoResolveId: ""
    property var pendingVideoItem: ({})
    property int openingSeconds: 0
    property int tvResolveFailures: 0
    property string tvStreamError: ""
    property bool tvModeActive: false
    property bool tvLoading: false
    property bool tvTuningStaticVisible: false
    property bool tvTransitionBlankVisible: false
    property bool tvChannelTunePending: false
    property bool tvStoppingForTune: false
    property bool tvStreamStarted: false
    property bool backgroundStaticVisible: (root.staticBackgroundEnabled && mode !== "playing" && mode !== "tv")
                                           || (mode === "tv" && tvTuningStaticVisible && !tvTransitionBlankVisible)
    property int tvCurrentChannelIndex: 0
    property int tvCurrentScheduleIndex: -1
    property int tvPreviousChannelIndex: -1
    property int tvResolveSerial: 0
    property string tvPendingResolveId: ""
    property int tvTuneDelayMs: 1200
    property double tvStartedAtMs: 0
    property var tvChannels: []
    property var tvCommercialPool: []
    property var tvCommercialDeck: []
    property var tvPendingPlayback: ({})

    focus: true

    onMenuSoundSessionActiveChanged: {
        if (menuSoundPlayer)
            menuSoundPlayer.setContextActive("qml:youtube-playback", menuSoundSessionActive)
    }

    function settingValue(key, fallback) {
        var value = appCore.get_setting(moduleId, key)
        if (value === undefined || value === null || value === "") return fallback
        return value
    }

    function autoplayNext() {
        var value = settingValue("autoplay_next", true)
        return value === true || value === "ON" || value === "true"
    }

    function tvCommercialsEnabled() {
        var value = settingValue("tv_mode_commercials", true)
        return value === true || value === "ON" || value === "true" || value === "1"
    }

    function tvAutoChannelsEnabled() {
        var value = settingValue("public_access_auto_channels", true)
        return value === true || value === "ON" || value === "true" || value === "1"
    }

    function playbackQuality() {
        return settingValue("playback_quality", "360p")
    }

    function mapSetting(key) {
        var value = appCore.get_setting(moduleId, key)
        return value && typeof value === "object" && !Array.isArray(value) ? value : ({})
    }

    function commercialCategoryEnabled(id) {
        var selected = mapSetting("public_access_commercial_categories")
        if (selected[id] === undefined || selected[id] === null)
            return true
        return selected[id] === true || selected[id] === "ON" || selected[id] === "true" || selected[id] === "1"
    }

    function buildCommercialCategoryRows() {
        var categories = youtubePlaylistBackend.get_commercial_categories()
        var rows = []
        for (var i = 0; i < categories.length; i++) {
            var category = Object.assign({}, categories[i] || ({}))
            category.rowType = "category"
            category.enabled = commercialCategoryEnabled(category.id || "")
            category.title = category.label || category.id || "COMMERCIALS"
            category.detail = category.enabled ? "ON" : "OFF"
            rows.push(category)
        }
        if (rows.length === 0)
            rows.push({ rowType: "empty", title: "NO COMMERCIALS UPLOADED" })
        commercialCategoryRows = rows
    }

    function buildPlaylistRows() {
        var rows = []
        rows.push({ rowType: "tvmode", title: "TV MODE" })
        for (var i = 0; i < playlists.length; i++) {
            var item = Object.assign({}, playlists[i])
            item.rowType = "playlist"
            rows.push(item)
        }
        if (playlists.length > 0)
            rows.push({ rowType: "refresh", title: "REFRESH PLAYLISTS" })
        playlistRows = rows
    }

    function buildTvMenuRows() {
        tvMenuRows = [
            { rowType: "start", title: "START TV MODE" },
            { rowType: "auto_channels", title: "AUTO CHANNELS", detail: tvAutoChannelsEnabled() ? "ON" : "OFF" },
            { rowType: "commercials", title: "COMMERCIALS", detail: tvCommercialsEnabled() ? "ON" : "OFF" },
            { rowType: "commercial_categories", title: "COMMERCIAL CATEGORIES" }
        ]
    }

    function buildVideoRows() {
        var rows = []
        if (videos.length > 0)
            rows.push({ rowType: "shuffle", title: "SHUFFLE PLAYLIST" })
        for (var i = 0; i < videos.length; i++) {
            var item = Object.assign({}, videos[i])
            item.rowType = "video"
            item.videoIndex = i
            if (item.index === undefined || item.index === null)
                item.index = i
            rows.push(item)
        }
        videoRows = rows
    }

    function loadPlaylistLibrary(preferredIndex) {
        cancelPlaylistPlaybackResolve()
        youtubePlaylistBackend.cancel_playlist_load()
        tvTuneTimer.stop()
        cancelTvResolve()
        tvModeActive = false
        tvLoading = false
        tvTuningStaticVisible = false
        tvTransitionBlankVisible = false
        tvStoppingForTune = false
        tvCurrentScheduleIndex = -1
        libraryIndex = preferredIndex === undefined ? currentPlaylistIndex : preferredIndex
        loadingPlaylist = false
        playlists = []
        playlistRows = []
        mode = "loading"
        statusText = "LOADING PLAYLISTS FROM SERVER..."
        youtubePlaylistBackend.load_library()
    }

    function showTvMenu() {
        youtubePlaylistBackend.cancel_playlist_load()
        loadingPlaylist = false
        tvTuneTimer.stop()
        cancelTvResolve()
        tvModeActive = false
        tvLoading = false
        tvTuningStaticVisible = false
        tvTransitionBlankVisible = false
        tvStoppingForTune = false
        tvCurrentScheduleIndex = -1
        buildTvMenuRows()
        mode = "tvmenu"
        tvMenuList.currentIndex = Math.max(0, Math.min(tvMenuList.currentIndex, tvMenuRows.length - 1))
    }

    function showCommercialCategories() {
        buildCommercialCategoryRows()
        mode = "commercialcategories"
        commercialCategoryList.currentIndex = Math.max(0, Math.min(commercialCategoryList.currentIndex,
                                                                   commercialCategoryRows.length - 1))
    }

    function selectPlaylist(index) {
        if (index < 0 || index >= playlistRows.length) return
        var row = playlistRows[index] || ({})
        if (row.rowType === "tvmode") {
            showTvMenu()
            return
        }
        if (row.rowType === "refresh") {
            refreshAllPlaylists()
            return
        }

        currentPlaylistIndex = index
        currentPlaylist = row
        playlistInput = row.input || row.url || ""
        playlistTitle = row.rowType === "commercial"
                        ? (row.title || "COMMERCIALS")
                        : (row.title || "YOUTUBE PLAYLIST")
        loadPlaylist(playlistInput)
    }

    function toggleTvCommercials() {
        appCore.save_setting(moduleId, "tv_mode_commercials",
                             tvCommercialsEnabled() ? "OFF" : "ON")
        buildTvMenuRows()
    }

    function toggleTvAutoChannels() {
        appCore.save_setting(moduleId, "public_access_auto_channels",
                             tvAutoChannelsEnabled() ? "OFF" : "ON")
        buildTvMenuRows()
    }

    function selectTvMenu(index) {
        if (index < 0 || index >= tvMenuRows.length) return
        var row = tvMenuRows[index] || ({})
        if (row.rowType === "start") {
            startTvMode()
        } else if (row.rowType === "auto_channels") {
            toggleTvAutoChannels()
        } else if (row.rowType === "commercials") {
            toggleTvCommercials()
        } else if (row.rowType === "commercial_categories") {
            showCommercialCategories()
        }
    }

    function toggleCommercialCategory(index) {
        if (index < 0 || index >= commercialCategoryRows.length)
            return
        var row = commercialCategoryRows[index] || ({})
        if (row.rowType !== "category" || !row.id)
            return
        appCore.save_setting(moduleId, "public_access_commercial_categories." + row.id,
                             !commercialCategoryEnabled(row.id))
        buildCommercialCategoryRows()
        commercialCategoryList.currentIndex = Math.max(0, Math.min(index, commercialCategoryRows.length - 1))
    }

    function pageCommercialCategories(direction) {
        if (commercialCategoryRows.length === 0) return
        var rowHeight = chrome.row
        var rows = Math.max(1, Math.floor(commercialCategoryList.height / rowHeight) - 1)
        var next = Math.max(0, Math.min(commercialCategoryList.count - 1,
                                        commercialCategoryList.currentIndex + direction * rows))
        commercialCategoryList.currentIndex = next
        commercialCategoryList.positionViewAtIndex(next, ListView.Contain)
    }

    function localCommercialPool() {
        if (!tvCommercialsEnabled())
            return []
        return youtubePlaylistBackend.get_commercial_videos_for_setting("public_access_commercial_categories")
    }

    function loadPlaylist(input) {
        if (loadingPlaylist) return
        loadingPlaylist = true
        mode = "loading"
        statusText = "READING " + (playlistTitle || "PLAYLIST")
        youtubePlaylistBackend.load_playlist(input)
    }

    function refreshAllPlaylists() {
        loadPlaylistLibrary(currentPlaylistIndex)
    }

    function refreshCurrentPlaylist() {
        if (!currentPlaylist || (!currentPlaylist.input && !currentPlaylist.url)) return
        loadingPlaylist = true
        mode = "loading"
        statusText = "REFRESHING " + (playlistTitle || "PLAYLIST")
        youtubePlaylistBackend.refresh_playlist(currentPlaylist.input || currentPlaylist.url)
    }

    function padChannelNumber(value) {
        var text = String(value)
        return text.length < 2 ? "0" + text : text
    }

    function shuffleList(items) {
        var shuffled = (items || []).slice()
        for (var i = shuffled.length - 1; i > 0; i--) {
            var j = Math.floor(Math.random() * (i + 1))
            var tmp = shuffled[i]
            shuffled[i] = shuffled[j]
            shuffled[j] = tmp
        }
        return shuffled
    }

    function durationSeconds(item, fallback) {
        var raw = item ? item.duration : 0
        var value = typeof raw === "number" ? raw : parseFloat(raw)
        if (isNaN(value) || value <= 0)
            value = fallback
        return Math.max(5, value)
    }

    function isTvInterstitialItem(item) {
        var kind = String((item && item.kind) || "").toLowerCase()
        return kind === "commercial" || kind === "bumper" || kind === "tater_bumper"
    }

    function tvChannelLabel(channel) {
        if (!channel) return "CH --"
        return "CH " + (channel.number || "--")
    }

    function appendTvScheduleItem(schedule, source, kind, startAt) {
        if (!source || !source.url)
            return startAt

        var fallback = kind === "commercial" ? 30 : 300
        var duration = durationSeconds(source, fallback)
        var item = Object.assign({}, source)
        item.kind = kind
        item.duration = duration
        item.start = startAt
        item.end = startAt + duration
        schedule.push(item)
        return item.end
    }

    function randomCommercial() {
        if (tvCommercialPool.length === 0)
            return null
        var deck = tvCommercialDeck || []
        if (deck.length === 0)
            deck = shuffleList(tvCommercialPool)
        var commercial = deck.shift()
        tvCommercialDeck = deck
        return commercial
    }

    function buildTvSchedule(videos) {
        var schedule = []
        var total = 0
        var shuffled = shuffleList(videos || [])
        var includeCommercials = tvCommercialsEnabled() && tvCommercialPool.length > 0

        for (var i = 0; i < shuffled.length; i++) {
            total = appendTvScheduleItem(schedule, shuffled[i], "program", total)
            if (includeCommercials) {
                var targetCount = 2 + Math.floor(Math.random() * 3)
                var added = 0
                var attempts = 0
                var maxAttempts = Math.max(targetCount * 3, tvCommercialPool.length * 2)
                while (added < targetCount && attempts < maxAttempts) {
                    attempts++
                    var commercial = randomCommercial()
                    if (commercial) {
                        var before = total
                        total = appendTvScheduleItem(schedule, commercial, "commercial", total)
                        if (total > before)
                            added++
                    }
                }
            }
        }
        return { schedule: schedule, totalDuration: total }
    }

    function findTvScheduleItem(channel) {
        if (!channel || !channel.schedule || channel.schedule.length === 0 || channel.totalDuration <= 0)
            return null

        var elapsed = Math.max(0, (Date.now() - tvStartedAtMs) / 1000.0)
        var position = elapsed % channel.totalDuration
        for (var i = 0; i < channel.schedule.length; i++) {
            var item = channel.schedule[i]
            if (position >= item.start && position < item.end)
                return { item: item, index: i, offset: Math.max(0, position - item.start) }
        }

        return { item: channel.schedule[0], index: 0, offset: 0 }
    }

    function showTvStaticForChannel(channel) {
        tvChannelTunePending = true
        tvTransitionBlankVisible = mpvController.running
        tvTuningStaticVisible = !mpvController.running
        tvStreamStarted = false
        cancelTvResolve()
        statusText = tvChannelLabel(channel)
        if (mpvController.running) {
            tvStoppingForTune = false
            mpvController.sendScriptMessage("240mp-ota-tune-transition", statusText)
        }
    }

    function cancelTvResolve() {
        tvPendingResolveId = ""
        tvPendingPlayback = ({})
        if (youtubePlaylistBackend.cancel_video_stream_resolve)
            youtubePlaylistBackend.cancel_video_stream_resolve()
    }

    function launchTvPlayback(url, offset, label, headers, item) {
        tvStreamStarted = true
        tvStoppingForTune = false
        var oscMode = tvChannelTunePending ? "ota-tune" : "ota-quiet"
        var channel = tvChannels[tvCurrentChannelIndex] || ({})
        mpvController.setViewingContext(
            isTvInterstitialItem(item)
                ? ({ suppress_viewing_event: true })
                : ({
                    source: "public_access",
                    media_id: item.id || item.videoId || "",
                    media_type: "video",
                    title: item.title || label || "PUBLIC ACCESS",
                    series_title: channel.title || "",
                    module_id: moduleId,
                    channel_number: channel.number || "",
                    channel_name: channel.title || ""
                }))
        mpvController.loadAndPlay(url || "", offset || 0.0, 0, -1, [],
                                  false, -1, 0.0, headers || "", false, oscMode, false,
                                  label, false, false, "")
    }

    function requestTvStream() {
        tvTuneTimer.stop()
        if (!tvModeActive || tvLoading || tvChannels.length === 0)
            return

        cancelTvResolve()
        tvStreamError = ""
        openingSeconds = 0
        var channel = tvChannels[tvCurrentChannelIndex]
        // Load only the tuned playlist. Preserve each channel's schedule for
        // the session so returning to it still lands at the live offset.
        if (!channel.schedule) {
            tvLoading = true
            statusText = "LOADING " + channel.title
            youtubePlaylistBackend.load_playlist(channel.input)
            return
        }
        var resolved = findTvScheduleItem(channel)
        if (!resolved || !resolved.item || !resolved.item.url) {
            tvTuningStaticVisible = true
            tvTransitionBlankVisible = false
            tvStreamStarted = false
            statusText = tvChannelLabel(channel)
            if (mpvController.running) {
                tvStoppingForTune = true
                mpvController.stop()
            }
            return
        }

        var label = tvChannelLabel(channel)
        statusText = label
        tvStoppingForTune = false
        tvCurrentScheduleIndex = resolved.index
        if (resolved.item.kind === "commercial" && resolved.item.local === true) {
            launchTvPlayback(resolved.item.url || "", resolved.offset || 0.0,
                             label, "", resolved.item)
            return
        }
        var requestId = "tv-" + (++tvResolveSerial)
        tvPendingResolveId = requestId
        tvPendingPlayback = {
            offset: resolved.offset || 0.0,
            label: label,
            item: resolved.item
        }
        statusText = label
        youtubePlaylistBackend.resolve_video_stream(requestId, resolved.item.url || "", playbackQuality())
    }

    function handleTvStreamResolved(requestId, result) {
        if (!tvModeActive || requestId !== tvPendingResolveId)
            return

        var pending = tvPendingPlayback || ({})
        tvPendingResolveId = ""
        tvPendingPlayback = ({})
        var streamUrl = result && result.ok === true ? (result.url || "") : ""
        if (streamUrl !== "") {
            launchTvPlayback(streamUrl, pending.offset || 0.0,
                             pending.label || statusText, result.headers, pending.item)
            return
        }

        failTvStream(result && result.message ? result.message : "SERVER STREAM UNAVAILABLE")
    }

    function failTvStream(message) {
        tvResolveFailures++
        tvStreamError = message || "VIDEO UNAVAILABLE"
        tvTransitionBlankVisible = false
        tvTuningStaticVisible = true
        tvStreamStarted = false
        if (mpvController.running) {
            tvStoppingForTune = true
            mpvController.stop()
        }
        // Skip a bad playlist entry, but stop retrying an unavailable channel.
        var channel = tvChannels[tvCurrentChannelIndex]
        if (tvStreamError.indexOf("CANNOT REACH") === 0 || tvStreamError.indexOf("PAIR ") === 0) {
            tvModeActive = false
            tvTuningStaticVisible = false
            mode = "message"
            statusText = tvStreamError
        } else if (tvResolveFailures < 3 && channel && channel.schedule && channel.schedule.length > 1) {
            playNextTvScheduleItem()
        } else {
            statusText = "CHANNEL UNAVAILABLE"
        }
    }

    function playNextTvScheduleItem() {
        if (!tvModeActive || tvChannels.length === 0)
            return
        var channel = tvChannels[tvCurrentChannelIndex]
        if (!channel || !channel.schedule || channel.schedule.length === 0) {
            requestTvStream()
            return
        }
        var nextIndex = tvCurrentScheduleIndex + 1
        if (nextIndex < 0 || nextIndex >= channel.schedule.length)
            nextIndex = 0
        var nextItem = channel.schedule[nextIndex]
        tvStartedAtMs = Date.now() - Math.max(0, nextItem.start) * 1000.0
        tvChannelTunePending = false
        tvTransitionBlankVisible = true
        tvTuningStaticVisible = false
        tvStreamStarted = false
        requestTvStream()
    }

    function tuneTvIndex(index, immediate) {
        if (!tvModeActive || tvChannels.length === 0)
            return
        if (index < 0)
            index = tvChannels.length - 1
        if (index >= tvChannels.length)
            index = 0
        // Wrapping a one-playlist lineup selects the channel already playing.
        // Keep that stream (or its pending lookup) instead of covering it and
        // starting the same expensive YouTube extraction again.
        if (index === tvCurrentChannelIndex &&
                (tvStreamStarted || tvLoading || tvPendingResolveId !== "" || tvTuneTimer.running))
            return
        if (tvLoading) {
            youtubePlaylistBackend.cancel_playlist_load()
            tvLoading = false
        }
        tvResolveFailures = 0
        tvStreamError = ""
        if (tvCurrentChannelIndex !== index)
            tvPreviousChannelIndex = tvCurrentChannelIndex
        tvCurrentChannelIndex = index
        tvCurrentScheduleIndex = -1

        showTvStaticForChannel(tvChannels[tvCurrentChannelIndex])
        if (immediate)
            requestTvStream()
        else
            tvTuneTimer.restart()
    }

    function tuneTvRelative(delta, immediate) {
        tuneTvIndex(tvCurrentChannelIndex + delta, immediate)
    }

    function tuneTvNow() {
        if (!tvModeActive || tvLoading || tvTransitionBlankVisible || !tvTuningStaticVisible)
            return
        tvTuneTimer.stop()
        requestTvStream()
    }

    function tuneLastTvChannel() {
        if (tvPreviousChannelIndex < 0 || tvPreviousChannelIndex >= tvChannels.length)
            return
        tuneTvIndex(tvPreviousChannelIndex, false)
    }

    function handleTvPlaylistLoaded(items) {
        tvLoading = false
        var channel = tvChannels[tvCurrentChannelIndex]
        var lineup = buildTvSchedule(items)
        if (lineup.schedule.length === 0 || lineup.totalDuration <= 0) {
            failTvStream("NO VIDEOS AVAILABLE")
            return
        }
        channel.schedule = lineup.schedule
        channel.totalDuration = lineup.totalDuration
        requestTvStream()
    }

    function startTvMode() {
        if (!tvAutoChannelsEnabled() || playlists.length === 0) {
            mode = "message"
            statusText = !tvAutoChannelsEnabled() ? "NO CHANNELS AVAILABLE" : "ADD PLAYLISTS FIRST"
            return
        }

        tvTuneTimer.stop()
        tvModeActive = true
        tvLoading = false
        tvStreamStarted = false
        tvCurrentChannelIndex = 0
        tvPreviousChannelIndex = -1
        tvStartedAtMs = Date.now()
        tvCommercialPool = localCommercialPool()
        tvCommercialDeck = []
        statusText = "LOADING TV MODE"
        mode = "tv"

        if (mpvController.running) {
            tvStoppingForTune = true
            mpvController.stop()
        }

        tvChannels = shuffleList(playlists).map(function(source, index) {
            return { number: padChannelNumber(index + 2), title: source.title, input: source.input }
        })
        tuneTvIndex(0, true)
    }

    function exitTvMode() {
        youtubePlaylistBackend.cancel_playlist_load()
        loadingPlaylist = false
        tvTuneTimer.stop()
        cancelTvResolve()
        tvModeActive = false
        tvLoading = false
        tvTuningStaticVisible = false
        tvTransitionBlankVisible = false
        tvChannelTunePending = false
        tvStreamStarted = false
        tvCurrentScheduleIndex = -1
        if (mpvController.running)
            mpvController.stop()
        loadPlaylistLibrary(currentPlaylistIndex)
    }

    function videoIndexForItem(item, fallback) {
        var raw = item ? item.index : undefined
        if (typeof raw === "number" && !isNaN(raw))
            return raw
        var parsed = parseInt(raw)
        return isNaN(parsed) ? fallback : parsed
    }

    function videoRowForVideoIndex(index) {
        if (videoRows.length <= 1)
            return 0
        return Math.max(1, Math.min(videoRows.length - 1, index + 1))
    }

    function playPlaybackVideoIndex(index) {
        if (index < 0 || index >= playbackVideos.length) return
        playingTaterBumper = false
        pendingBumperVideoIndex = -1
        playbackVideoIndex = index
        var item = playbackVideos[index] || ({})
        currentVideoIndex = Math.max(0, Math.min(videos.length - 1, videoIndexForItem(item, index)))
        videoList.currentIndex = videoRowForVideoIndex(currentVideoIndex)

        cancelPlaylistPlaybackResolve()
        mode = "resolving"
        statusText = "OPENING " + (item.title || "VIDEO")
        openingSeconds = 0
        if (mpvController.running)
            mpvController.stop()
        pendingVideoItem = item
        pendingVideoResolveId = "video-" + (++videoResolveSerial)
        youtubePlaylistBackend.resolve_video_stream(pendingVideoResolveId, item.url || "", playbackQuality())
    }

    function cancelPlaylistPlaybackResolve() {
        if (pendingVideoResolveId !== "")
            youtubePlaylistBackend.cancel_video_stream_resolve()
        pendingVideoResolveId = ""
        pendingVideoItem = ({})
    }

    function launchPlaylistVideo(item, url, headers) {

        var title = item.title || "VIDEO"
        statusText = "LOADING " + title
        mode = "playing"
        stoppingPlayback = false
        mpvController.setViewingContext({
            source: "public_access",
            media_id: item.id || item.videoId || "",
            media_type: "video",
            title: title,
            series_title: currentPlaylist.title || playlistTitle || "",
            module_id: moduleId
        })
        mpvController.loadAndPlay(url, 0.0, 0, -1, [], false, -1, 0.0,
                                  headers || "", false, "", false, title, false, false, "")
    }

    function publicAccessSeriesKey() {
        return String(currentPlaylist.input || currentPlaylist.url ||
                      playlistInput || playlistTitle || "public-access").trim()
    }

    function playTaterBumperBeforeVideo(index) {
        var bumper = TaterBumpers.next(appCore, "public-access-series")
        if (!bumper || !bumper.url) {
            playPlaybackVideoIndex(index)
            return
        }
        playingTaterBumper = true
        pendingBumperVideoIndex = index
        mode = "playing"
        stoppingPlayback = false
        statusText = "TATER TUBE"
        mpvController.setViewingContext({ suppress_viewing_event: true })
        mpvController.loadAndPlay(bumper.url, 0.0, 0, -1, [], false, -1, 0.0,
                                  "", false, "", false, "TATER TUBE")
    }

    function finishTaterBumper() {
        var nextIndex = pendingBumperVideoIndex
        playingTaterBumper = false
        pendingBumperVideoIndex = -1
        if (nextIndex >= 0 && nextIndex < playbackVideos.length) {
            playPlaybackVideoIndex(nextIndex)
            return
        }
        returnToVideoList()
    }

    function playIndex(index) {
        if (index < 0 || index >= videos.length) return
        playbackVideos = videos.slice()
        playPlaybackVideoIndex(index)
    }

    function shuffleVideos() {
        var shuffled = videos.slice()
        for (var i = shuffled.length - 1; i > 0; i--) {
            var j = Math.floor(Math.random() * (i + 1))
            var tmp = shuffled[i]
            shuffled[i] = shuffled[j]
            shuffled[j] = tmp
        }
        return shuffled
    }

    function playShuffle() {
        if (videos.length === 0) return
        playbackVideos = shuffleVideos()
        playPlaybackVideoIndex(0)
    }

    function selectVideoRow(index) {
        if (index < 0 || index >= videoRows.length) return
        var row = videoRows[index] || ({})
        if (row.rowType === "shuffle") {
            playShuffle()
            return
        }

        var videoIndex = row.videoIndex
        if (typeof videoIndex !== "number")
            videoIndex = index - 1
        playIndex(videoIndex)
    }

    function setVideoRowIndex(index) {
        var next = Math.max(0, Math.min(videoList.count - 1, index))
        videoList.currentIndex = next
        var row = videoRows[next] || ({})
        if (row.rowType === "video" && typeof row.videoIndex === "number")
            currentVideoIndex = row.videoIndex
    }

    function returnToVideoList() {
        cancelPlaylistPlaybackResolve()
        mode = videos.length > 0 ? "list" : "message"
        if (videos.length > 0)
            setVideoRowIndex(videoRowForVideoIndex(currentVideoIndex))
        if (mpvController.running)
            mpvController.stop()
    }

    function pageVideoList(direction) {
        if (videos.length === 0) return
        var rowHeight = chrome.row
        var rows = Math.max(1, Math.floor(videoList.height / rowHeight) - 1)
        var next = Math.max(0, Math.min(videoList.count - 1, videoList.currentIndex + direction * rows))
        setVideoRowIndex(next)
        videoList.positionViewAtIndex(next, ListView.Contain)
    }

    Keys.onPressed: function(event) {
        if (mode === "resolving") {
            if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
                returnToVideoList()
                event.accepted = true
            }
            return
        }
        if (mode === "library") {
            if (event.key === Qt.Key_Up) {
                libraryList.currentIndex = Math.max(0, libraryList.currentIndex - 1)
                currentPlaylistIndex = libraryList.currentIndex
                event.accepted = true
            } else if (event.key === Qt.Key_Down) {
                libraryList.currentIndex = Math.min(libraryList.count - 1, libraryList.currentIndex + 1)
                currentPlaylistIndex = libraryList.currentIndex
                event.accepted = true
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                selectPlaylist(libraryList.currentIndex)
                event.accepted = true
            } else if (event.key === Qt.Key_Menu) {
                refreshAllPlaylists()
                event.accepted = true
            } else if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
                goBack()
                event.accepted = true
            }
            return
        }

        if (mode === "tvmenu") {
            if (event.key === Qt.Key_Up) {
                tvMenuList.currentIndex = Math.max(0, tvMenuList.currentIndex - 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Down) {
                tvMenuList.currentIndex = Math.min(tvMenuList.count - 1, tvMenuList.currentIndex + 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                selectTvMenu(tvMenuList.currentIndex)
                event.accepted = true
            } else if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
                loadPlaylistLibrary(currentPlaylistIndex)
                event.accepted = true
            }
            return
        }

        if (mode === "commercialcategories") {
            if (event.key === Qt.Key_Up) {
                commercialCategoryList.currentIndex = Math.max(0, commercialCategoryList.currentIndex - 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Down) {
                commercialCategoryList.currentIndex = Math.min(commercialCategoryList.count - 1,
                                                               commercialCategoryList.currentIndex + 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Left || event.key === Qt.Key_PageUp) {
                pageCommercialCategories(-1)
                event.accepted = true
            } else if (event.key === Qt.Key_Right || event.key === Qt.Key_PageDown) {
                pageCommercialCategories(1)
                event.accepted = true
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                toggleCommercialCategory(commercialCategoryList.currentIndex)
                event.accepted = true
            } else if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
                showTvMenu()
                event.accepted = true
            }
            return
        }

        if (mode === "tv") {
            if (event.key === Qt.Key_Up) {
                tuneTvRelative(1, false)
                event.accepted = true
            } else if (event.key === Qt.Key_Down) {
                tuneTvRelative(-1, false)
                event.accepted = true
            } else if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) {
                event.accepted = true
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                tuneTvNow()
                event.accepted = true
            } else if (event.key === Qt.Key_Menu) {
                mpvController.sendKey("MENU")
                event.accepted = true
            } else if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
                exitTvMode()
                event.accepted = true
            }
            return
        }

        if (mode === "list") {
            if (event.key === Qt.Key_Up) {
                setVideoRowIndex(videoList.currentIndex - 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Down) {
                setVideoRowIndex(videoList.currentIndex + 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Left || event.key === Qt.Key_PageUp) {
                pageVideoList(-1)
                event.accepted = true
            } else if (event.key === Qt.Key_Right || event.key === Qt.Key_PageDown) {
                pageVideoList(1)
                event.accepted = true
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                selectVideoRow(videoList.currentIndex)
                event.accepted = true
            } else if (event.key === Qt.Key_Menu) {
                refreshCurrentPlaylist()
                event.accepted = true
            } else if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
                loadPlaylistLibrary(currentPlaylistIndex)
                event.accepted = true
            }
            return
        }

        if (mode === "playing") {
            if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
                playingTaterBumper = false
                pendingBumperVideoIndex = -1
                stoppingPlayback = true
                mpvController.stop()
                returnToVideoList()
                event.accepted = true
            } else if (event.key === Qt.Key_Menu) {
                mpvController.sendKey("MENU")
                event.accepted = true
            } else if (event.key === Qt.Key_Left) {
                mpvController.sendKey("LEFT")
                event.accepted = true
            } else if (event.key === Qt.Key_Right) {
                mpvController.sendKey("RIGHT")
                event.accepted = true
            } else if (event.key === Qt.Key_Space || event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                mpvController.sendKey("SPACE")
                event.accepted = true
            }
            return
        }

        if (mode === "message" || mode === "loading") {
            if (mode === "message" && (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)) {
                loadPlaylistLibrary(currentPlaylistIndex)
                event.accepted = true
            } else if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
                youtubePlaylistBackend.cancel_playlist_load()
                if (playlists.length) loadPlaylistLibrary(currentPlaylistIndex)
                else goBack()
                event.accepted = true
            }
        }
    }

    Component.onCompleted: {
        openTvAfterSync = !!navParams.openTvMenu
        loadPlaylistLibrary(0)
    }

    Component.onDestruction: {
        cancelPlaylistPlaybackResolve()
        cancelTvResolve()
        youtubePlaylistBackend.cancel_playlist_load()
        if (menuSoundPlayer)
            menuSoundPlayer.setContextActive("qml:youtube-playback", false)
        if (mpvController.running)
            mpvController.stop()
    }

    Timer {
        interval: 1000
        repeat: true
        running: mixRoot.mode === "resolving" || (mixRoot.tvModeActive && (mixRoot.tvLoading || mixRoot.tvPendingResolveId !== ""))
        onTriggered: mixRoot.openingSeconds++
    }

    Timer {
        id: tvTuneTimer
        interval: mixRoot.tvTuneDelayMs
        repeat: false
        onTriggered: mixRoot.requestTvStream()
    }

    Connections {
        target: appCore

        function onModuleSettingChanged(mid, key, value) {
            if (mid !== mixRoot.moduleId || key !== "commercial_library_updated_ms")
                return
            if (mixRoot.mode === "commercialcategories")
                mixRoot.buildCommercialCategoryRows()
        }
    }

    Connections {
        target: youtubePlaylistBackend

        function onAuthStateChanged() {
            if (mpvController.running)
                mpvController.stop()
            loadPlaylistLibrary(0)
        }

        function onLibraryLoaded(rows) {
            playlists = rows || []
            if (!playlists.length) {
                mode = "message"
                statusText = "ADD PLAYLISTS ON TATER TUBE SERVER\nLIBRARY → YOUTUBE"
                return
            }
            buildPlaylistRows()
            mode = "library"
            libraryList.currentIndex = Math.max(0, Math.min(libraryIndex, playlistRows.length - 1))
            if (openTvAfterSync) {
                openTvAfterSync = false
                showTvMenu()
            }
        }

        function onPlaylistLoaded(title, items) {
            if (tvModeActive && tvLoading) {
                handleTvPlaylistLoaded(items || [])
                return
            }

            loadingPlaylist = false
            playlistTitle = title || playlistTitle || "YOUTUBE PLAYLIST"
            videos = items || []
            buildVideoRows()
            if (videos.length === 0) {
                mode = "message"
                statusText = "PLAYLIST HAS NO VIDEOS"
                return
            }
            mode = "list"
            currentVideoIndex = Math.min(currentVideoIndex, videos.length - 1)
            setVideoRowIndex(videoRowForVideoIndex(currentVideoIndex))
        }

        function onErrorOccurred(message) {
            if (tvModeActive && tvLoading) {
                tvLoading = false
                failTvStream(message)
                return
            }

            loadingPlaylist = false
            mode = "message"
            statusText = message || "YOUTUBE PLAYLIST FAILED"
        }

        function onVideoStreamResolved(requestId, result) {
            if (requestId === pendingVideoResolveId && pendingVideoResolveId !== "") {
                var item = pendingVideoItem
                pendingVideoResolveId = ""
                pendingVideoItem = ({})
                if (result && result.ok === true && result.url) {
                    launchPlaylistVideo(item, result.url, result.headers)
                } else {
                    mode = "message"
                    statusText = result && result.message ? result.message : "VIDEO UNAVAILABLE"
                }
                return
            }
            handleTvStreamResolved(requestId, result)
        }
    }

    Connections {
        target: mpvController

        function onPlaybackFinishedNaturally(finalPositionMs, finalDurationMs) {
            if (tvModeActive) {
                if (tvStreamStarted)
                    playNextTvScheduleItem()
                return
            }
            if (mode !== "playing") return
            if (playingTaterBumper) {
                finishTaterBumper()
                return
            }
            if (autoplayNext() && playbackVideoIndex + 1 < playbackVideos.length) {
                var nextIndex = playbackVideoIndex + 1
                if (TaterBumpers.enabledByDefault(
                            appCore.get_setting("", "tater_bumpers_public_access_series")) &&
                        TaterBumpers.shouldPlayBetweenEpisodes(
                            "public-access", publicAccessSeriesKey())) {
                    playTaterBumperBeforeVideo(nextIndex)
                } else {
                    playPlaybackVideoIndex(nextIndex)
                }
                return
            }
            returnToVideoList()
        }

        function onPlaybackFinished(finalPositionMs, finalDurationMs) {
            if (tvModeActive) {
                if (tvStoppingForTune) {
                    tvStoppingForTune = false
                    return
                }
                exitTvMode()
                return
            }
            if (stoppingPlayback) {
                stoppingPlayback = false
                return
            }
            if (playingTaterBumper) {
                finishTaterBumper()
                return
            }
            if (mode === "playing")
                returnToVideoList()
        }

        function onPlaybackFailed() {
            if (tvModeActive) {
                if (tvStoppingForTune) {
                    tvStoppingForTune = false
                    return
                }
                failTvStream("VIDEO COULD NOT PLAY")
                return
            }
            if (playingTaterBumper) {
                finishTaterBumper()
                return
            }
            mode = "message"
            statusText = "YOUTUBE PLAYBACK FAILED"
            if (mpvController.running)
                mpvController.stop()
        }

        function onScriptMessageReceived(message, arg) {
            if (!tvModeActive)
                return
            if (message === "240mp-ota-file-loaded") {
                if (!tvStreamStarted) return
                tvResolveFailures = 0
                tvStreamError = ""
                var showTunedChannel = tvChannelTunePending
                tvChannelTunePending = false
                tvTransitionBlankVisible = false
                tvTuningStaticVisible = false
                tvStreamStarted = true
                if (showTunedChannel)
                    mpvController.sendScriptMessage("240mp-ota-tuned-channel", statusText)
                return
            }
            if (message === "240mp-ota-tune-now") {
                tuneTvNow()
                return
            }
            if (message === "240mp-ota-last-channel") {
                tuneLastTvChannel()
                return
            }
            if (message !== "240mp-ota-channel-step")
                return

            var delta = parseInt(arg)
            if (isNaN(delta) || delta === 0)
                return
            tuneTvRelative(delta, false)
        }
    }

    StaticBackground {
        anchors.fill: parent
        themeName: root.currentTheme
        visible: mixRoot.backgroundStaticVisible
        running: visible
    }

    Rectangle {
        anchors.fill: parent
        color: mixRoot.backgroundStaticVisible ? "transparent" : (mode === "tv" ? "black" : root.surfaceColor)
    }

    AppBar {
        visible: mode !== "tv" && !chrome.visible
        iconSource: moduleIcon
        iconHeight: root.sh * 0.075
        title: moduleName
        subtitle: "YOUTUBE PLAYLISTS"
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.topMargin: root.headerTop
        anchors.leftMargin: root.headerLeft
    }

    Text {
        visible: mode === "loading" || mode === "message" || mode === "playing" || mode === "resolving"
                 || (mode === "tv" && (tvLoading || tvPendingResolveId !== "" || tvStreamError !== ""))
        text: mode === "resolving" || (mode === "tv" && tvPendingResolveId !== "")
              ? statusText + "\nOPENING VIDEO  " + openingSeconds + "S\nFIRST PLAY CAN TAKE A MINUTE\nB: BACK"
              : (mode === "tv" && tvStreamError !== ""
                 ? statusText + "\n" + tvStreamError + "\nUP / DOWN: CHANNEL   B: BACK"
                 : statusText)
        color: root.primaryColor
        font.family: root.globalFont
        font.capitalization: Font.AllUppercase
        anchors.centerIn: parent
        horizontalAlignment: Text.AlignHCenter
        width: root.sw * 0.78
        wrapMode: Text.WordWrap
        font.pixelSize: root.uiFont(0.045)
    }

    Rectangle {
        visible: mode === "tv" && tvChannelTunePending && tvTuningStaticVisible
                 && !tvLoading && !tvTransitionBlankVisible
        z: 5
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.topMargin: root.sh * 0.09
        anchors.rightMargin: root.sw * 0.07
        width: Math.max(tvChannelText.implicitWidth + root.sw * 0.04, root.sw * 0.18)
        height: root.sh * 0.085
        color: "#60000000"
        border.color: root.primaryColor
        border.width: Math.max(1, root.sh * 0.004)

        Text {
            id: tvChannelText
            anchors.centerIn: parent
            text: statusText
            color: root.primaryColor
            font.family: root.globalFont
            font.capitalization: Font.AllUppercase
            font.pixelSize: root.uiFont(0.055)
        }
    }

    RetroFrame {
        id: chrome
        visible: libraryList.visible || videoList.visible || tvMenuList.visible || commercialCategoryList.visible
        title: moduleName
        subtitle: mode === "list" ? playlistTitle : mode === "library" ? "Playlists" :
                  mode === "tvmenu" ? "TV Mode" : "Commercials"
        action: mode === "list" ? "Play" : "Open"
        extraButton: "Menu"; extraAction: mode === "library" || mode === "list" ? "Refresh" : ""
    }
    component PlaylistMenu: ListView {
        id: choices
        property bool videos: false
        x: chrome.inset; y: chrome.bodyTop
        width: chrome.span; height: chrome.space
        clip: true; focus: visible
        delegate: RetroRow {
            band: index%2 === 0
            unit: chrome.unit; height: chrome.row
            selected: choices.currentIndex === index
            number: choices.videos && modelData.rowType !== "shuffle" ? String(modelData.videoIndex+1).padStart(2,"0") : ""
            symbol: choices.videos ? "" : "public"
            label: modelData.rowType === "shuffle" ? "Shuffle" : modelData.title || "Playlist"
            detail: modelData.detail || modelData.description || ""
            arrow: detail !== "ON" && detail !== "OFF"
        }
    }
    PlaylistMenu {
        id: libraryList
        visible: mode === "library"
        model: playlistRows
        onCurrentIndexChanged: currentPlaylistIndex = currentIndex
    }
    PlaylistMenu { id: tvMenuList; visible: mode === "tvmenu"; model: tvMenuRows }
    PlaylistMenu { id: commercialCategoryList; visible: mode === "commercialcategories"; model: commercialCategoryRows }
    PlaylistMenu { id: videoList; visible: mode === "list"; model: videoRows; videos: true }
}

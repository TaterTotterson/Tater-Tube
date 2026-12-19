import QtQuick
import Components
import "../../shared/TaterBumpers.js" as TaterBumpers

FocusScope {
    id: tvRoot

    property var navParams: ({})

    signal goBack()

    property string tubeModuleId: "com.240mp.usenet"
    property var channels: []
    property int currentIndex: -1
    property int previousIndex: -1
    property double playingStartMs: 0
    property double playingEndMs: 0
    // Earliest position after finishing a segment or skipping a disabled bumper.
    property double playbackFloorMs: 0
    property string playingUrl: ""
    property bool waitingForLineup: false
    property double startedAtMs: 0
    property bool loading: true
    property bool refreshingServerLineup: false
    property bool leaving: false
    property bool tuningStaticVisible: true
    property bool noSignalVisible: false
    property bool stoppingForTune: false
    property bool streamStarted: false
    property bool transitionBlankVisible: false
    property bool showChannelLabelAfterTransition: false
    // Debounce channel surfing without making every cold tune wait a full second.
    property int tuneDelayMs: 700
    property string statusText: "LOADING SERVER TV"
    property string streamInfoText: ""
    property bool currentStreamUsesServer: false
    property bool guideChannelVisible: false
    property var guideDisplayChannels: []
    property var guideLineupMetadata: ({})
    property double guideNowMs: Date.now()
    property double guideServerClockOffsetMs: 0
    property string guideMascotSource: Qt.resolvedUrl("../../../assets/images/mascots/usenet.png")
    property bool teletextVisible: false
    property string teletextPage: "100"
    property string teletextTitle: "TATERTEXT INDEX"
    property double teletextNowMs: Date.now()
    property var teletextActiveStreams: []
    property var teletextServerStatus: ({})
    property string teletextFont: "DejaVu Sans Mono"

    focus: true

    function settingEnabled(moduleId, key, fallback) {
        var value = appCore.get_setting(moduleId, key)
        if (value === undefined || value === null || value === "")
            return fallback
        return value === true || value === "ON" || value === "true" || value === "1"
    }

    function guideServiceEnabled() {
        return settingEnabled(tubeModuleId, "tube_tv_guide_channel", true)
    }

    function teletextServiceEnabled() {
        return settingEnabled(tubeModuleId, "tube_tv_teletext", true)
    }

    function channelLabel(channel) {
        if (!channel) return "CH --"
        var title = String(channel.title || "").trim()
        return "CH " + (channel.number || "--") + (title !== "" ? " " + title : "")
    }

    function isGuideChannel(channel) {
        return channel && channel.guideChannel === true
    }

    function guideChannel() {
        return {
            number: "999",
            title: "TATER GUIDE",
            guideChannel: true,
            schedule: [],
            totalDuration: 3600
        }
    }

    function formatShortDuration(seconds) {
        var total = Math.max(0, Math.round(Number(seconds || 0)))
        var minutes = Math.floor(total / 60)
        if (minutes <= 0)
            return total + "S"
        if (minutes < 60)
            return minutes + "M"
        var hours = Math.floor(minutes / 60)
        var remaining = minutes % 60
        return hours + "H" + (remaining > 0 ? " " + remaining + "M" : "")
    }

    function scheduleTitle(row) {
        if (!row)
            return "STAND BY"
        var title = String(row.title || "").trim()
        if (title !== "")
            return title.toUpperCase()
        var path = String(row.path || "").split(/[\\/]/)
        return path.length > 0 ? String(path[path.length - 1]).toUpperCase() : "UNTITLED"
    }

    function scheduleKindLabel(row) {
        var kind = String((row && (row.kind || row.mediaType || row.type)) || "MEDIA").toUpperCase()
        if (kind === "COMMERCIAL")
            return "SPOT"
        if (kind === "BUMPER")
            return "BUMPER"
        if (kind === "TATER_BUMPER")
            return "TATER"
        if (kind === "EPISODE")
            return "TV"
        if (kind === "MOVIE")
            return "MOVIE"
        return kind
    }

    function isInterstitialItem(item) {
        var kind = String((item && item.kind) || "").toLowerCase()
        return kind === "commercial" || kind === "bumper" || kind === "tater_bumper"
    }

    function guideNextRows(channel, currentIndex, count) {
        if (!channel || !channel.schedule || channel.schedule.length === 0)
            return []
        if (currentIndex < 0) return []
        var rows = []
        var end = Math.min(channel.schedule.length, currentIndex + 1 + count)
        for (var i = currentIndex + 1; i < end; i++)
            rows.push(channel.schedule[i])
        return rows
    }

    function guideRowPitch() {
        return Math.max(1, root.sh * 0.14) + Math.max(1, root.sh * 0.006)
    }

    function guideCycleHeight() {
        var count = guideDisplayChannels ? guideDisplayChannels.length : 0
        return count * guideRowPitch()
    }

    function guideScrollSpeed() {
        return guideRowPitch() / 14.0
    }

    function timelineNowMs() {
        return Date.now() + guideServerClockOffsetMs
    }

    function guideTimelineNowMs() {
        return guideNowMs + guideServerClockOffsetMs
    }

    function teletextTimelineNowMs() {
        return teletextNowMs + guideServerClockOffsetMs
    }

    function guideScrollY() {
        var cycleHeight = guideCycleHeight()
        if (cycleHeight <= 0)
            return 0
        var elapsed = Math.max(0, (guideTimelineNowMs() - startedAtMs) / 1000.0)
        var offset = (elapsed * guideScrollSpeed()) % cycleHeight
        return offset
    }

    function guideVisibleChannels(viewportHeight, firstRow) {
        var base = guideDisplayChannels || []
        if (base.length === 0) return []
        var count = Math.ceil(Math.max(0, viewportHeight) / guideRowPitch()) + 1
        var rows = []
        for (var i = 0; i < count; i++) {
            var index = (firstRow + i) % base.length
            rows.push({ channel: base[index], stripe: firstRow + i })
        }
        return rows
    }

    function teletextChannels() {
        if (!teletextServiceEnabled())
            return []
        return [
            { number: "100", title: "TATERTEXT INDEX", teletextPage: "100" },
            { number: "101", title: "TATER STATUS", teletextPage: "101" },
            { number: "200", title: "TUBE TV GUIDE", teletextPage: "200" },
            { number: "300", title: "SYSTEM STATS", teletextPage: "300" },
            { number: "400", title: "NOW PLAYING", teletextPage: "400" },
            { number: "500", title: "SERVER STATUS", teletextPage: "500" },
            { number: "600", title: "CONTROLS HELP", teletextPage: "600" },
            { number: "888", title: "SUBTITLES", teletextPage: "888" }
        ]
    }

    function isTeletextChannel(channel) {
        return channel && String(channel.teletextPage || "") !== ""
    }

    function teletextChannelCount() {
        return teletextChannels().length
    }

    function teletextRealChannels() {
        return guideDisplayChannels || []
    }

    function serviceChannels(realChannels) {
        var out = (realChannels || []).concat(teletextChannels())
        if (guideServiceEnabled())
            out.push(guideChannel())
        return out
    }

    function startupChannelIndex(realChannels) {
        var rows = realChannels || []
        for (var i = 0; i < rows.length; i++) {
            if (String((rows[i] && rows[i].number) || "") === "02")
                return i
        }
        return 0
    }

    function teletextTwo(value) {
        return value < 10 ? "0" + value : String(value)
    }

    function teletextClock() {
        var d = new Date(teletextNowMs)
        return teletextTwo(d.getHours()) + ":" + teletextTwo(d.getMinutes()) + ":" + teletextTwo(d.getSeconds())
    }

    function teletextDate() {
        var d = new Date(teletextNowMs)
        return teletextTwo(d.getMonth() + 1) + "/" + teletextTwo(d.getDate()) + "/" + String(d.getFullYear()).slice(-2)
    }

    function teletextClean(value, fallback) {
        var text = String(value === undefined || value === null ? "" : value).trim()
        return text === "" ? fallback : text.toUpperCase()
    }

    function teletextShort(value, limit) {
        var text = teletextClean(value, "")
        if (text.length <= limit)
            return text
        return text.slice(0, Math.max(0, limit - 1)) + "."
    }

    function teletextLine(text, color, bg) {
        return {
            text: teletextClean(text, "").slice(0, 42),
            color: color || "#ffffff",
            bg: bg || "transparent"
        }
    }

    function teletextBlank() {
        return teletextLine("", "#ffffff")
    }

    function teletextHeader(page, title, bg) {
        return [
            teletextLine("P" + page + "  TATERTEXT  " + teletextDate() + " " + teletextClock(), "#ffffff", "#000000"),
            teletextLine("##########################################", "#ffff00", bg || "#0018a8"),
            teletextLine("## " + teletextShort(title, 36), "#ffff00", bg || "#0018a8"),
            teletextLine("##########################################", "#ffff00", bg || "#0018a8")
        ]
    }

    function teletextArtTater(color) {
        return [
            teletextLine("        .----.       .----.", color || "#ffff00"),
            teletextLine("       / T  T |     / TUBE|", color || "#ffff00"),
            teletextLine("      |  .--. |    | .--. |", "#ffffff"),
            teletextLine("      | ( OO )|    | ON  ||", "#ffffff"),
            teletextLine("       '.___.'      '.___.'", color || "#ffff00")
        ]
    }

    function teletextArtDish(color) {
        return [
            teletextLine("          ____", color || "#00ffff"),
            teletextLine("     ____/    )   TATER SIGNAL", color || "#00ffff"),
            teletextLine("   _/  __   _/    ))  ))  ))", "#ffffff"),
            teletextLine("  /___/  )_/      GOOD LOCK", "#ffff00")
        ]
    }

    function teletextBox(rows, title, color) {
        rows.push(teletextLine("+" + "----------------------------------------" + "+", color || "#ff3030"))
        rows.push(teletextLine("| " + teletextShort(title, 38), color || "#ff3030"))
        rows.push(teletextLine("+" + "----------------------------------------" + "+", color || "#ff3030"))
    }

    function teletextSetting(key, fallback) {
        var value = appCore.get_setting(tubeModuleId, key)
        if (value === undefined || value === null || value === "")
            return fallback
        return value
    }

    function teletextSetupStatus() {
        var status = usenetBackend.get_setup_status()
        return status || ({})
    }

    function teletextRefreshData() {
        teletextNowMs = Date.now()
        teletextServerStatus = teletextSetupStatus()
        if (teletextVisible && (teletextPage === "300" || teletextPage === "400" || teletextPage === "500"))
            usenetBackend.load_active_streams()
    }

    function teletextAddFooter(rows) {
        rows.push(teletextBlank())
        rows.push(teletextLine(" FASTEXT  RED   GREEN  YELLOW  BLUE ", "#000000", "#00ffff"))
        rows.push(teletextLine("  TUNE UP/DOWN FOR NEXT SERVICE PAGE", "#ffff00", "#000000"))
        return rows
    }

    function teletextIndexRows() {
        var rows = teletextHeader("100", "TATER TUBE MAIN INDEX", "#0018a8")
        rows = rows.concat(teletextArtTater("#ffff00"))
        rows.push(teletextLine("100 MAIN INDEX       101 TATER STATUS", "#00ff00", "#000000"))
        rows.push(teletextLine("200 TUBE TV GUIDE    300 SYSTEM MAP", "#ffffff", "#000000"))
        rows.push(teletextLine("400 NOW PLAYING      500 SERVER ROOM", "#ffffff", "#000000"))
        rows.push(teletextLine("600 REMOTE HELP      888 SUBTITLES", "#ffffff", "#000000"))
        rows.push(teletextLine("==========================================", "#ff3030"))
        rows.push(teletextLine("   WELCOME TO THE TATER TEXT SERVICE", "#ffff00", "#0018a8"))
        rows.push(teletextLine("   NO CURSOR - WAIT FOR YOUR PAGE", "#00ffff"))
        rows.push(teletextLine("   OLD SIGNALS  NEW TUBES  HOT SPUDS", "#00ff00"))
        return teletextAddFooter(rows)
    }

    function teletextStatusRows() {
        var status = teletextServerStatus || ({})
        var channelCount = teletextRealChannels().length
        var settings = guideLineupMetadata.settings || ({})
        var commercials = settings.commercials_enabled !== false
        var autoChannels = settings.auto_channels !== false
        var mode = teletextClean(teletextSetting("tube_transcode_mode", "AUTO"), "AUTO")
        var quality = profileLabel(teletextSetting("tube_transcode_quality", "AUTO"))
        var rows = teletextHeader("101", "TATER TUBE STATUS", "#d60000")
        teletextBox(rows, "SET TOP BOX REPORT", "#ffff00")
        rows.push(teletextLine("APP VERSION .... " + appCore.appVersion, "#00ff00"))
        rows.push(teletextLine("SERVER PAIRED ... " + (status.configured ? "YES" : "NO"), status.configured ? "#00ff00" : "#ff3030"))
        rows.push(teletextLine("TUBE CHANNELS ... " + channelCount + "    TEXT " + teletextChannelCount(), "#ffffff"))
        rows.push(teletextLine("SCREEN .......... " + Math.round(root.sw) + "X" + Math.round(root.sh), "#ffffff"))
        rows.push(teletextLine("TRANSCODE ....... " + mode + " / " + (quality === "" ? "AUTO" : quality), "#00ffff"))
        rows.push(teletextLine("COMMERCIALS ..... " + (commercials ? "ON" : "OFF"), commercials ? "#00ff00" : "#ffff00"))
        rows.push(teletextLine("AUTO CHANNELS ... " + (autoChannels ? "ON" : "OFF"), autoChannels ? "#00ff00" : "#ffff00"))
        rows = rows.concat(teletextArtDish("#00ffff"))
        return teletextAddFooter(rows)
    }

    function teletextGuideRows() {
        var rows = teletextHeader("200", "TATER GUIDE", "#0018a8")
        var list = teletextRealChannels()
        if (list.length === 0) {
            rows.push(teletextLine("NO TUBE TV CHANNELS AVAILABLE", "#ff3030"))
            rows.push(teletextLine("CHECK SERVER SCHEDULE AND MEDIA DURATIONS", "#ffff00"))
        } else {
            rows.push(teletextLine(" CH   NOW SHOWING                 NEXT", "#000000", "#00ffff"))
            for (var i = 0; i < Math.min(7, list.length); i++) {
                var channel = list[i]
                var resolved = findScheduleItem(channel, teletextTimelineNowMs())
                var current = resolved ? resolved.item : null
                var next = guideNextRows(channel, resolved ? resolved.index : -1, 1)
                var label = String(channel.number || "--") + "  " + teletextShort(scheduleTitle(current), 24)
                rows.push(teletextLine(label, i % 2 === 0 ? "#ffffff" : "#ffff00", i % 2 === 0 ? "#000000" : "#00005f"))
                if (next.length > 0)
                    rows.push(teletextLine("     >> " + teletextShort(scheduleTitle(next[0]), 31), "#00ff00"))
            }
        }
        return teletextAddFooter(rows)
    }

    function teletextSystemRows() {
        var rows = teletextHeader("300", "TATER WEATHER MAP", "#0018a8")
        rows.push(teletextLine("      SYSTEM CONDITIONS FOR THE TUBE", "#00ff00"))
        rows.push(teletextLine("        .-''''-.      SNOW  40%", "#ffff00"))
        rows.push(teletextLine("      .'  CRT   '.    BUZZ  LOW", "#ffff00"))
        rows.push(teletextLine("     /  STATIC   |    SYNC  GOOD", "#ffffff"))
        rows.push(teletextLine("     '._      _.'     HEAT  OK", "#ffffff"))
        rows.push(teletextLine("--------'----'----------------------", "#ff3030"))
        rows.push(teletextLine("RESOLUTION ..... " + Math.round(root.sw) + "X" + Math.round(root.sh), "#ffffff"))
        rows.push(teletextLine("SERVER ......... " + (teletextServerStatus.configured ? "LOCKED" : "NOT PAIRED"), teletextServerStatus.configured ? "#00ff00" : "#ff3030"))
        rows.push(teletextLine("STREAMS ........ " + teletextActiveStreams.length + " ACTIVE", "#ffffff"))
        rows.push(teletextLine("OUTLOOK ........ TRACKING IMPROVING", "#00ffff"))
        return teletextAddFooter(rows)
    }

    function teletextNowPlayingRows() {
        var rows = teletextHeader("400", "NOW PLAYING", "#0018a8")
        rows.push(teletextLine("   ___   ___   ___     ACTIVE STREAMS", "#ffff00"))
        rows.push(teletextLine("  |REC| |PLAY| |TV |    LIVE FROM SERVER", "#ffff00"))
        rows.push(teletextLine("   ---   ---   ---", "#ff3030"))
        var streams = asList(teletextActiveStreams)
        if (streams.length === 0) {
            rows.push(teletextLine("NO ACTIVE SERVER STREAMS", "#ffff00"))
            rows.push(teletextLine("STAND BY FOR TRANSMISSION", "#00ffff"))
        } else {
            for (var i = 0; i < Math.min(4, streams.length); i++) {
                var row = streams[i] || ({})
                rows.push(teletextLine("> " + teletextShort(row.title || row.name || row.path || "UNTITLED", 35), "#ffffff", "#00005f"))
                rows.push(teletextLine("  BOX " + teletextShort(row.player_name || row.player || "TATER", 18) + "  " + teletextShort(streamInfoFromActiveStream(row), 16), "#00ff00"))
            }
        }
        return teletextAddFooter(rows)
    }

    function teletextServerRows() {
        var status = teletextServerStatus || ({})
        var serverUrl = teletextShort(status.serverUrl || "NOT SET", 31)
        var rows = teletextHeader("500", "SERVER ROOM", "#d60000")
        rows.push(teletextLine("  [====]  [====]  [====]  TATER RACK", "#00ffff"))
        rows.push(teletextLine("  |    |  |    |  |    |  HUMMING", "#ffffff"))
        rows.push(teletextLine("  [====]  [====]  [====]  " + (status.configured ? "ONLINE" : "PAIR ME"), status.configured ? "#00ff00" : "#ff3030"))
        teletextBox(rows, "LINK STATUS", "#ffff00")
        rows.push(teletextLine("PAIRING ....... " + (status.configured ? "READY" : "REQUIRED"), status.configured ? "#00ff00" : "#ff3030"))
        rows.push(teletextLine("URL ........... " + serverUrl, "#ffffff"))
        rows.push(teletextLine("ACTIVE ........ " + teletextActiveStreams.length + " STREAMS", "#ffffff"))
        rows.push(teletextLine("MODE .......... " + teletextClean(teletextSetting("tube_transcode_mode", "AUTO"), "AUTO"), "#00ffff"))
        rows.push(teletextLine("QUALITY ....... " + teletextClean(teletextSetting("tube_transcode_quality", "AUTO"), "AUTO"), "#00ffff"))
        rows.push(teletextLine("GUIDE START ... " + teletextShort(guideLineupMetadata.startedAt || "UNKNOWN", 24), "#ffff00"))
        return teletextAddFooter(rows)
    }

    function teletextHelpRows() {
        var rows = teletextHeader("600", "REMOTE HELP", "#0018a8")
        rows.push(teletextLine("      .----------------------.", "#ffff00"))
        rows.push(teletextLine("      |  UP  | OK |  BACK    |", "#ffffff"))
        rows.push(teletextLine("      | DOWN |HOME|  MENU    |", "#ffffff"))
        rows.push(teletextLine("      '----------------------'", "#ffff00"))
        rows.push(teletextLine("UP .......... NEXT CHANNEL", "#00ff00"))
        rows.push(teletextLine("DOWN ........ PREVIOUS CHANNEL", "#00ff00"))
        rows.push(teletextLine("BACK ........ EXIT TUBE TV", "#ffffff"))
        rows.push(teletextLine("OK .......... TUNE CURRENT CHANNEL", "#ffffff"))
        rows.push(teletextLine("LEFT/RIGHT .. DISABLED IN TV MODE", "#ffff00"))
        rows.push(teletextLine("TEXT PAGES ARE PASSIVE BROADCASTS", "#00ffff"))
        return teletextAddFooter(rows)
    }

    function teletextSubtitleRows() {
        var rows = teletextHeader("888", "SUBTITLE SERVICE", "#0018a8")
        rows.push(teletextLine("   .--------------------------------.", "#ffff00"))
        rows.push(teletextLine("   | [STATIC CRACKLES]              |", "#ffffff"))
        rows.push(teletextLine("   | [A TAPE WHIRS IN THE DISTANCE] |", "#ffffff"))
        rows.push(teletextLine("   | [REMOTE BUTTON CLICKS]         |", "#ffffff"))
        rows.push(teletextLine("   '--------------------------------'", "#ffff00"))
        rows.push(teletextLine("888 WAS OFTEN A SUBTITLE PAGE", "#00ffff"))
        rows.push(teletextLine("TATER TEXT HONORS THE OLD SIGNAL", "#00ff00"))
        rows.push(teletextLine("NO ACTUAL SUBTITLES ARE BROADCAST", "#ffff00"))
        return teletextAddFooter(rows)
    }

    function teletextRows() {
        if (teletextPage === "101")
            return teletextStatusRows()
        if (teletextPage === "200")
            return teletextGuideRows()
        if (teletextPage === "300")
            return teletextSystemRows()
        if (teletextPage === "400")
            return teletextNowPlayingRows()
        if (teletextPage === "500")
            return teletextServerRows()
        if (teletextPage === "600")
            return teletextHelpRows()
        if (teletextPage === "888")
            return teletextSubtitleRows()
        return teletextIndexRows()
    }

    function asList(value) {
        if (!value)
            return []
        if (Array.isArray(value))
            return value
        if (typeof value.length === "number") {
            var list = []
            for (var i = 0; i < value.length; i++)
                list.push(value[i])
            return list
        }
        if (typeof value === "object") {
            var keys = Object.keys(value).filter(function(key) {
                return /^\d+$/.test(key)
            }).sort(function(left, right) {
                return parseInt(left) - parseInt(right)
            })
            if (keys.length > 0) {
                var mapped = []
                for (var k = 0; k < keys.length; k++)
                    mapped.push(value[keys[k]])
                return mapped
            }
        }
        return []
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

    function plannedStreamInfo(playbackUrl, item) {
        if (isInterstitialItem(item)) {
            if (item.kind === "tater_bumper")
                return "TATER BUMPER | DIRECT PLAY"
            return item.kind === "bumper"
                ? "SERVER BUMPER | DIRECT PLAY"
                : "SERVER SPOT | DIRECT PLAY"
        }
        if (queryValue(playbackUrl, "transcode") === "0")
            return "SERVER STREAM | DIRECT PLAY"

        var profile = profileLabel(queryValue(playbackUrl, "profile"))
        var parts = ["SERVER TRANSCODE", "HW AUTO"]
        if (profile !== "")
            parts.push(profile)
        return parts.join(" | ")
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
        if (!currentStreamUsesServer || !streamStarted || tuningStaticVisible
                || noSignalVisible || leaving || !mpvController.running)
            return
        usenetBackend.load_active_streams()
    }

    function refreshServerLineup() {
        if (refreshingServerLineup || leaving) return
        lineupRefreshTimer.stop()
        refreshingServerLineup = true
        usenetBackend.load_tube_tv_lineup()
    }

    function scheduleRefresh(delayMs) {
        lineupRefreshTimer.interval = Math.max(1000, Math.round(delayMs))
        lineupRefreshTimer.restart()
    }

    function scheduleWindowRefresh(rows) {
        // Short clips can exhaust the four-program server window in minutes.
        // Refresh before the shortest window ends, even while viewing TaterText.
        var now = timelineNowMs()
        var delay = 240000
        for (var i = 0; i < rows.length; i++) {
            var schedule = rows[i].schedule || []
            if (!schedule.length) continue
            var remaining = startedAtMs + Number(schedule[schedule.length - 1].end) * 1000 - now
            if (isFinite(remaining))
                delay = Math.min(delay, Math.max(15000, remaining - 30000))
        }
        scheduleRefresh(delay)
    }

    function channelIndex(number) {
        for (var i = 0; i < channels.length; i++)
            if (String(channels[i].number) === number) return i
        return -1
    }

    function applyServerLineup(rows, metadata) {
        var oldNumber = String((selectedChannel() || {}).number || "")
        var previousNumber = previousIndex >= 0 ? String(channels[previousIndex].number) : ""
        var realChannels = asList(rows)
        var sameGuide = startedAtMs === Number(metadata.startedAtMs)
        guideLineupMetadata = metadata
        guideServerClockOffsetMs = Number(metadata.serverClockOffsetMs || 0)
        startedAtMs = Number(metadata.startedAtMs)
        guideDisplayChannels = realChannels
        channels = serviceChannels(realChannels)
        loading = false
        scheduleWindowRefresh(realChannels)

        currentIndex = channelIndex(oldNumber)
        previousIndex = channelIndex(previousNumber)
        if (!channels.length) {
            showLineupError("NO CHANNELS AVAILABLE")
            return
        }
        if (currentIndex < 0) {
            tuneIndex(startupChannelIndex(realChannels), false)
            return
        }
        if (!sameGuide)
            playbackFloorMs = 0
        // Service pages redraw from guideDisplayChannels without retuning.
        if (!tuneTimer.running && (waitingForLineup || streamStarted))
            requestSelectedStream(true)
    }

    function selectedChannel() {
        if (currentIndex < 0 || currentIndex >= channels.length)
            return null
        return channels[currentIndex]
    }

    function findScheduleItem(channel, nowMs) {
        if (!channel || !channel.schedule)
            return null
        var elapsed = (nowMs === undefined ? timelineNowMs() : nowMs) - startedAtMs
        var schedule = channel.schedule
        for (var i = 0; i < schedule.length; i++) {
            var item = schedule[i]
            var start = Math.round(item.start * 1000)
            if (elapsed >= start && elapsed < Math.round(item.end * 1000)) {
                return {
                    item: item,
                    index: i,
                    offset: Number(item.mediaOffset || 0) + (elapsed - start) / 1000
                }
            }
        }
        // A player window is a slice of an absolute timeline, never a loop.
        return null
    }

    function urlWithStartOffset(url, offset) {
        if (!url || offset <= 0.5)
            return url
        var hashIndex = url.indexOf("#")
        var base = hashIndex >= 0 ? url.slice(0, hashIndex) : url
        var hash = hashIndex >= 0 ? url.slice(hashIndex) : ""
        var separator = base.indexOf("?") >= 0 ? "&" : "?"
        return base + separator + "start=" + encodeURIComponent(offset.toFixed(3)) + hash
    }

    function showStaticForChannel(channel) {
        scheduleAdvanceTimer.stop()
        transitionBlankVisible = true
        guideChannelVisible = false
        teletextVisible = false
        tuningStaticVisible = false
        noSignalVisible = false
        streamStarted = false
        showChannelLabelAfterTransition = true
        statusText = channelLabel(channel)

        if (mpvController.running) {
            mpvController.sendScriptMessage("240mp-ota-tune-transition", statusText)
        }
    }

    function showLineupError(message) {
        scheduleAdvanceTimer.stop()
        tuneTimer.stop()
        streamStarted = false
        currentStreamUsesServer = false
        guideChannelVisible = false
        teletextVisible = false
        transitionBlankVisible = false
        tuningStaticVisible = false
        showChannelLabelAfterTransition = false
        noSignalVisible = true
        statusText = message
        if (mpvController.running) {
            stoppingForTune = true
            mpvController.stop()
        }
    }

    function requestSelectedStream(fromRefresh) {
        tuneTimer.stop()
        if (loading || leaving || !channels.length) return

        var channel = selectedChannel()
        if (isGuideChannel(channel)) {
            showGuideChannel()
            return
        }
        if (isTeletextChannel(channel)) {
            showTeletextChannel(channel)
            return
        }

        var resolved = findScheduleItem(channel, Math.max(timelineNowMs(), playbackFloorMs))
        if (resolved && String(resolved.item.kind).toLowerCase() === "tater_bumper" &&
                !TaterBumpers.enabledByDefault(appCore.get_setting("", "tater_bumpers_live_tv"))) {
            // Honor Retro's bumper preference without recursing or wrapping.
            var i = resolved.index
            while (i < channel.schedule.length && String(channel.schedule[i].kind).toLowerCase() === "tater_bumper")
                i++
            playbackFloorMs = startedAtMs + Math.round(channel.schedule[i - 1].end * 1000)
            resolved = findScheduleItem(channel, playbackFloorMs)
        }
        if (!resolved) {
            waitingForLineup = true
            showLineupError("WAITING FOR TUBE TV SCHEDULE")
            if (fromRefresh) scheduleRefresh(15000)
            else refreshServerLineup()
            return
        }

        waitingForLineup = false
        var item = resolved.item
        var url = isInterstitialItem(item) ? item.url : item.streamUrl
        if (!url) {
            showLineupError("TV CHANNEL EMPTY")
            return
        }
        var slotStart = startedAtMs + Math.round(item.start * 1000)
        var continuing = fromRefresh && streamStarted && slotStart === playingStartMs && url === playingUrl
        playingStartMs = slotStart
        playingEndMs = startedAtMs + Math.round(item.end * 1000)
        playingUrl = url
        // A refreshed window can renumber every row. Keep an unchanged stream
        // running, but always recalculate its end against the server clock.
        scheduleAdvanceTimer.interval = Math.max(1, Math.ceil(playingEndMs - timelineNowMs()))
        scheduleAdvanceTimer.restart()
        if (continuing) return

        transitionBlankVisible = true
        if (String(item.kind || "").toLowerCase() === "tater_bumper")
            TaterBumpers.recordScheduled(appCore, item, "server-live-tv")
        statusText = channelLabel(channel)
        var offset = resolved.offset
        if (!isInterstitialItem(item) && usenetBackend.uses_server_seek()) {
            url = urlWithStartOffset(url, offset)
            offset = 0
        }
        launchPlayback(url, offset, statusText, item)
    }

    function showGuideChannel() {
        scheduleAdvanceTimer.stop()
        transitionBlankVisible = false
        showChannelLabelAfterTransition = false
        tuningStaticVisible = false
        noSignalVisible = false
        streamStarted = false
        currentStreamUsesServer = false
        statusText = channelLabel(selectedChannel())
        if (mpvController.running) {
            stoppingForTune = true
            mpvController.stop()
        }
        guideChannelVisible = true
        teletextVisible = false
        guideNowMs = Date.now()
    }

    function showTeletextChannel(channel) {
        scheduleAdvanceTimer.stop()
        transitionBlankVisible = false
        showChannelLabelAfterTransition = false
        tuningStaticVisible = false
        noSignalVisible = false
        streamStarted = false
        currentStreamUsesServer = false
        guideChannelVisible = false
        teletextPage = String(channel.teletextPage || "100")
        teletextTitle = String(channel.title || "TATERTEXT")
        statusText = channelLabel(channel)
        if (mpvController.running) {
            stoppingForTune = true
            mpvController.stop()
        }
        teletextVisible = true
        teletextRefreshData()
    }

    function launchPlayback(url, offset, label, item) {
        streamStarted = true
        stoppingForTune = false
        noSignalVisible = false
        var playbackUrl = usenetBackend.playback_url(url, Math.round(root.sw), Math.round(root.sh))
        currentStreamUsesServer = true
        updateStreamOverlayInfo(plannedStreamInfo(playbackUrl, item))
        var oscMode = showChannelLabelAfterTransition ? "ota-tune" : "ota-quiet"
        var channel = selectedChannel()
        mpvController.setViewingContext(
            isInterstitialItem(item)
                ? ({ suppress_viewing_event: true })
                : ({
                    source: "the_tube",
                    media_id: item.playStateId || item.ratingKey || item.key ||
                              item.guid || "",
                    media_type: item.mediaType || item.type || item.kind || "video",
                    title: item.title || label || statusText || "THE TUBE",
                    series_title: item.seriesTitle || "",
                    season: item.season || 0,
                    episode: item.episode || 0,
                    module_id: tubeModuleId,
                    channel_number: channel ? (channel.number || "") : "",
                    channel_name: channel ? (channel.title || "") : ""
                }))
        mpvController.loadAndPlay(playbackUrl, offset || 0.0, 0, -1, [], false, -1, 0.0,
                                  "", false, oscMode, false, label || statusText)
    }

    function playNextScheduleItem() {
        if (leaving || !streamStarted) return
        scheduleAdvanceTimer.stop()
        // EOF can arrive just before a boundary. Never replay that same slot.
        // A late handoff instead seeks into the live item on the server clock.
        playbackFloorMs = playingEndMs
        transitionBlankVisible = true
        showChannelLabelAfterTransition = false
        streamStarted = false
        requestSelectedStream()
    }

    function tuneIndex(index, immediate) {
        if (loading || channels.length === 0)
            return
        if (index < 0)
            index = channels.length - 1
        if (index >= channels.length)
            index = 0
        if (currentIndex >= 0 && currentIndex !== index)
            previousIndex = currentIndex

        currentIndex = index
        waitingForLineup = false
        playbackFloorMs = 0
        showStaticForChannel(channels[currentIndex])
        if (immediate)
            requestSelectedStream()
        else
            tuneTimer.restart()
    }

    function tuneRelative(delta, immediate) {
        tuneIndex(currentIndex + delta, immediate)
    }

    function tuneNow() {
        if (loading || transitionBlankVisible || !tuningStaticVisible)
            return
        tuneTimer.stop()
        requestSelectedStream()
    }

    function tuneLastChannel() {
        if (previousIndex < 0 || previousIndex >= channels.length)
            return
        tuneIndex(previousIndex, false)
    }

    function exitTvMode() {
        leaving = true
        lineupRefreshTimer.stop()
        tuneTimer.stop()
        scheduleAdvanceTimer.stop()
        if (mpvController.running)
            mpvController.stop()
        goBack()
    }

    Keys.onPressed: function(event) {
        if (event.key === Qt.Key_Escape || event.key === Qt.Key_Backspace || event.key === Qt.Key_Back) {
            exitTvMode()
            event.accepted = true
        } else if (loading) {
            event.accepted = true
        } else if (event.key === Qt.Key_Up) {
            tuneRelative(1, false)
            event.accepted = true
        } else if (event.key === Qt.Key_Down) {
            tuneRelative(-1, false)
            event.accepted = true
        } else if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) {
            event.accepted = true
        } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
            tuneNow()
            event.accepted = true
        } else if (event.key === Qt.Key_Menu) {
            mpvController.sendKey("MENU")
            event.accepted = true
        }
    }

    Timer {
        id: tuneTimer
        interval: tvRoot.tuneDelayMs
        repeat: false
        onTriggered: tvRoot.requestSelectedStream()
    }

    Timer {
        id: scheduleAdvanceTimer
        repeat: false
        onTriggered: {
            if (tvRoot.leaving)
                return
            tvRoot.playNextScheduleItem()
        }
    }

    Timer {
        id: streamInfoPollTimer
        interval: 3000
        repeat: true
        running: tvRoot.currentStreamUsesServer && tvRoot.streamStarted
                 && !tvRoot.tuningStaticVisible && !tvRoot.noSignalVisible
                 && !tvRoot.leaving
        onTriggered: tvRoot.refreshActiveStreamInfo()
    }

    Timer {
        id: lineupRefreshTimer
        repeat: false
        onTriggered: tvRoot.refreshServerLineup()
    }

    Timer {
        id: guideClockTimer
        interval: 100
        repeat: true
        running: tvRoot.guideChannelVisible && !tvRoot.leaving
        onTriggered: tvRoot.guideNowMs = Date.now()
    }

    Timer {
        id: teletextRefreshTimer
        interval: 1000
        repeat: true
        running: tvRoot.teletextVisible && !tvRoot.leaving
        onTriggered: {
            tvRoot.teletextNowMs = Date.now()
            if (Math.floor(tvRoot.teletextNowMs / 1000) % 5 === 0)
                tvRoot.teletextRefreshData()
        }
    }

    Connections {
        target: usenetBackend

        function onTubeTvLineupFailed(message) {
            if (!tvRoot.refreshingServerLineup || tvRoot.leaving) return
            tvRoot.refreshingServerLineup = false
            if (tvRoot.loading || tvRoot.waitingForLineup) {
                tvRoot.loading = false
                tvRoot.showLineupError(String(message || "TV LINEUP FAILED").toUpperCase())
            }
            // Keep the usable part of the current schedule on a transient error.
            tvRoot.scheduleRefresh(15000)
        }

        function onTubeTvLineupLoaded(rows, metadata) {
            if (!tvRoot.refreshingServerLineup || tvRoot.leaving) return
            tvRoot.refreshingServerLineup = false
            tvRoot.applyServerLineup(rows || [], metadata || ({}))
        }

        function onActiveStreamsLoaded(streams) {
            var rows = tvRoot.asList(streams)
            if (tvRoot.teletextVisible)
                tvRoot.teletextActiveStreams = rows
            if (!tvRoot.currentStreamUsesServer)
                return
            if (rows.length === 0)
                return
            tvRoot.updateStreamOverlayInfo(tvRoot.streamInfoFromActiveStream(rows[0]))
        }
    }

    Connections {
        target: mpvController

        function onPositionChanged(ms) {
            if (ms > 0 && tvRoot.streamStarted)
                tvRoot.tuningStaticVisible = false
        }

        function onPlaybackFinishedNaturally(finalPositionMs, finalDurationMs) {
            // A deadline can replace the file before mpv reports the old EOF.
            if (!tvRoot.transitionBlankVisible)
                tvRoot.playNextScheduleItem()
        }

        function onPlaybackFinished(finalPositionMs, finalDurationMs) {
            if (tvRoot.stoppingForTune) {
                tvRoot.stoppingForTune = false
                return
            }
            if (!tvRoot.leaving && tvRoot.streamStarted)
                tvRoot.exitTvMode()
        }

        function onPlaybackFailed() {
            if (tvRoot.stoppingForTune) {
                tvRoot.stoppingForTune = false
                return
            }
            tvRoot.showLineupError("TUBE TV PLAYBACK FAILED")
        }

        function onScriptMessageReceived(message, arg) {
            if (message === "240mp-ota-file-loaded") {
                if (!tvRoot.streamStarted || tvRoot.leaving) return
                tvRoot.transitionBlankVisible = false
                tvRoot.tuningStaticVisible = false
                tvRoot.updateStreamOverlayInfo(tvRoot.streamInfoText)
                if (tvRoot.showChannelLabelAfterTransition) {
                    tvRoot.showChannelLabelAfterTransition = false
                    mpvController.sendScriptMessage("240mp-ota-tuned-channel", tvRoot.statusText)
                }
                tvRoot.refreshActiveStreamInfo()
                return
            }

            if (message === "240mp-ota-tune-now") {
                tvRoot.tuneNow()
                return
            }

            if (message === "240mp-ota-last-channel") {
                tvRoot.tuneLastChannel()
                return
            }

            if (message !== "240mp-ota-channel-step")
                return

            var delta = parseInt(arg)
            if (isNaN(delta) || delta === 0)
                return
            tvRoot.tuneRelative(delta, false)
        }
    }

    Component.onCompleted: {
        if (menuSoundPlayer)
            menuSoundPlayer.setContextActive("qml:tube-tv", true)
        refreshServerLineup()
    }

    Component.onDestruction: {
        if (menuSoundPlayer)
            menuSoundPlayer.setContextActive("qml:tube-tv", false)
        if (!leaving && mpvController.running)
            mpvController.stop()
    }

    StaticBackground {
        anchors.fill: parent
        themeName: root.currentTheme
        visible: tvRoot.tuningStaticVisible
        running: visible
    }

    Rectangle {
        anchors.fill: parent
        color: tvRoot.tuningStaticVisible ? "transparent" : "black"
    }

    Loader {
        anchors.fill: parent
        active: tvRoot.guideChannelVisible && !tvRoot.loading
        visible: active
        z: 4
        sourceComponent: Component {
    Rectangle {
        id: guideScreen
        anchors.fill: parent
        visible: tvRoot.guideChannelVisible && !tvRoot.loading
        color: root.surfaceColor
        z: 4

        Rectangle {
            id: guideHeader
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: root.sh * 0.19
            color: Qt.tint(root.surfaceColor,"#229993aa")
            border.color: root.primaryColor
            border.width: Math.max(1, root.sh * 0.003)

            Image {
                id: guideMascot
                source: tvRoot.guideMascotSource
                anchors.left: parent.left
                anchors.leftMargin: root.sw * 0.035
                anchors.verticalCenter: parent.verticalCenter
                width: root.sw * 0.13
                height: parent.height * 0.88
                fillMode: Image.PreserveAspectFit
                smooth: true
                mipmap: true
            }

            Text {
                anchors.left: guideMascot.right
                anchors.leftMargin: root.sw * 0.025
                anchors.verticalCenter: parent.verticalCenter
                text: "TATER GUIDE"
                color: root.primaryColor
                font.family: root.globalFont
                font.capitalization: Font.AllUppercase
                font.pixelSize: root.uiFont(0.078)
                horizontalAlignment: Text.AlignLeft
            }

            Text {
                anchors.right: parent.right
                anchors.rightMargin: root.sw * 0.045
                anchors.verticalCenter: parent.verticalCenter
                text: "CH 01"
                color: root.secondaryColor
                font.family: root.globalFont
                font.capitalization: Font.AllUppercase
                font.pixelSize: root.uiFont(0.055)
            }
        }

        Rectangle {
            id: guideColumnHeader
            anchors.top: guideHeader.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            height: root.sh * 0.072
            color: root.surfaceColor
            border.color: root.accentColor
            border.width: Math.max(1, root.sh * 0.002)

            Text {
                anchors.left: parent.left
                anchors.leftMargin: root.sw * 0.055
                anchors.verticalCenter: parent.verticalCenter
                text: "CHANNEL"
                color: root.secondaryColor
                font.family: root.globalFont
                font.pixelSize: root.uiFont(0.032)
            }

            Text {
                anchors.left: parent.left
                anchors.leftMargin: root.sw * 0.28
                anchors.verticalCenter: parent.verticalCenter
                text: "NOW SHOWING"
                color: root.secondaryColor
                font.family: root.globalFont
                font.pixelSize: root.uiFont(0.032)
            }

            Text {
                anchors.right: parent.right
                anchors.rightMargin: root.sw * 0.065
                anchors.verticalCenter: parent.verticalCenter
                text: "UP NEXT"
                color: root.secondaryColor
                font.family: root.globalFont
                font.pixelSize: root.uiFont(0.032)
            }
        }

        Item {
            id: guideViewport
            anchors.top: guideColumnHeader.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            clip: true

            Column {
                id: guideRowsColumn
                width: guideViewport.width
                readonly property int firstVisibleRow: Math.floor(tvRoot.guideScrollY() / tvRoot.guideRowPitch())
                y: -(tvRoot.guideScrollY() % tvRoot.guideRowPitch())
                spacing: Math.max(1, root.sh * 0.006)

                Repeater {
                    model: tvRoot.guideVisibleChannels(guideViewport.height, guideRowsColumn.firstVisibleRow)

                    Rectangle {
                        width: guideViewport.width
                        height: root.sh * 0.14
                        color: modelData.stripe % 2 === 0 ? Qt.tint(root.surfaceColor,"#1d9b9ba0") : root.surfaceColor
                        border.color: Qt.tint(root.surfaceColor,"#359b9ba0")
                        border.width: Math.max(1, root.sh * 0.0018)

                        property var channel: modelData.channel || ({})
                        property var resolved: tvRoot.findScheduleItem(channel, tvRoot.guideTimelineNowMs())
                        property var currentItem: resolved ? resolved.item : ({})
                        property var nextRows: tvRoot.guideNextRows(channel, resolved ? resolved.index : -1, 2)

                        Text {
                            anchors.left: parent.left
                            anchors.leftMargin: root.sw * 0.045
                            anchors.verticalCenter: parent.verticalCenter
                            width: root.sw * 0.18
                            text: "CH " + (channel.number || "--") + "\n" + String(channel.title || "").toUpperCase()
                            color: root.primaryColor
                            font.family: root.globalFont
                            font.pixelSize: root.uiFont(0.034)
                            lineHeight: 0.9
                            elide: Text.ElideRight
                            wrapMode: Text.WordWrap
                            maximumLineCount: 2
                        }

                        Column {
                            anchors.left: parent.left
                            anchors.leftMargin: root.sw * 0.28
                            anchors.right: parent.right
                            anchors.rightMargin: root.sw * 0.36
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: root.sh * 0.008

                            Text {
                                width: parent.width
                                text: tvRoot.scheduleTitle(currentItem)
                                color: root.primaryColor
                                font.family: root.globalFont
                                font.pixelSize: root.uiFont(0.04)
                                elide: Text.ElideRight
                            }

                            Text {
                                width: parent.width
                                text: tvRoot.scheduleKindLabel(currentItem) + " / " + tvRoot.formatShortDuration(currentItem.duration || 0)
                                color: root.secondaryColor
                                font.family: root.globalFont
                                font.pixelSize: root.uiFont(0.026)
                                elide: Text.ElideRight
                            }
                        }

                        Column {
                            anchors.right: parent.right
                            anchors.rightMargin: root.sw * 0.045
                            anchors.verticalCenter: parent.verticalCenter
                            width: root.sw * 0.29
                            spacing: root.sh * 0.007

                            Repeater {
                                model: nextRows

                                Text {
                                    width: parent.width
                                    text: tvRoot.scheduleTitle(modelData)
                                    color: index === 0 ? root.secondaryColor : root.tertiaryColor
                                    font.family: root.globalFont
                                    font.pixelSize: index === 0 ? root.sh * 0.032 : root.sh * 0.026
                                    elide: Text.ElideRight
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    width: guideViewport.width
                    height: root.sh * 0.22
                    color: "transparent"
                    visible: tvRoot.guideDisplayChannels.length === 0

                    Text {
                        anchors.centerIn: parent
                        text: "NO CHANNEL DATA AVAILABLE"
                        color: root.primaryColor
                        font.family: root.globalFont
                        font.pixelSize: root.uiFont(0.045)
                    }
                }
            }

        }

        Rectangle {
            anchors.fill: parent
            color: "transparent"
            border.color: "#22ffffff"
            border.width: Math.max(1, root.sh * 0.002)
        }
    }
        }
    }

    Loader {
        anchors.fill: parent
        active: tvRoot.teletextVisible && !tvRoot.loading
        visible: active
        z: 4
        sourceComponent: Component {
    Rectangle {
        id: teletextScreen
        anchors.fill: parent
        visible: tvRoot.teletextVisible && !tvRoot.loading
        color: "#000000"
        z: 4

        Rectangle {
            id: teletextTopBar
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: root.sh * 0.105
            color: "#0018a8"

            Text {
                anchors.left: parent.left
                anchors.leftMargin: root.sw * 0.035
                anchors.verticalCenter: parent.verticalCenter
                text: "P" + tvRoot.teletextPage
                color: "#ffff00"
                font.family: tvRoot.teletextFont
                font.bold: true
                font.pixelSize: root.uiFont(0.055)
            }

            Text {
                anchors.centerIn: parent
                text: "TATERTEXT"
                color: "#ffffff"
                font.family: tvRoot.teletextFont
                font.bold: true
                font.pixelSize: root.uiFont(0.062)
            }

            Text {
                anchors.right: parent.right
                anchors.rightMargin: root.sw * 0.035
                anchors.verticalCenter: parent.verticalCenter
                text: tvRoot.teletextClock()
                color: "#00ffff"
                font.family: tvRoot.teletextFont
                font.bold: true
                font.pixelSize: root.uiFont(0.047)
            }
        }

        Rectangle {
            id: teletextSubBar
            anchors.top: teletextTopBar.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            height: root.sh * 0.06
            color: "#000000"
            border.color: "#ffffff"
            border.width: Math.max(1, root.sh * 0.002)

            Text {
                anchors.left: parent.left
                anchors.leftMargin: root.sw * 0.04
                anchors.verticalCenter: parent.verticalCenter
                text: "CH " + (tvRoot.selectedChannel() ? tvRoot.selectedChannel().number : "---") + "  " + tvRoot.teletextTitle
                color: "#00ff00"
                font.family: tvRoot.teletextFont
                font.bold: true
                font.pixelSize: root.uiFont(0.034)
                elide: Text.ElideRight
                width: parent.width * 0.7
            }

            Text {
                anchors.right: parent.right
                anchors.rightMargin: root.sw * 0.04
                anchors.verticalCenter: parent.verticalCenter
                text: tvRoot.teletextDate()
                color: "#ffff00"
                font.family: tvRoot.teletextFont
                font.bold: true
                font.pixelSize: root.uiFont(0.034)
            }
        }

        Item {
            id: teletextBody
            anchors.top: teletextSubBar.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: teletextFastBar.top
            anchors.margins: root.sw * 0.026
            clip: true

            Column {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                spacing: Math.max(1, root.sh * 0.003)

                Repeater {
                    model: tvRoot.teletextRows()

                    Rectangle {
                        width: parent.width
                        height: root.sh * 0.029
                        color: modelData.bg || "transparent"

                        Text {
                            anchors.left: parent.left
                            anchors.leftMargin: root.sw * 0.025
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - root.sw * 0.05
                            text: modelData.text || ""
                            color: modelData.color || "#ffffff"
                            font.family: tvRoot.teletextFont
                            font.bold: true
                            font.pixelSize: root.uiFont(0.023)
                            elide: Text.ElideRight
                            horizontalAlignment: Text.AlignLeft
                        }
                    }
                }
            }
        }

        Row {
            id: teletextFastBar
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: root.sh * 0.075

            Repeater {
                model: [
                    { label: "NEWS", color: "#d60000" },
                    { label: "STATUS", color: "#00a800" },
                    { label: "GUIDE", color: "#d6d600" },
                    { label: "SERVER", color: "#0039d8" }
                ]

                Rectangle {
                    width: teletextFastBar.width / 4
                    height: teletextFastBar.height
                    color: modelData.color

                    Text {
                        anchors.centerIn: parent
                        text: modelData.label
                        color: modelData.label === "GUIDE" ? "#000000" : "#ffffff"
                        font.family: tvRoot.teletextFont
                        font.bold: true
                        font.pixelSize: root.uiFont(0.032)
                    }
                }
            }
        }

        Rectangle {
            anchors.fill: parent
            color: "transparent"
            border.color: "#444444"
            border.width: Math.max(1, root.sh * 0.002)
        }
    }

        }
    }

    NoSignalScreen {
        anchors.fill: parent
        visible: tvRoot.noSignalVisible
        inputLabel: "VIDEO"
        message: "NO SIGNAL"
        detail: tvRoot.statusText
        z: 4
    }

    Text {
        visible: tvRoot.loading
        text: tvRoot.statusText
        color: root.primaryColor
        font.family: root.globalFont
        font.capitalization: Font.AllUppercase
        anchors.centerIn: parent
        horizontalAlignment: Text.AlignHCenter
        width: root.sw * 0.78
        wrapMode: Text.WordWrap
        font.pixelSize: root.uiFont(0.045)
        z: 6
    }

    Rectangle {
        visible: tvRoot.showChannelLabelAfterTransition && !tvRoot.loading
        z: 5
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.topMargin: root.sh * 0.09
        anchors.rightMargin: root.sw * 0.07
        width: Math.min(root.sw * 0.66,
                        Math.max(channelText.implicitWidth + root.sw * 0.04,
                                 root.sw * 0.18))
        height: root.sh * 0.085
        color: "#60000000"
        border.color: root.primaryColor
        border.width: Math.max(1, root.sh * 0.004)

        Text {
            id: channelText
            anchors.centerIn: parent
            width: parent.width - root.sw * 0.025
            text: tvRoot.statusText
            color: root.primaryColor
            font.family: root.globalFont
            font.capitalization: Font.AllUppercase
            font.pixelSize: root.uiFont(0.055)
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
        }
    }
}

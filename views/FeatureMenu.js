.pragma library

// Keep option IDs, defaults, actions and dynamic choices in the module manifests.
// Only the player menu groups them into tasks. Web setup keeps its original schema.
function isOn(value, fallback) {
    if (value === undefined || value === null || value === "") value = fallback
    return value === true || value === 1 || /^(on|true|1)$/i.test(String(value))
}

function row(key, label, type, hint, value) {
    return {key: key, label: label, type: type || "page", hint: hint || "", value: value || ""}
}

function settings(id, schema, config, page, paired, handheld, steam) {
    var all = {}
    var rows = []
    for (var i = 0; i < schema.length; ++i) {
        var entry = schema[i]
        if (!entry.requires_auth || paired) all[entry.key] = entry
    }
    function add(key, title, hint) {
        if (all[key]) rows.push(Object.assign({}, all[key], {
            label: title || all[key].label, hint: hint || ""
        }))
    }
    function more(title, hint) {
        rows.push(row("advanced", title || "More options", "page", hint))
    }
    function connection() {
        if (!paired) rows.push(row("pair", "Pair server", "page",
                      "Use your server address and a six-digit code."))
    }
    var advanced = page === "advanced"
    if (!advanced) {
        add("enabled", "Enabled", "Show this feature on the home menu.")
        if (all.enabled && !isOn(config.enabled, all.enabled.default)) return rows
    }

    switch (id) {
    case "com.240mp.retro":
        if (!advanced) {
            connection()
            if (paired) {
                add("game_sync", "Sync saves", "Share game saves with other players paired to this server.")
                add("refresh_game_cache", "Refresh games")
            }
            more("More options", "Download limit, controller backups and emulator settings.")
        } else {
            add("rom_cache_limit", "Download limit", "Auto uses up to half the drive, capped at 128 GB.")
            if (paired) {
                add("backup_game_controller", "Back up controls", "Save this player's controller layout on the server.")
                add("restore_game_controller", "Restore controls", "Restore this player's saved layout, then restart Tater.")
            }
            add("keep_directory_structure", "Keep folders")
            add("ports_path", "Port engines")
            if (!handheld && !steam) {
                add("core_install_status", "Emulators")
                add("install_game_cores", "Update emulators")
            }
        }
        break
    case "com.240mp.usenet":
        if (!advanced) {
            connection()
            if (config.tube_transcode_mode !== "Off") add("tube_transcode_quality", "Video quality")
            more("More options", "Greetings, playback and browsing preferences.")
        } else {
            add("tater_picks_narration", "Picks welcome")
            add("tater_boot_greeting", "Startup greeting")
            add("tube_transcode_mode", "Transcoding", "Let your server convert video for this screen.")
            add("browse_limit", "Items per page")
            add("stream_timeout", "Timeout (seconds)")
        }
        break
    case "com.240mp.audio_tapes":
        connection()
        break
    case "com.240mp.youtube_playlist":
        if (!advanced) {
            connection()
            add("playback_quality", "Video quality", "Manage playlists in Library → YouTube on Tater Tube Server.")
            add("autoplay_next", "Autoplay next")
            more("TV settings", "Auto channels and commercials.")
        } else {
            add("public_access_auto_channels", "Auto channels")
            add("tv_mode_commercials", "Commercials")
            if (isOn(config.tv_mode_commercials, "ON"))
                add("public_access_commercial_categories", "Commercial categories")
        }
        break
    case "com.240mp.moonlight":
        if (!advanced) {
            add("sunshine_host", "PC address", "Enter the address of your PC, then open PC Link to pair.")
            add("resolution", "Resolution")
            more("More options", "Streaming quality, app list and pairing.")
        } else {
            add("fps", "Frame rate")
            add("bitrate", "Bitrate")
            add("codec")
            add("renderer")
            add("refresh_app_cache", "Refresh PC apps")
            add("forget_pairing", "Reset PC pairing")
        }
        break
    default:
        for (var j = 0; j < schema.length; ++j)
            if (schema[j].key !== "enabled") add(schema[j].key)
    }
    return rows
}

local LEVEL_KEYS = {
    "lavfi.astats.Overall.RMS_level",
    "lavfi.astats.Overall.Peak_level",
    "lavfi.astats.1.RMS_level",
    "lavfi.astats.1.Peak_level",
    "lavfi.astats.2.RMS_level",
    "lavfi.astats.2.Peak_level",
}
local UPDATE_INTERVAL = 0.08
local last_level = -1

local function clamp(value, min_value, max_value)
    if value < min_value then return min_value end
    if value > max_value then return max_value end
    return value
end

local function db_to_level(db)
    if not db then return 0 end

    local normalized = clamp((db + 60.0) / 52.0, 0.0, 1.0)
    return math.pow(normalized, 0.62)
end

local function read_level_db()
    -- mpv 0.35 can crash when traversing af-metadata sub-properties. Fetch
    -- the supported metadata map once and read its string values in Lua.
    local metadata = mp.get_property_native("af-metadata/240mp_vu", {})
    if type(metadata) ~= "table" then return nil end
    for _, key in ipairs(LEVEL_KEYS) do
        local value = tonumber(metadata[key])
        if value then
            return value
        end
    end
    return nil
end

mp.add_periodic_timer(UPDATE_INTERVAL, function()
    local db = read_level_db()
    local level = db_to_level(db)

    if math.abs(level - last_level) < 0.015 then return end
    last_level = level

    mp.commandv("script-message", "240mp-audio-level", string.format("%.3f", level))
end)

mp.register_event("end-file", function()
    mp.commandv("script-message", "240mp-audio-level", "0.000")
end)

local BANDS = 14
local UPDATE_INTERVAL = 0.08
-- Filter metadata describes decoded audio ahead of the output clock. Delay
-- the readings by mpv's software buffer without shrinking the audio buffers.
-- The LED update timer accounts for most of the remaining device latency.
local buffer = mp.get_property_number("options/audio-buffer", 0.2)
local delay_samples = math.floor(math.min(buffer, 0.4) / UPDATE_INTERVAL + 0.5)
local readings = {}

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

local function read_meter()
    -- mpv 0.35 can crash when traversing af-metadata sub-properties.
    local metadata = mp.get_property_native("af-metadata/240mp_vu", {})
    if type(metadata) ~= "table" then metadata = {} end
    local function rms(channel)
        local db = tonumber(metadata["lavfi.astats." .. channel .. ".RMS_level"])
        return db and db > -100 and db < 100 and db or -100
    end
    -- The LED response follows the stereo power, independent of the spectrum.
    local db = 10 * math.log((10^(rms(1)/10) + 10^(rms(2)/10)) / 2) / math.log(10)
    local bands = {}
    for i = 1, BANDS do
        -- Allow for crossover loss and the lower energy of high frequencies.
        local level = clamp((rms(i + 2) + 58 + (i - 1) * 0.6) / 51, 0, 1)
        bands[i] = math.floor(100 * level + 0.5)
    end
    return {level = db_to_level(db), spectrum = table.concat(bands, ",")}
end

mp.add_periodic_timer(UPDATE_INTERVAL, function()
    if mp.get_property_native("core-idle") or mp.get_property_native("pause") then
        readings = {}
        return
    end
    readings[#readings + 1] = read_meter()
    if #readings <= delay_samples then return end
    local frame = table.remove(readings, 1)

    -- Keep sending samples even during sustained notes. The lighting controller
    -- can then distinguish steady music from a stalled player.
    mp.commandv("script-message", "240mp-audio-level", string.format("%.3f", frame.level))
    mp.commandv("script-message", "240mp-audio-bands", frame.spectrum)
end)

local function reset_meter()
    readings = {}
    mp.commandv("script-message", "240mp-audio-bands", "")
end
mp.register_event("seek", reset_meter)
mp.register_event("end-file", function()
    reset_meter()
    mp.commandv("script-message", "240mp-audio-level", "0.000")
end)

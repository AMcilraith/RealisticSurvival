local Config = require("config")
local ItemPatcher = require("item_patcher")

print("[RealisticCraft Lite] Safe TOML item patcher loading...\n")

local okLoad, configOrErr = pcall(Config.load)
if not okLoad then
    print("[RealisticCraft Lite] FATAL: config load failed: " .. tostring(configOrErr) .. "\n")
    return
end

local config = configOrErr
local itemCount = (config.items and #config.items) or 0
if itemCount == 0 then
    print("[RealisticCraft Lite] No ItemOverrides active; patcher idle.\n")
    return
end

print(string.format("[RealisticCraft Lite] %d ItemOverride(s) queued.\n", itemCount))

local function applyPass(reason)
    local ok, result = pcall(function()
        local found, changed = ItemPatcher.applyAll(config)
        return { found = found or 0, changed = changed or 0 }
    end)
    if not ok then
        print("[RealisticCraft Lite] " .. reason .. " ERROR: " .. tostring(result) .. "\n")
        return 0
    end
    if (result.changed or 0) > 0 or reason == "Initial" then
        print(string.format(
            "[RealisticCraft Lite] %s: touched %d item type(s), updated %d.\n",
            reason,
            result.found,
            result.changed
        ))
    end
    return result.found or 0
end

-- Delay until after LoadMap / SDF so cooked ItemTypes are resident.
-- One-shot + short warmup only (no infinite LoopAsync): iterating TunableData
-- while GA_Consume runs was correlated with medkit hangs.
ExecuteWithDelay(8000, function()
    applyPass("Initial")
end)

local passes = 0
local interval = config.apply_interval_ms or 5000
local maxPasses = math.min(config.warmup_passes or 12, 12)
LoopAsync(interval, function()
    passes = passes + 1
    local found = applyPass("Warmup " .. tostring(passes))
    -- UE4SS LoopAsync: return true removes the loop.
    if found >= itemCount or passes >= maxPasses then
        return true
    end
    return false
end)

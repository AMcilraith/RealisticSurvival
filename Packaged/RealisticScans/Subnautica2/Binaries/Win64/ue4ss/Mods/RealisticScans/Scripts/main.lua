local Config = require("config")
local ScanPatcher = require("scan_patcher")
local ScanHooks = require("scan_hooks")

local config = Config.load()

ScanHooks.install(config, ScanPatcher)

local overrideCount = 0
for _ in pairs(config.byId) do
    overrideCount = overrideCount + 1
end

local initialCount = ScanPatcher.patchAll(config)
print(string.format(
    "[RealisticScans] Initial patch pass applied %d scan data asset(s) from %d configured override(s).\n",
    initialCount,
    overrideCount))

-- Catch scan data assets that load after mod startup.
-- Must run on the game thread: LoopAsync is async and UObject calls race → nullptr errors.
-- LoopInGameThreadWithDelay does NOT stop when the callback returns true; it only
-- stops via CancelDelayedAction. Returning true used to leave FindAllOf("UWEScanData")
-- running forever every 5s (multi-second hitch).
local warmupPasses = 0
local warmupDone = false
local function warmupTick()
    if warmupDone then
        return true
    end
    warmupPasses = warmupPasses + 1
    local ok, err = pcall(ScanPatcher.patchAll, config)
    if not ok then
        print("[RealisticScans] warmup patch error: " .. tostring(err) .. "\n")
    end
    if warmupPasses >= 6 then
        warmupDone = true
        print("[RealisticScans] Warmup finished after " .. tostring(warmupPasses) .. " pass(es).\n")
        return true
    end
    return false
end

if type(LoopInGameThreadWithDelay) == "function" then
    local loopHandle
    loopHandle = LoopInGameThreadWithDelay(5000, function()
        if warmupTick() and type(CancelDelayedAction) == "function" then
            CancelDelayedAction(loopHandle)
        end
    end)
elseif type(ExecuteInGameThreadWithDelay) == "function" then
    local function schedule()
        ExecuteInGameThreadWithDelay(5000, function()
            if not warmupTick() then
                schedule()
            end
        end)
    end
    schedule()
else
    LoopAsync(5000, function()
        local done = false
        if type(ExecuteInGameThread) == "function" then
            ExecuteInGameThread(function()
                done = warmupTick()
            end)
        else
            done = warmupTick()
        end
        return done
    end)
end

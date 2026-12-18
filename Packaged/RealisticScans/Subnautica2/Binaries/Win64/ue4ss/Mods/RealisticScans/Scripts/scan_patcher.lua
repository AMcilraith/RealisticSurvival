local ScanPatcher = {}

local patched = {}
local patchedAddrs = {}
local originals = {}

local function log(config, msg)
    if config and config.debug then
        print("[RealisticScans] " .. msg .. "\n")
    end
end

local function isValid(obj)
    if obj == nil then
        return false
    end
    local ok, valid = pcall(function()
        return obj:IsValid()
    end)
    return ok and valid == true
end

local function getAddr(obj)
    if not isValid(obj) then
        return nil
    end
    local ok, addr = pcall(function()
        return obj:GetAddress()
    end)
    return ok and addr or nil
end

local function getObjectKey(scanData)
    if not isValid(scanData) then
        return nil
    end
    local ok, fullName = pcall(function()
        return scanData:GetFullName()
    end)
    if ok and type(fullName) == "string" and fullName ~= "" then
        return fullName
    end
    return nil
end

--- Prefer UE4SS-safe name APIs. Avoid :GetName() — it uses the Call metamethod and
--- throws "UObject instance is nullptr" (and races badly from LoopAsync).
local function objectShortName(scanData)
    if not isValid(scanData) then
        return nil
    end

    local okF, fname = pcall(function()
        return scanData:GetFName()
    end)
    if okF and fname ~= nil then
        local okS, name = pcall(function()
            return fname:ToString()
        end)
        if okS and type(name) == "string" and name ~= "" and name ~= "None" then
            return name
        end
    end

    local okFull, fullName = pcall(function()
        return scanData:GetFullName()
    end)
    if okFull and type(fullName) == "string" and fullName ~= "" then
        -- "UWEScanData /Game/Path/DA_Foo_ScanData.DA_Foo_ScanData"
        local short = fullName:match("([^%s./]+)$")
        if short and short ~= "" then
            return short
        end
    end
    return nil
end

function ScanPatcher.extractId(scanData)
    local name = objectShortName(scanData)
    if not name then
        return nil
    end
    -- Some UE scan-data UObject names can have trailing suffixes (e.g. "_C")
    -- after the "_ScanData<digits>" portion. Avoid anchoring at end so we
    -- still extract the expected TOML "id".
    local id = name:match("^DA_(.+)_ScanData%d*")
    if id then
        return id
    end
    return name
end

function ScanPatcher.extractAssetPath(scanData)
    if not isValid(scanData) then
        return nil
    end
    local ok, fullName = pcall(function()
        return scanData:GetFullName()
    end)
    if not ok or type(fullName) ~= "string" then
        return nil
    end
    local path = fullName:match("(/Game/[^%s]+)")
    return path
end

local function storeOriginal(scanData, key)
    if originals[key] then
        return originals[key]
    end
    originals[key] = {
        ScanDuration = scanData.ScanDuration,
        NumRequired = scanData.NumRequired,
    }
    return originals[key]
end

local function resolveOverride(config, scanData)
    local assetPath = ScanPatcher.extractAssetPath(scanData)
    if assetPath and config.byAsset[assetPath] then
        return config.byAsset[assetPath]
    end

    local id = ScanPatcher.extractId(scanData)
    if id and config.byId[id] then
        return config.byId[id]
    end

    return nil
end

local function applyValues(scanData, override, original)
    if override.scan_duration then
        scanData.ScanDuration = override.scan_duration
    elseif override.scan_duration_multiplier and original.ScanDuration then
        scanData.ScanDuration = original.ScanDuration * override.scan_duration_multiplier
    end

    if override.num_required then
        scanData.NumRequired = math.floor(override.num_required)
    elseif override.num_required_multiplier and original.NumRequired then
        scanData.NumRequired = math.max(1, math.floor(original.NumRequired * override.num_required_multiplier + 0.5))
    end
end

function ScanPatcher.apply(config, scanData)
    if not isValid(scanData) then
        return false
    end

    local addr = getAddr(scanData)
    if addr and patchedAddrs[addr] then
        return false
    end

    local override = resolveOverride(config, scanData)
    if not override then
        return false
    end

    local key = getObjectKey(scanData)
    if not key then
        return false
    end

    local original = storeOriginal(scanData, key)
    applyValues(scanData, override, original)
    patched[key] = true
    if addr then
        patchedAddrs[addr] = true
    end

    log(config, string.format(
        "Patched %s -> duration=%.2f, required=%d",
        ScanPatcher.extractId(scanData) or key,
        scanData.ScanDuration,
        scanData.NumRequired
    ))
    return true
end

function ScanPatcher.patchFromAssets(config)
    local count = 0
    for assetPath, _ in pairs(config.byAsset) do
        local okFind, scanData = pcall(StaticFindObject, assetPath)
        if okFind and isValid(scanData) then
            if ScanPatcher.apply(config, scanData) then
                count = count + 1
            end
        end
    end
    return count
end

function ScanPatcher.patchAll(config)
    local count = ScanPatcher.patchFromAssets(config)

    local okFind, assets = pcall(FindAllOf, "UWEScanData")
    if okFind and type(assets) == "table" then
        for _, scanData in pairs(assets) do
            if ScanPatcher.apply(config, scanData) then
                count = count + 1
            end
        end
    end
    return count
end

function ScanPatcher.isPatched(scanData)
    local addr = getAddr(scanData)
    return addr ~= nil and patchedAddrs[addr] == true
end

return ScanPatcher

-- Applies ItemOverrides/*.toml to UWEItemType assets.
-- Only touches ItemType data (not live BP_MedKit actors) to avoid hang-on-use.

local ItemPatcher = {}

local TAG_PREFIX = "ItemType.TunableData."

local function alwaysLog(msg)
    print("[RealisticCraft Lite] " .. tostring(msg) .. "\n")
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

local function fullTag(key)
    if type(key) ~= "string" then
        return nil
    end
    if key:sub(1, #TAG_PREFIX) == TAG_PREFIX then
        return key
    end
    return TAG_PREFIX .. key
end

local function objectName(obj)
    local ok, name = pcall(function()
        return obj:GetName()
    end)
    if ok and type(name) == "string" and name ~= "" then
        return name
    end
    return "?"
end

local function setDisplayText(item, propertyName, text)
    if type(text) ~= "string" or text == "" then
        return false
    end
    local ok = pcall(function()
        local prop = item[propertyName]
        if prop == nil then
            error("missing property")
        end

        -- StringTableEntry FTexts ignore CultureInvariantString and show
        -- STRING_TABLE_MISSING when the ST key is absent. Force a base/invariant
        -- display string so ItemOverrides name/description always win.
        pcall(function()
            if prop.HistoryType ~= nil then
                -- 0 = None, 1 = Base (culture-invariant) in UE FTextHistoryType
                prop.HistoryType = 0
            end
        end)
        pcall(function()
            if prop.StringTableAsset ~= nil then
                prop.StringTableAsset = nil
            end
        end)
        pcall(function()
            if prop.Key ~= nil then
                prop.Key = ""
            end
        end)
        pcall(function()
            if prop.Namespace ~= nil then
                prop.Namespace = ""
            end
        end)

        if prop.CultureInvariantString ~= text then
            prop.CultureInvariantString = text
        end

        -- Some UE4SS builds expose a direct setter / SourceString field.
        pcall(function()
            if prop.SourceString ~= nil then
                prop.SourceString = text
            end
        end)
        pcall(function()
            item[propertyName] = text
        end)
    end)
    return ok
end

local function applyTunableData(item, tunable, quiet)
    if type(tunable) ~= "table" or not isValid(item) then
        return 0
    end

    local wanted = {}
    for key, value in pairs(tunable) do
        if type(value) == "number" then
            local tag = fullTag(key)
            if tag then
                wanted[tag] = value
            end
        end
    end
    if next(wanted) == nil then
        return 0
    end

    local map = nil
    local okMap = pcall(function()
        map = item.TunableData
    end)
    if not okMap or map == nil then
        return 0
    end

    local applied = 0
    pcall(function()
        map:ForEach(function(k, v)
            local okT, tag = pcall(function()
                return k:get().TagName:ToString()
            end)
            if not okT or not tag or wanted[tag] == nil then
                return
            end

            local desired = wanted[tag]
            local okGet, current = pcall(function()
                return v:get()
            end)
            if okGet and current == desired then
                return
            end

            if pcall(function()
                v:set(desired)
            end) then
                applied = applied + 1
                if not quiet then
                    alwaysLog(string.format(
                        "Set %s %s = %.1f (was %s)",
                        objectName(item),
                        tag:gsub("^ItemType%.TunableData%.", ""),
                        desired,
                        tostring(current)
                    ))
                end
            end
        end)
    end)

    return applied
end

local function applyOverride(item, override, quiet)
    if not isValid(item) or not override then
        return false
    end

    local changed = false
    if override.name and setDisplayText(item, "Name", override.name) then
        changed = true
    end
    if override.description and setDisplayText(item, "ItemDescription", override.description) then
        changed = true
    end
    if override.tunable and applyTunableData(item, override.tunable, quiet) > 0 then
        changed = true
    end
    return changed
end

local function findByPaths(paths)
    if type(paths) ~= "table" then
        return nil
    end
    for _, path in ipairs(paths) do
        if type(path) == "string" and path ~= "" then
            local ok, obj = pcall(StaticFindObject, path)
            if ok and isValid(obj) then
                return obj
            end
            local packageOnly = path:match("^(.+)%.[^%.]+$")
            if packageOnly then
                ok, obj = pcall(StaticFindObject, packageOnly)
                if ok and isValid(obj) then
                    return obj
                end
            end
            -- Force-load cooked soft path if not yet resident (common at early LoadMap).
            if type(LoadObject) == "function" then
                ok, obj = pcall(LoadObject, nil, path)
                if ok and isValid(obj) then
                    return obj
                end
            end
            if type(StaticLoadObject) == "function" then
                ok, obj = pcall(StaticLoadObject, path)
                if ok and isValid(obj) then
                    return obj
                end
            end
        end
    end
    return nil
end

local function matchOverrideId(obj, id)
    if not id or not isValid(obj) then
        return false
    end
    local name = objectName(obj)
    if name == id
        or name == ("DA_" .. id)
        or name == ("DA_" .. id .. "_ItemType")
        or name == (id .. "_ItemType") then
        return true
    end
    local okFull, full = pcall(function()
        return obj:GetFullName()
    end)
    if okFull and type(full) == "string" then
        return full:find("DA_" .. id .. "_ItemType", 1, true) ~= nil
            or full:find(id .. "_ItemType", 1, true) ~= nil
    end
    return false
end

function ItemPatcher.applyAll(config)
    if not config or type(config.items) ~= "table" then
        return 0, 0
    end

    local foundCount = 0
    local changedCount = 0
    local seen = {}

    local function touch(obj, override, quiet)
        if not isValid(obj) then
            return
        end
        local key = tostring(obj)
        pcall(function()
            key = obj:GetAddress()
        end)
        if seen[key] then
            return
        end
        seen[key] = true
        foundCount = foundCount + 1
        if applyOverride(obj, override, quiet) then
            changedCount = changedCount + 1
        end
    end

    for _, override in ipairs(config.items) do
        local item = findByPaths(override.paths)
        if item then
            touch(item, override, false)
        end
    end

    -- Prefer StaticFindObject paths only. Avoid FindAllOf("UWEItemType") — scanning
    -- every ItemType (including SDF-created Mods/RealisticCraft/ItemsDA_* clones)
    -- while GA_Consume runs correlates with medkit use hangs.

    return foundCount, changedCount
end

return ItemPatcher

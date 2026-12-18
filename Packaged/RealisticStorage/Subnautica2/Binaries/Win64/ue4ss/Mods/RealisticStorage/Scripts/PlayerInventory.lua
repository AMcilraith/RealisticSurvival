local config = require("config")

local PlayerInventory = {}

local INCREASE_TAG = {
    TagName = FName("EventTracker.IncreaseInventory")
}
local PERMANENT_TAG = {
    TagName = FName("PermanentUpgrades.Inventory")
}

local function unwrap(value)
    if value == nil then return nil end
    if type(value) ~= "userdata" then return value end
    if value.Get ~= nil then
        local ok, got = pcall(function() return value:Get() end)
        if ok then return got end
        return nil
    end
    if value.get ~= nil then
        local ok, got = pcall(function() return value:get() end)
        if ok then return got end
        return nil
    end
    return value
end

local function isValid(object)
    if object == nil then return false end
    object = unwrap(object)
    if object == nil then return false end
    local ok, valid = pcall(function() return object:IsValid() end)
    return ok and valid == true
end

local function safeGet(object, property)
    if not isValid(object) then return nil end
    local ok, value = pcall(function() return object[property] end)
    return ok and value or nil
end

local function safeSet(object, property, value)
    if not isValid(object) then return false end
    return pcall(function() object[property] = value end)
end

local function safeCall(object, functionName, ...)
    if not isValid(object) then return false end
    local args = { ... }
    return pcall(function()
        return object[functionName](object, table.unpack(args))
    end)
end

local function getTracker()
    local ctx = StaticFindObject("/Script/UWEEventTracker.UWEEventTrackerStatics")
    if not ctx or not ctx:IsValid() then
        return nil
    end
    local fn = StaticFindObject("/Script/UWEEventTracker.UWEEventTrackerStatics:GetLocalPlayerEventTracker")
    if not fn or not fn:IsValid() then
        return nil
    end
    local t = fn(ctx, ctx)
    if t and t:IsValid() then
        return t
    end
    return nil
end

local function getInventoryUpgradeCount(player)
    local tracker = getTracker()
    if not isValid(tracker) then
        return 0
    end

    local ok, val = pcall(function()
        return tracker:GetValue(INCREASE_TAG, PERMANENT_TAG)
    end)
    if not ok or not val then
        return 0
    end
    val = unwrap(val)
    if type(val) ~= "number" or val <= 0 then
        return 0
    end

    -- In Subnautica 2, vanilla increments the tracker by 3 for each biobed terminal (3, 6, 9, 12, 15...)
    local maxUpgrades = (config.inventory and config.inventory.MaxUpgrades) or 3
    if val % 3 == 0 then
        return math.floor(val / 3)
    elseif val <= maxUpgrades then
        return val
    elseif val % 5 == 0 then
        return math.floor(val / 5)
    else
        return math.floor(val / 3)
    end
end

local function getInventoryComponent(player)
    local function try(name)
        local ok, v = pcall(function()
            return player[name]
        end)
        v = unwrap(v)
        if ok and isValid(v) then
            return v
        end
        return nil
    end
    return try("Inventory") or try("UWEInventory") or try("InventoryComponent")
end

local cachedPlayerBaseSlots = (config.inventory and config.inventory.StartingSlots) or 20

function PlayerInventory.GetBaseSlots(player)
    return cachedPlayerBaseSlots
end

function PlayerInventory.Apply(player)
    if not isValid(player) then
        return
    end

    local invComp = getInventoryComponent(player)
    if not isValid(invComp) then
        return
    end

    local currentTier = math.max(0, math.floor(getInventoryUpgradeCount(player) or 0))
    local cappedTier = math.min(currentTier, config.inventory.MaxUpgrades or 3)
    local startingSlots = config.inventory.StartingSlots or 20
    local increment = config.inventory.Increment or 5
    local maxSlots = config.inventory.MaxSlots or 35

    local targetBaseSlots = math.min(startingSlots + (cappedTier * increment), maxSlots)
    cachedPlayerBaseSlots = targetBaseSlots

    -- Expose to global API for compatibility with StackableResources and other mods
    _G.RealisticStorage = _G.RealisticStorage or {}
    _G.RealisticStorage.GetPlayerBaseSlots = function(p)
        return targetBaseSlots
    end
    _G.RealisticStorage.PlayerBaseSlots = targetBaseSlots

    -- Keep player actor properties in sync so engine recalculations match
    safeSet(player, "SN2BasePlayerInventorySlots", targetBaseSlots)
    safeSet(player, "SN2PlayerInventoryUpgradeIncrement", 0)

    -- Check if StackableResources is active
    local hasStackable = false
    local stackSavings = 0
    if _G.StackableResources ~= nil and type(_G.StackableResources.GetSavings) == "function" then
        hasStackable = true
        local okSav, sav = pcall(function() return _G.StackableResources.GetSavings(invComp) end)
        if okSav and type(sav) == "number" then
            stackSavings = sav
        end
    end

    local currentItems = safeGet(invComp, "MaxItems")

    if hasStackable then
        local expectedTotal = targetBaseSlots + stackSavings
        if currentItems ~= expectedTotal then
            if type(_G.StackableResources.RequestSync) == "function" then
                pcall(function() _G.StackableResources.RequestSync(invComp) end)
            end
        end
    else
        -- Standalone mode: manage MaxItems directly
        if currentItems ~= targetBaseSlots then
            safeCall(invComp, "SetMaxItems", targetBaseSlots)
            safeSet(invComp, "MaxItems", targetBaseSlots)
        end
    end
end

function PlayerInventory.Clear(player)
end

return PlayerInventory

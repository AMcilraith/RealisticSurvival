--[[
  InvalidItemCleanup
  Removes inventory slots (player + world storage) whose ItemType is missing/invalid,
  and destroys invalid world item actors.
]]

local Config = require("config")

local function log(msg)
    print("[InvalidItemCleanup] " .. tostring(msg) .. "\n")
end

local function dbg(msg)
    if Config.debug then
        log(msg)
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

local function unwrap(v)
    if v == nil then
        return nil
    end
    local ok, got = pcall(function()
        if type(v.get) == "function" then
            return v:get()
        end
        if type(v.Get) == "function" then
            return v:Get()
        end
        return v
    end)
    if ok and got ~= nil then
        return got
    end
    return v
end

local function safeGet(obj, name)
    local ok, v = pcall(function()
        return obj[name]
    end)
    if ok then
        return unwrap(v)
    end
    return nil
end

local function getInventoryComponent(actor)
    if not isValid(actor) then
        return nil
    end
    local names = {
        "Inventory",
        "UWEInventory",
        "InventoryComponent",
        "InputInventory",
        "OutputInventory",
    }
    for _, name in ipairs(names) do
        local inv = safeGet(actor, name)
        if isValid(inv) then
            return inv
        end
    end
    return nil
end

local function getPlayerPawn()
    local ok, pcs = pcall(FindAllOf, "PlayerController")
    if not ok or type(pcs) ~= "table" then
        return nil
    end
    for _, pc in pairs(pcs) do
        if isValid(pc) then
            local pawn = safeGet(pc, "Pawn") or safeGet(pc, "AcknowledgedPawn")
            if isValid(pawn) then
                return pawn
            end
        end
    end
    return nil
end

local function itemTypeName(itemType)
    if not isValid(itemType) then
        return nil
    end
    local ok, name = pcall(function()
        return itemType:GetFName():ToString()
    end)
    if ok and type(name) == "string" and name ~= "" and name ~= "None" then
        return name
    end
    ok, name = pcall(function()
        return itemType:GetFullName()
    end)
    if ok and type(name) == "string" and name ~= "" then
        return name
    end
    return nil
end

local function nameMatchesForceRemove(typeName)
    if type(typeName) ~= "string" then
        return false
    end
    local lower = typeName:lower()
    for _, needle in ipairs(Config.force_remove_name_contains or {}) do
        if type(needle) == "string" and needle ~= "" and lower:find(needle:lower(), 1, true) then
            return true
        end
    end
    return false
end

--- Returns reason string if invalid, else nil
local function invalidReason(slot)
    if slot == nil then
        return "nil_slot"
    end

    local itemType = unwrap(slot.ItemType)
    if itemType == nil then
        return "nil_ItemType"
    end

    if not isValid(itemType) then
        return "invalid_ItemType_object"
    end

    local typeName = itemTypeName(itemType)
    if typeName == nil then
        return "unreadable_ItemType_name"
    end

    -- Soft-fail indicators seen with corrupted SDF clones
    local lower = typeName:lower()
    if lower == "none" or lower:find("default__", 1, true) then
        return "bogus_ItemType_name:" .. typeName
    end

    if nameMatchesForceRemove(typeName) then
        return "force_remove:" .. typeName
    end

    return nil
end

local function tryRemoveFromInventory(inv, slot, reason)
    local itemId = unwrap(slot.ItemId)
    local invId = unwrap(slot.InventoryId)
    if invId == nil then
        invId = safeGet(inv, "InventoryId")
    end

    local typeName = itemTypeName(unwrap(slot.ItemType)) or "?"
    local label = string.format("ItemType=%s reason=%s", tostring(typeName), tostring(reason))

    -- Prefer server RPC when available
    local ok = pcall(function()
        inv:RemoveItemFromInventory(itemId, invId)
    end)
    if ok then
        log("Removed (RemoveItemFromInventory): " .. label)
        return true
    end

    ok = pcall(function()
        inv:RemoveItem(itemId)
    end)
    if ok then
        log("Removed (RemoveItem): " .. label)
        return true
    end

    local sub = safeGet(inv, "InventorySubsystem")
    if not isValid(sub) then
        local okSub, got = pcall(function()
            return inv:GetInventorySubsystem()
        end)
        if okSub then
            sub = got
        end
    end
    if isValid(sub) then
        ok = pcall(function()
            sub:RemoveItem(invId, itemId)
        end)
        if ok then
            log("Removed (Subsystem.RemoveItem): " .. label)
            return true
        end
    end

    log("FAILED to remove: " .. label)
    return false
end

local function cleanInventory(inv, sourceLabel)
    if not isValid(inv) then
        return 0
    end

    local ok, items = pcall(function()
        return inv:GetItems()
    end)
    if not ok or items == nil then
        dbg("GetItems failed for " .. tostring(sourceLabel))
        return 0
    end

    local toRemove = {}
    local function consider(entry)
        local slot = unwrap(entry)
        if slot == nil then
            return
        end
        local reason = invalidReason(slot)
        if reason then
            table.insert(toRemove, { slot = slot, reason = reason })
        end
    end

    if type(items) == "table" then
        for _, entry in pairs(items) do
            consider(entry)
        end
    else
        -- TArray-like
        local okForEach = pcall(function()
            items:ForEach(function(_, entry)
                consider(entry)
            end)
        end)
        if not okForEach then
            local n = 0
            pcall(function()
                n = items:Num()
            end)
            for i = 0, (tonumber(n) or 0) - 1 do
                local okGet, entry = pcall(function()
                    return items:Get(i)
                end)
                if okGet then
                    consider(entry)
                end
            end
        end
    end

    local removed = 0
    for _, info in ipairs(toRemove) do
        if tryRemoveFromInventory(inv, info.slot, info.reason) then
            removed = removed + 1
        end
    end

    if removed > 0 then
        log(string.format("%s: removed %d invalid item(s)", sourceLabel, removed))
    else
        dbg(sourceLabel .. ": clean")
    end
    return removed
end

local function collectInventoriesFromActor(actor, into, seen)
    if not isValid(actor) then
        return
    end
    local names = {
        "Inventory",
        "UWEInventory",
        "InventoryComponent",
        "InputInventory",
        "OutputInventory",
    }
    for _, name in ipairs(names) do
        local inv = safeGet(actor, name)
        if isValid(inv) then
            local id = tostring(inv)
            if not seen[id] then
                seen[id] = true
                local actorName = "?"
                pcall(function()
                    actorName = actor:GetName()
                end)
                table.insert(into, { inv = inv, label = name .. "@" .. tostring(actorName) })
            end
        end
    end
end

local function destroyInvalidWorldItems()
    local destroyed = 0
    for _, className in ipairs(Config.world_item_classes or {}) do
        local ok, actors = pcall(FindAllOf, className)
        if not ok or type(actors) ~= "table" then
            dbg("FindAllOf failed: " .. tostring(className))
        else
            for _, actor in pairs(actors) do
                if isValid(actor) then
                    local itemType = safeGet(actor, "ItemType")
                    local bad = false
                    local reason = nil
                    if itemType == nil then
                        bad = true
                        reason = "nil_ItemType"
                    elseif not isValid(itemType) then
                        bad = true
                        reason = "invalid_ItemType_object"
                    else
                        local typeName = itemTypeName(itemType)
                        if typeName == nil then
                            bad = true
                            reason = "unreadable_ItemType_name"
                        elseif nameMatchesForceRemove(typeName) then
                            bad = true
                            reason = "force_remove:" .. typeName
                        end
                    end
                    if bad then
                        local okK = pcall(function()
                            actor:K2_DestroyActor()
                        end)
                        if not okK then
                            okK = pcall(function()
                                actor:Destroy()
                            end)
                        end
                        if okK then
                            destroyed = destroyed + 1
                            log("Destroyed world item (" .. tostring(reason) .. ")")
                        end
                    end
                end
            end
        end
    end
    return destroyed
end

local function sweep()
    dbg("Sweep starting...")
    local total = 0
    local seen = {}

    -- Player inventory + toolbar-adjacent comps
    local pawn = getPlayerPawn()
    if isValid(pawn) then
        local invs = {}
        collectInventoriesFromActor(pawn, invs, seen)
        -- Also try common player property names explicitly
        for _, prop in ipairs({ "Inventory", "InventoryComponent", "Toolbar", "Equipment" }) do
            local c = safeGet(pawn, prop)
            if isValid(c) then
                -- Toolbar/Equipment may wrap an inventory
                local nested = safeGet(c, "Inventory") or safeGet(c, "InventoryComponent")
                if isValid(nested) then
                    local id = tostring(nested)
                    if not seen[id] then
                        seen[id] = true
                        table.insert(invs, { inv = nested, label = "player." .. prop .. ".Inventory" })
                    end
                elseif prop:find("Inventory") then
                    local id = tostring(c)
                    if not seen[id] then
                        seen[id] = true
                        table.insert(invs, { inv = c, label = "player." .. prop })
                    end
                end
            end
        end
        for _, entry in ipairs(invs) do
            total = total + cleanInventory(entry.inv, entry.label)
        end
    else
        dbg("No local player pawn yet")
    end

    -- World storage actors
    for _, className in ipairs(Config.storage_classes or {}) do
        local ok, actors = pcall(FindAllOf, className)
        if ok and type(actors) == "table" then
            for _, actor in pairs(actors) do
                if isValid(actor) then
                    local invs = {}
                    collectInventoriesFromActor(actor, invs, seen)
                    for _, entry in ipairs(invs) do
                        total = total + cleanInventory(entry.inv, className)
                    end
                end
            end
        end
    end

    -- Open container UI inventory (if any)
    local okTabs, tabs = pcall(FindAllOf, "WBP_TabInventory_C")
    if okTabs and type(tabs) == "table" then
        for _, tab in pairs(tabs) do
            if isValid(tab) then
                local vm = safeGet(tab, "ViewModel") or safeGet(tab, "InventoryViewModel")
                if isValid(vm) then
                    local other = safeGet(vm, "OtherInventory")
                    if isValid(other) then
                        local inv = safeGet(other, "InventoryComponent") or getInventoryComponent(other)
                        if isValid(inv) then
                            local id = tostring(inv)
                            if not seen[id] then
                                seen[id] = true
                                total = total + cleanInventory(inv, "open_container_ui")
                            end
                        end
                    end
                end
            end
        end
    end

    local destroyed = destroyInvalidWorldItems()
    if total > 0 or destroyed > 0 then
        log(string.format("Sweep done. inventory_removed=%d world_destroyed=%d", total, destroyed))
    else
        dbg(string.format("Sweep done. inventory_removed=%d world_destroyed=%d", total, destroyed))
    end
    return total + destroyed
end

-- Timers fire on a UE4SS worker thread. Reading inventory soft refs there races
-- map-load GC and crashes in push_softobjectproperty, so sweep on the game thread.
local function sweepOnGameThread()
    ExecuteInGameThread(function()
        local ok, err = pcall(sweep)
        if not ok then
            log("Sweep ERROR: " .. tostring(err))
        end
    end)
end

log("Loaded. Warmup in " .. tostring(Config.warmup_delay_ms) .. "ms")

ExecuteWithDelay(Config.warmup_delay_ms or 10000, sweepOnGameThread)

if (Config.interval_ms or 0) > 0 then
    LoopAsync(Config.interval_ms, function()
        sweepOnGameThread()
        return false -- keep looping
    end)
end

-- Re-sweep when player character spawns
pcall(function()
    NotifyOnNewObject("/Game/Blueprints/Core/BP_SN2PlayerCharacter.BP_SN2PlayerCharacter_C", function(player)
        if not isValid(player) then
            return
        end
        ExecuteWithDelay(3000, sweepOnGameThread)
    end)
end)

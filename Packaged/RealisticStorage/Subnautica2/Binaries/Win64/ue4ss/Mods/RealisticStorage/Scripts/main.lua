local PlayerInventory = require("PlayerInventory")
local Hotbar = require("Hotbar")
local PassiveBiomods = require("PassiveBiomods")
local Storage = require("Storage")
local StorageUI = require("StorageUI")
local config = require("config")

-- Expose RealisticStorage global API for interop
_G.RealisticStorage = _G.RealisticStorage or {}
_G.RealisticStorage.GetPlayerBaseSlots = PlayerInventory.GetBaseSlots
_G.RealisticStorage.GetContainerTarget = Storage.GetContainerTarget

local activeLockers = {}
local activeStations = {}
local activePlayers = {}

setmetatable(activeLockers, {
    __mode = "k"
})
setmetatable(activeStations, {
    __mode = "k"
})
setmetatable(activePlayers, {
    __mode = "k"
})

local STORAGE_MAPPING = Storage.STORAGE_MAPPING
local STATION_MAPPING = Storage.STATION_MAPPING

NotifyOnNewObject("/Game/Blueprints/Core/BP_SN2PlayerCharacter.BP_SN2PlayerCharacter_C", function(player)
    if not player or not player:IsValid() then
        return
    end
    activePlayers[player] = true
    PlayerInventory.Apply(player)
    Hotbar.Apply(player)
    PassiveBiomods.Apply(player)
end)

local pendingLockers = {}
local pendingStations = {}

for _, entry in ipairs(STORAGE_MAPPING) do
    for _, path in ipairs(entry.paths) do
        NotifyOnNewObject(path, function(CreatedObject)
            if not CreatedObject or not CreatedObject:IsValid() then
                return
            end
            Storage.ApplyLocker(CreatedObject, entry.rows, entry.cols)
            table.insert(pendingLockers, {
                obj = CreatedObject,
                entry = entry,
                ticks = 0
            })
            activeLockers[CreatedObject] = entry
        end)
    end
end

for _, entry in ipairs(STATION_MAPPING) do
    for _, path in ipairs(entry.paths) do
        NotifyOnNewObject(path, function(CreatedObject)
            if not CreatedObject or not CreatedObject:IsValid() then
                return
            end
            Storage.ApplyStation(CreatedObject, entry.rows, entry.cols)
            table.insert(pendingStations, {
                obj = CreatedObject,
                entry = entry,
                ticks = 0
            })
            activeStations[CreatedObject] = entry
        end)
    end
end

-- LoopAsync fires on a UE4SS worker thread; touching player inventories there races
-- map-load GC (crash in push_softobjectproperty). Run the tick on the game thread.
local tickPending = false
local function storageTick()
    tickPending = false
    for player, _ in pairs(activePlayers) do
        local ok, valid = pcall(function() return player:IsValid() end)
        if ok and valid then
            PlayerInventory.Apply(player)
            Hotbar.Apply(player)
            PassiveBiomods.Apply(player)
        else
            activePlayers[player] = nil
            PlayerInventory.Clear(player)
            Hotbar.Clear(player)
            PassiveBiomods.Clear(player)
        end
    end
    if #pendingLockers > 0 then
        for i = #pendingLockers, 1, -1 do
            local data = pendingLockers[i]
            data.ticks = data.ticks + 1
            if data.ticks >= 2 then
                local locker = data.obj
                if locker and locker:IsValid() then
                    Storage.ApplyLocker(locker, data.entry.rows, data.entry.cols)
                end
                table.remove(pendingLockers, i)
            end
        end
    end
    if #pendingStations > 0 then
        for i = #pendingStations, 1, -1 do
            local data = pendingStations[i]
            data.ticks = data.ticks + 1
            if data.ticks >= 2 then
                local station = data.obj
                if station and station:IsValid() then
                    Storage.ApplyStation(station, data.entry.rows, data.entry.cols)
                end
                table.remove(pendingStations, i)
            end
        end
    end
end

LoopAsync(1000, function()
    if not tickPending then
        tickPending = true
        ExecuteInGameThread(storageTick)
    end
    return false
end)

-- Container panel scrollbar: polled faster than the storage tick so a freshly opened locker
-- gets its full grid within ~0.4 s. Widget work must stay on the game thread.
local uiPending = false
local uiErrorsSeen = {}
LoopAsync(400, function()
    if not uiPending then
        uiPending = true
        ExecuteInGameThread(function()
            uiPending = false
            local ok, err = pcall(StorageUI.Tick)
            -- Log each distinct error once; this runs every 0.4 s.
            if not ok and not uiErrorsSeen[tostring(err)] then
                uiErrorsSeen[tostring(err)] = true
                print("[RealisticStorage:UI] tick error: " .. tostring(err) .. "\n")
            end
        end)
    end
    return false
end)

if type(RegisterKeyBind) == "function" then
    pcall(function()
        RegisterKeyBind(Key.F10, function()
            if config.ui and config.ui.Debug then ExecuteInGameThread(StorageUI.Dump) end
        end)
    end)
end

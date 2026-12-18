local Storage = {}

Storage.STORAGE_MAPPING = {{
    paths = {"/Game/Blueprints/BaseBuilding/BP_Locker_Floor.BP_Locker_Floor_C",
             "/Game/Blueprints/Basebuilding/BP_Locker_Floor.BP_Locker_Floor_C"},
    rows = 9,
    cols = 5
}, {
    paths = {"/Game/Blueprints/BaseBuilding/BP_Locker_Wall.BP_Locker_Wall_C",
             "/Game/Blueprints/Basebuilding/BP_Locker_Wall.BP_Locker_Wall_C"},
    rows = 7,
    cols = 5
}, {
    paths = {"/Game/Blueprints/BaseBuilding/BP_Storage_Cache.BP_Storage_Cache_C",
             "/Game/Blueprints/Basebuilding/BP_Storage_Cache.BP_Storage_Cache_C",
             "/Game/Blueprints/BaseBuilding/BP_StorageCache.BP_StorageCache_C",
             "/Game/Blueprints/Basebuilding/BP_StorageCache.BP_StorageCache_C"},
    rows = 8,
    cols = 5
}, {
    paths = {"/Game/Blueprints/BaseBuilding/Tailing/BP_Tailing_Chest.BP_Tailing_Chest_C",
             "/Game/Blueprints/Basebuilding/Tailing/BP_Tailing_Chest.BP_Tailing_Chest_C",
             "/Game/Blueprints/BaseBuilding/BP_Tailing_Chest.BP_Tailing_Chest_C",
             "/Game/Blueprints/Basebuilding/BP_Tailing_Chest.BP_Tailing_Chest_C"},
    rows = 6,
    cols = 5
}, {
    paths = {"/Game/Blueprints/Items/Deployables/BP_FloatingLocker_Carryable.BP_FloatingLocker_Carryable_C",
             "/Game/Blueprints/Items/Deployables/BP_FloatingLockerCarryable.BP_FloatingLockerCarryable_C"},
    rows = 5,
    cols = 5
}, {
    paths = {"/Game/Blueprints/Items/Deployables/BP_HeavyFloatingLocker_Carryable.BP_HeavyFloatingLocker_Carryable_C",
             "/Game/Blueprints/Items/Deployables/BP_HeavyFloatingLockerCarryable.BP_HeavyFloatingLockerCarryable_C",
             "/Game/Blueprints/Items/Deployables/BP_HeavyPortableLocker.BP_HeavyPortableLocker_C"},
    rows = 6,
    cols = 5
}, {
    paths = {"/Game/Blueprints/Items/Deployables/BP_SuperHeavyFloatingLocker_Carryable.BP_SuperHeavyFloatingLocker_Carryable_C",
             "/Game/Blueprints/Items/Deployables/BP_SuperHeavyFloatingLockerCarryable.BP_SuperHeavyFloatingLockerCarryable_C",
             "/Game/Blueprints/Items/Deployables/BP_SuperheavyPortableLocker.BP_SuperheavyPortableLocker_C"},
    rows = 7,
    cols = 5
}, {
    -- UE 5.7: new heavier carryable locker (vanilla 30 slots).
    paths = {"/Game/Blueprints/Items/Deployables/BP_FloatingLocker_HeavyCarryable.BP_FloatingLocker_HeavyCarryable_C"},
    rows = 7,
    cols = 5
}, {
    -- UE 5.7: buildable Axum crate (vanilla 30 slots), sized like the storage cache.
    paths = {"/Game/Blueprints/BaseBuilding/Axum/BP_Axum_Crate.BP_Axum_Crate_C"},
    rows = 8,
    cols = 5
}, {
    paths = {"/Game/Blueprints/Vehicle/Tadpole/BP_Haul_TadpoleChassis.BP_Haul_TadpoleChassis_C"},
    rows = 10,
    cols = 5
}, {
    paths = {"/Game/Blueprints/BaseBuilding/BP_Bioreactor.BP_Bioreactor_C",
             "/Game/Blueprints/Basebuilding/BP_Bioreactor.BP_Bioreactor_C"},
    rows = 2,
    cols = 5
}}

Storage.STATION_MAPPING = {{
    paths = {"/Game/Blueprints/Fabricator/BP_ProcessorStation.BP_ProcessorStation_C",
             "/Game/Blueprints/Crafting/BP_ProcessorStation.BP_ProcessorStation_C"},
    rows = 4,
    cols = 5
}}

local pathLookup = {}
for _, entry in ipairs(Storage.STORAGE_MAPPING) do
    local slots = entry.rows * entry.cols
    for _, p in ipairs(entry.paths) do
        pathLookup[string.lower(p)] = slots
    end
end
for _, entry in ipairs(Storage.STATION_MAPPING) do
    local slots = entry.rows * entry.cols
    for _, p in ipairs(entry.paths) do
        pathLookup[string.lower(p)] = slots
    end
end

local function getInventory(actor)
    if not actor or not actor:IsValid() then
        return nil
    end
    local function try(name)
        local ok, v = pcall(function()
            return actor[name]
        end)
        if ok and v and v:IsValid() then
            return v
        end
        return nil
    end
    return try("Inventory") or try("UWEInventory") or try("InventoryComponent")
end

function Storage.GetContainerTarget(actorOrComponent)
    if not actorOrComponent or not actorOrComponent:IsValid() then
        return nil
    end
    local actor = actorOrComponent
    if actorOrComponent.GetOwner then
        local ok, owner = pcall(function() return actorOrComponent:GetOwner() end)
        if ok and owner and owner:IsValid() then
            actor = owner
        end
    end
    local okClass, classObj = pcall(function() return actor:GetClass() end)
    if not okClass or not classObj or not classObj:IsValid() then
        return nil
    end
    local okPath, pathName = pcall(function() return classObj:GetPathName() end)
    if not okPath or not pathName then
        return nil
    end
    return pathLookup[string.lower(pathName)]
end

-- Sets one inventory component's capacity and column count.
-- Never drops capacity below the items already held (from BiggerStorage): an existing save can
-- hold more than a newly configured size, and shrinking under the count hides those items.
local function applyInventory(inv, rows, cols)
    if not inv or not inv:IsValid() then
        return
    end
    local targetSlots = rows * cols
    local okCount, count = pcall(function() return inv:NumItems() end)
    if okCount and type(count) == "number" and count > targetSlots then
        targetSlots = count
    end

    local isBoosted = false
    if _G.StackableResources and type(_G.StackableResources.IsComponentBoosted) == "function" then
        local ok, b = pcall(_G.StackableResources.IsComponentBoosted, inv)
        isBoosted = ok and b == true
    end
    if not isBoosted and inv.MaxItems ~= targetSlots then
        pcall(function()
            inv:SetMaxItems(targetSlots)
        end)
        inv.MaxItems = targetSlots
    end
    if inv.Columns ~= cols then
        inv.Columns = cols
    end
end

function Storage.ApplyLocker(locker, rows, cols)
    if not locker or not locker:IsValid() then
        return
    end
    applyInventory(getInventory(locker), rows, cols)
end

function Storage.ApplyStation(station, rows, cols)
    if not station or not station:IsValid() then
        return
    end
    applyInventory(station.InputInventory, rows, cols)
    applyInventory(station.OutputInventory, rows, cols)
end

return Storage

local CHASSIS = "/Game/Data/VehicleChassis/DA_Seafrog_TadpoleChassis.DA_Seafrog_TadpoleChassis"
local ITEM = "/Game/Data/ItemType/DA_Seafrog_ItemType.DA_Seafrog_ItemType"
local BP = "/Game/Blueprints/Vehicle/Tadpole/BP_Seafrog_TadpoleChassis.BP_Seafrog_TadpoleChassis_C"

local function findOrLoad(path)
    local obj = StaticFindObject(path)
    if obj and obj:IsValid() then
        return obj
    end
    local ok, loaded = pcall(LoadAsset, path)
    if ok and loaded and loaded:IsValid() then
        return loaded
    end
    return nil
end

local function publish(path)
    local obj = findOrLoad(path)
    if not obj then
        print(string.format("[SeafrogUnlock] not loaded yet: %s\n", path))
        return false
    end
    obj:SetPropertyValue("PublishedStatus", 0)
    print(string.format("[SeafrogUnlock] PublishedStatus=Published %s\n", path))
    return true
end

local function wireActorClass()
    local item = findOrLoad(ITEM)
    local bp = findOrLoad(BP)
    if item and bp then
        pcall(function()
            item:SetPropertyValue("ActorClass", bp)
        end)
        print("[SeafrogUnlock] ItemType ActorClass -> BP_Seafrog_TadpoleChassis_C\n")
    end
end

local function apply()
    publish(CHASSIS)
    publish(ITEM)
    wireActorClass()
end

print("[SeafrogUnlock] Loaded. Will publish DA_Seafrog_TadpoleChassis after map load.\n")
apply()

RegisterHook("/Script/Engine.PlayerController:ClientRestart", function()
    ExecuteWithDelay(3000, apply)
end)

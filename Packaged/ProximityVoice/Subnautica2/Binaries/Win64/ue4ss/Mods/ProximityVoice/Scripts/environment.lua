local utils = require("utils")

local M = {}

local VEHICLE_NEEDLES = {
    "tadpole", "seafrog", "seatruck", "seamoth", "cyclops", "submarine", "chassis", "vehicle",
}

local VEHICLE_CLASSES = {
    "BP_Tadpole_C",
    "SN2Tadpole",
    "SN2Vehicle",
    "UWEVehicle",
}

local RADIO_CLASSES = {
    "BP_Radio_C",
    "SN2Radio",
    "UWERadio",
}

-- Class short-names that may represent a player base / habitat root.
local BASE_CLASSES = {
    "SN2Base",
    "SN2PlayerBase",
    "SN2Habitat",
    "UWEBase",
}

local cachedBaseLoc = nil
local cachedBaseLocAt = 0.0
local cachedVehicleLocs = {}
local cachedVehicleAt = 0.0
local cachedRadioLocs = {}
local cachedRadioAt = 0.0
local BASE_CACHE_TTL = 3.0

local function getNearestBaseLocation(playerLoc)
    if playerLoc == nil then return nil, math.huge end
    local now = os.clock()
    if cachedBaseLoc ~= nil and (now - cachedBaseLocAt) < BASE_CACHE_TTL then
        return cachedBaseLoc, utils.dist3D(playerLoc, cachedBaseLoc)
    end

    local best, bestDist = nil, math.huge

    for _, className in ipairs(BASE_CLASSES) do
        local ok, objs = pcall(FindAllOf, className)
        if ok and type(objs) == "table" then
            -- FindAllOf may be array-like or a map — always use pairs.
            for _, base in pairs(objs) do
                if utils.isValid(base) then
                    local loc = utils.getActorLocation(base)
                    if loc ~= nil then
                        local dist = utils.dist3D(playerLoc, loc)
                        if dist < bestDist then
                            bestDist = dist
                            best = loc
                        end
                    end
                end
            end
        end
    end

    cachedBaseLoc = best
    cachedBaseLocAt = now
    if best == nil then
        return nil, math.huge
    end
    return best, bestDist
end

local function probeBool(pawn, names)
    for _, name in ipairs(names) do
        local v = utils.safeGet(pawn, name)
        if type(v) == "boolean" then
            return v
        end
        if type(v) == "number" then
            return v ~= 0
        end
    end
    for _, name in ipairs(names) do
        local ok, result = utils.callIfPresentReturning(pawn, name)
        if ok and type(result) == "boolean" then
            return result
        end
    end
    return nil
end

local function probeNumber(pawn, names)
    for _, name in ipairs(names) do
        local v = utils.safeGet(pawn, name)
        if type(v) == "number" then
            return v
        end
    end
    for _, name in ipairs(names) do
        local ok, result = utils.callIfPresentReturning(pawn, name)
        if ok and type(result) == "number" then
            return result
        end
    end
    return nil
end

local function isInSealedVehicle(pawn)
    if not utils.isValid(pawn) then return false end
    local name = utils.getFullName(pawn):lower()
    for _, needle in ipairs(VEHICLE_NEEDLES) do
        if name:find(needle, 1, true) then
            return true
        end
    end

    local vehicle = utils.safeGet(pawn, "CurrentVehicle")
        or utils.safeGet(pawn, "Vehicle")
        or utils.safeGet(pawn, "OwningVehicle")
    if utils.isValid(vehicle) then
        local vName = utils.getFullName(vehicle):lower()
        for _, needle in ipairs(VEHICLE_NEEDLES) do
            if vName:find(needle, 1, true) then
                return true
            end
        end
    end

    -- Also check AttachParent on RootComponent (when seated in a Tadpole / vehicle seat).
    local root = utils.safeGet(pawn, "RootComponent")
    if utils.isValid(root) then
        local attachParent = utils.safeGet(root, "AttachParent")
        if utils.isValid(attachParent) then
            local pName = utils.getFullName(attachParent):lower()
            for _, needle in ipairs(VEHICLE_NEEDLES) do
                if pName:find(needle, 1, true) then
                    return true
                end
            end
        end
    end
    return false
end

local function refreshActorLocCache(classNames)
    local locs = {}
    for _, className in ipairs(classNames) do
        local ok, objs = pcall(FindAllOf, className)
        if ok and type(objs) == "table" then
            for _, actor in pairs(objs) do
                if utils.isValid(actor) then
                    local loc = utils.getActorLocation(actor)
                    if loc ~= nil then
                        locs[#locs + 1] = loc
                    end
                end
            end
        end
    end
    return locs
end

function M.isNearVehicleRadio(loc, maxDistCm)
    if loc == nil then return false, math.huge end
    maxDistCm = maxDistCm or 650.0
    local now = os.clock()
    if (now - cachedVehicleAt) >= BASE_CACHE_TTL then
        cachedVehicleLocs = refreshActorLocCache(VEHICLE_CLASSES)
        cachedVehicleAt = now
    end
    local best = math.huge
    for _, vloc in ipairs(cachedVehicleLocs) do
        local d = utils.dist3D(loc, vloc)
        if d < best then best = d end
    end
    return best <= maxDistCm, best
end

function M.isNearBaseRadio(loc, maxDistCm)
    if loc == nil then return false, math.huge end
    maxDistCm = maxDistCm or 550.0
    local now = os.clock()
    if (now - cachedRadioAt) >= BASE_CACHE_TTL then
        cachedRadioLocs = refreshActorLocCache(RADIO_CLASSES)
        cachedRadioAt = now
    end
    local best = math.huge
    for _, rloc in ipairs(cachedRadioLocs) do
        local d = utils.dist3D(loc, rloc)
        if d < best then best = d end
    end
    return best <= maxDistCm, best
end

local function isExplicitInterior(pawn)
    return probeBool(pawn, {
        "bIsInBase",
        "bInBase",
        "bIsInsideBase",
        "bInsideBase",
        "bIsInHabitat",
        "bInHabitat",
        "bIsInInterior",
        "bInInterior",
        "bIsIndoors",
        "bIndoors",
        "IsInBase",
        "IsInsideBase",
        "IsInHabitat",
        "IsInInterior",
    }) == true
end

-- True open-water signals only. Depth/Z alone is NOT enough — habitats sit deep.
local function isOpenWater(pawn)
    local swimming = probeBool(pawn, {
        "bIsSwimming",
        "bIsUnderwater",
        "bUnderwater",
        "IsSwimming",
        "IsUnderwater",
        "bInWater",
    })
    if swimming == true then
        return true
    end

    local okSwim, swimming2 = utils.callIfPresentReturning(pawn, "IsSwimming")
    if okSwim and swimming2 == true then
        return true
    end

    local depth = probeNumber(pawn, {
        "WaterDepth",
        "CurrentWaterDepth",
        "Depth",
    })
    if type(depth) == "number" and depth > 50.0 then
        return true
    end

    local oxygenInUse = probeBool(pawn, {
        "bUsingOxygen",
        "bOxygenInUse",
        "IsUsingOxygen",
        "bConsumingOxygen",
    })
    if oxygenInUse == true then
        return true
    end

    return false
end

-- Breathing free air while deep below the surface plane ⇒ sealed interior.
-- This is what fixes "env=underwater" while standing in a submerged base.
local function isBreathableAtDepth(pawn, loc)
    if loc == nil or type(loc.Z) ~= "number" or loc.Z > -80.0 then
        return false
    end
    if isOpenWater(pawn) then
        return false
    end
    local swimming = probeBool(pawn, {
        "bIsSwimming", "bIsUnderwater", "bUnderwater", "IsSwimming", "IsUnderwater", "bInWater",
    })
    local oxygenInUse = probeBool(pawn, {
        "bUsingOxygen", "bOxygenInUse", "IsUsingOxygen", "bConsumingOxygen",
    })
    if oxygenInUse == false or swimming == false then
        return true
    end
    -- Flags unknown but clearly deep and not open-water → prefer interior.
    return loc.Z < -150.0
end

--- Classify pawn environment. Returns utils.ENV_* int.
function M.classify(pawn, loc, interiorRadius)
    interiorRadius = interiorRadius or 2500.0
    if not utils.isValid(pawn) then
        return utils.ENV_SURFACE
    end
    loc = loc or utils.getActorLocation(pawn)
    if loc == nil then
        return utils.ENV_SURFACE
    end

    -- Vehicle cabin gets its own acoustic environment (ENV_VEHICLE) for cabin early reflections & vehicle radio.
    if isInSealedVehicle(pawn) then
        return utils.ENV_VEHICLE
    end
    if isExplicitInterior(pawn) then
        return utils.ENV_INTERIOR
    end

    local _, baseDist = getNearestBaseLocation(loc)
    if baseDist <= interiorRadius then
        return utils.ENV_INTERIOR
    end

    if isBreathableAtDepth(pawn, loc) then
        return utils.ENV_INTERIOR
    end

    if isOpenWater(pawn) then
        return utils.ENV_UNDERWATER
    end

    return utils.ENV_SURFACE
end

function M.envName(env)
    if env == utils.ENV_VEHICLE then return "vehicle" end
    if env == utils.ENV_UNDERWATER then return "underwater" end
    if env == utils.ENV_INTERIOR then return "interior" end
    return "surface"
end

return M

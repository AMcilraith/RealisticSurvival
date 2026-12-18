local utils = require("utils")

local M = {}

local PLAYER_BP = "/Game/Blueprints/Core/BP_SN2PlayerCharacter.BP_SN2PlayerCharacter_C"

-- Strong refs: weak keys let UE4SS userdata get GC'd even while the actor still lives.
local trackedPawns = {}
local localPawn = nil
local lastDiag = {
    pc = 0,
    chars = 0,
    tracked = 0,
    local_ok = false,
    in_world = false,
    world_key = nil,
    pawn_name = nil,
    world_name = nil,
}

local CONTROLLER_CLASSES = {
    "SN2PlayerController",
    "PlayerController",
}

local CHARACTER_CLASSES = {
    "BP_SN2PlayerCharacter_C",
    "SN2PlayerCharacter",
    "PlayerCharacter",
    "Character",
}

local function looksLikeObjectPath(name)
    if type(name) ~= "string" or name == "" then
        return true
    end
    if name == "unknown" or name == "None" then
        return true
    end
    if name:find("/", 1, true) or name:find("PersistentLevel", 1, true) then
        return true
    end
    if name:match("^BP_") then
        return true
    end
    return false
end

local function markPawn(pawn, isLocal)
    if not utils.isValid(pawn) then return end
    local full = utils.getFullName(pawn)
    if utils.isMenuPawnName(full) then
        return
    end
    -- Locals: accept any non-menu pawn from the player controller.
    -- Remotes: prefer gameplay player names; still allow Character class.
    if not isLocal and not utils.isGameplayPlayerName(full) then
        return
    end
    trackedPawns[pawn] = {
        is_local = isLocal == true,
        address = utils.getAddress(pawn),
        world_key = utils.worldKey(pawn),
    }
    if isLocal then
        localPawn = pawn
    end
end

local function evaluateInWorld()
    if not utils.isValid(localPawn) then
        lastDiag.in_world = false
        lastDiag.world_key = nil
        lastDiag.pawn_name = nil
        return false
    end
    local full = utils.getFullName(localPawn)
    lastDiag.pawn_name = full
    if utils.isMenuPawnName(full) then
        lastDiag.in_world = false
        lastDiag.world_key = nil
        return false
    end
    local world = utils.getWorld(localPawn)
    if utils.isValid(world) then
        local worldName = utils.getFullName(world)
        lastDiag.world_name = worldName
        if utils.isMenuOrLobbyWorldName(worldName) then
            lastDiag.in_world = false
            lastDiag.world_key = nil
            return false
        end
    end
    -- Require a readable world location so we do not join lobby on a dead pawn.
    local loc = utils.getActorLocation(localPawn)
    if loc == nil then
        lastDiag.in_world = false
        lastDiag.world_key = nil
        return false
    end
    lastDiag.in_world = true
    lastDiag.world_key = utils.worldKey(localPawn)
    return true
end

local function sameWorldAsLocal(pawn)
    if not utils.isValid(localPawn) or not utils.isValid(pawn) then
        return false
    end
    local localKey = lastDiag.world_key or utils.worldKey(localPawn)
    local otherKey = utils.worldKey(pawn)
    if localKey and otherKey then
        return localKey == otherKey
    end
    local a = utils.getFullName(localPawn)
    local b = utils.getFullName(pawn)
    local la = a:match("([%w_]+%.PersistentLevel)")
    local lb = b:match("([%w_]+%.PersistentLevel)")
    if la and lb then
        return la == lb
    end
    -- Unknown world identity — keep the pawn (do not drop remotes).
    return true
end

local function controllerIsLocal(pc)
    if not utils.isValid(pc) then return false end
    local ok, flag = pcall(function()
        if pc.IsLocalPlayerController ~= nil then
            return pc:IsLocalPlayerController()
        end
        return nil
    end)
    if ok and flag == true then
        return true
    end
    ok, flag = pcall(function()
        if pc.IsLocalController ~= nil then
            return pc:IsLocalController()
        end
        return nil
    end)
    if ok and flag == true then
        return true
    end
    return false
end

local function pawnFromController(pc)
    if not utils.isValid(pc) then return nil end
    -- Match InvalidItemCleanup: prefer raw Pawn props (SN2-friendly).
    local pawn = utils.safeGet(pc, "Pawn")
    if utils.isValid(pawn) then return pawn end
    pawn = utils.safeGet(pc, "AcknowledgedPawn")
    if utils.isValid(pawn) then return pawn end
    local ok, k2 = pcall(function() return pc:K2_GetPawn() end)
    if ok and utils.isValid(k2) then return k2 end
    return nil
end

local function findAllOf(className)
    local ok, objs = pcall(FindAllOf, className)
    if not ok or type(objs) ~= "table" then
        return nil, 0
    end
    local n = 0
    for _ in pairs(objs) do
        n = n + 1
    end
    return objs, n
end

local function resolveLocalPawn()
    local function accept(pawn)
        if not utils.isValid(pawn) then return nil end
        local full = utils.getFullName(pawn)
        if utils.isMenuPawnName(full) then
            return nil
        end
        markPawn(pawn, true)
        return pawn
    end

    -- Drop stale menu pawns between map transitions.
    if utils.isValid(localPawn) and utils.isMenuPawnName(utils.getFullName(localPawn)) then
        trackedPawns[localPawn] = nil
        localPawn = nil
    end

    local okHelpers, UEHelpers = pcall(require, "UEHelpers")
    if okHelpers and UEHelpers then
        if UEHelpers.GetPlayer then
            local pawn = accept(UEHelpers.GetPlayer())
            if pawn then
                return pawn
            end
        end
        if UEHelpers.GetPlayerController then
            local pc = UEHelpers.GetPlayerController()
            local pawn = accept(pawnFromController(pc))
            if pawn then
                return pawn
            end
        end
    end

    local pcCount = 0
    local found = nil
    for _, className in ipairs(CONTROLLER_CLASSES) do
        local pcs, n = findAllOf(className)
        pcCount = pcCount + n
        if pcs then
            for _, pc in pairs(pcs) do
                if utils.isValid(pc) then
                    local pawn = pawnFromController(pc)
                    if utils.isValid(pawn) and not utils.isMenuPawnName(utils.getFullName(pawn)) then
                        local isLocal = controllerIsLocal(pc)
                        if isLocal or found == nil then
                            markPawn(pawn, true)
                            found = pawn
                            if isLocal then
                                lastDiag.pc = pcCount
                                return pawn
                            end
                        else
                            markPawn(pawn, false)
                        end
                    end
                end
            end
        end
    end
    lastDiag.pc = pcCount
    if found then
        localPawn = found
        return found
    end
    -- Keep last known non-menu pawn across a single failed tick (map streaming).
    if utils.isValid(localPawn) and not utils.isMenuPawnName(utils.getFullName(localPawn)) then
        return localPawn
    end
    localPawn = nil
    return nil
end

local function scanCharacters()
    local total = 0
    for _, className in ipairs(CHARACTER_CLASSES) do
        local objs, n = findAllOf(className)
        total = total + n
        if objs then
            for _, pawn in pairs(objs) do
                if utils.isValid(pawn) then
                    local existing = trackedPawns[pawn]
                    if existing == nil then
                        -- Never invent a local from a bare character scan.
                        markPawn(pawn, false)
                    end
                end
            end
        end
    end
    lastDiag.chars = total
end

local function fstringToLua(value)
    if value == nil then return nil end
    if type(value) == "string" then
        if value ~= "" and value ~= "None" then
            return value
        end
        return nil
    end
    if type(value) == "userdata" then
        local ok, s = pcall(function()
            if value.ToString ~= nil then
                return value:ToString()
            end
            return tostring(value)
        end)
        if ok and type(s) == "string" and s ~= "" and s ~= "None" then
            return s
        end
    end
    return nil
end

local function firstNonEmpty(...)
    for i = 1, select("#", ...) do
        local v = select(i, ...)
        if type(v) == "string" and v ~= "" then
            return v
        end
    end
    return nil
end

local function nameFromPlayerState(ps)
    if not utils.isValid(ps) then return nil end

    local ok, name = utils.callIfPresentReturning(ps, "GetPlayerName")
    if ok then
        local s = fstringToLua(name)
        if s then return s end
    end

    for _, prop in ipairs({
        "PlayerNamePrivate",
        "PlayerName",
        "SteamName",
        "PersonaName",
        "CachedPlayerName",
    }) do
        local s = fstringToLua(utils.safeGet(ps, prop))
        if s then return s end
    end
    return nil
end

local function nameFromController(pc)
    if not utils.isValid(pc) then return nil end
    local ok, name = utils.callIfPresentReturning(pc, "GetPlayerName")
    if ok then
        local s = fstringToLua(name)
        if s then return s end
    end
    local ps = utils.safeGet(pc, "PlayerState")
    return nameFromPlayerState(ps)
end

local function trySteamOnlineSubsystem()
    local classNames = {
        "SteamOnlineSubsystem",
        "OnlineSubsystemSteam",
        "OnlineSubsystem",
    }
    for _, className in ipairs(classNames) do
        local objs = findAllOf(className)
        if objs then
            for _, obj in pairs(objs) do
                if utils.isValid(obj) then
                    for _, method in ipairs({
                        "GetPlayerNickname",
                        "GetPersonaName",
                        "GetSteamPersonaName",
                    }) do
                        local mok, result = utils.callIfPresentReturning(obj, method)
                        if mok then
                            local s = fstringToLua(result)
                            if s then return s end
                        end
                    end
                end
            end
        end
    end
    return nil
end

local function controllerForPawn(pawn)
    if not utils.isValid(pawn) then return nil end
    local pc = utils.safeGet(pawn, "Controller")
    if utils.isValid(pc) then return pc end
    pc = utils.safeGet(pawn, "PlayerController")
    if utils.isValid(pc) then return pc end

    for _, className in ipairs(CONTROLLER_CLASSES) do
        local pcs = findAllOf(className)
        if pcs then
            for _, candidate in pairs(pcs) do
                if utils.isValid(candidate) and pawnFromController(candidate) == pawn then
                    return candidate
                end
            end
        end
    end
    return nil
end

local function displayNameFor(pawn, isLocal)
    local pc = controllerForPawn(pawn)
    local fromPc = nameFromController(pc)
    local ps = utils.safeGet(pawn, "PlayerState")
    local fromPs = nameFromPlayerState(ps)
    local fromOss = nil
    if isLocal then
        fromOss = trySteamOnlineSubsystem()
    end

    local name = firstNonEmpty(fromPs, fromPc, fromOss)
    if name and not looksLikeObjectPath(name) then
        return name
    end

    -- Last resort: still return something for diagnostics, but callers should
    -- treat object-path names as unpublishable / weak match keys.
    local full = utils.getFullName(pawn)
    if type(full) == "string" and full ~= "" then
        return full
    end
    return "unknown"
end

local function playerIdFor(pawn)
    if not utils.isValid(pawn) then return nil end
    local ps = utils.safeGet(pawn, "PlayerState")
    if not utils.isValid(ps) then
        local pc = controllerForPawn(pawn)
        if utils.isValid(pc) then
            ps = utils.safeGet(pc, "PlayerState")
        end
    end
    if utils.isValid(ps) then
        local pid = utils.safeGet(ps, "PlayerId")
        if type(pid) == "number" and pid > 0 then
            return math.floor(pid)
        end
    end
    return nil
end

function M.install()
    NotifyOnNewObject(PLAYER_BP, function(player)
        if not utils.isValid(player) then return end
        -- New player chars start as remote until refresh reclassifies via controller.
        markPawn(player, false)
    end)
end

function M.refresh()
    resolveLocalPawn()
    scanCharacters()

    -- Also discover pawns from replicated PlayerState actors (including players piloting vehicles).
    local pStates = findAllOf("PlayerState")
    if pStates then
        for _, ps in pairs(pStates) do
            if utils.isValid(ps) then
                local pawn = utils.safeGet(ps, "PawnPrivate")
                if utils.isValid(pawn) and trackedPawns[pawn] == nil then
                    markPawn(pawn, false)
                end
            end
        end
    end

    for _, className in ipairs(CONTROLLER_CLASSES) do
        local pcs = findAllOf(className)
        if pcs then
            for _, pc in pairs(pcs) do
                if utils.isValid(pc) then
                    local pawn = pawnFromController(pc)
                    if utils.isValid(pawn) then
                        local isLocal = controllerIsLocal(pc)
                        if not isLocal and localPawn ~= nil and pawn == localPawn then
                            isLocal = true
                        end
                        markPawn(pawn, isLocal)
                    end
                end
            end
        end
    end

    evaluateInWorld()

    local tracked = 0
    local localOk = false
    for pawn, info in pairs(trackedPawns) do
        if not utils.isValid(pawn) then
            trackedPawns[pawn] = nil
        elseif utils.isMenuPawnName(utils.getFullName(pawn)) then
            trackedPawns[pawn] = nil
        elseif lastDiag.in_world and not sameWorldAsLocal(pawn) then
            if not (info and info.is_local) then
                trackedPawns[pawn] = nil
            end
        else
            tracked = tracked + 1
            if info and info.is_local then
                localPawn = pawn
                localOk = true
            end
        end
    end
    lastDiag.tracked = tracked
    lastDiag.local_ok = localOk
end

--- Returns list of { pawn, is_local, x, y, z, name, steam_name, address }
function M.snapshot()
    M.refresh()
    local out = {}
    if not lastDiag.in_world then
        return out
    end
    for pawn, info in pairs(trackedPawns) do
        if utils.isValid(pawn) and sameWorldAsLocal(pawn) then
            local loc = utils.getActorLocation(pawn)
            if loc ~= nil and loc.X ~= nil then
                local isLocal = info and info.is_local == true
                local name = displayNameFor(pawn, isLocal)
                -- Skip nameless NPCs / vehicles that slipped through (path-only names
                -- and no player controller). Keep local even if name is weak.
                local pc = controllerForPawn(pawn)
                if isLocal or utils.isValid(pc) or not looksLikeObjectPath(name) then
                    local steam = name
                    if looksLikeObjectPath(steam) then
                        steam = nil
                    end
                    table.insert(out, {
                        pawn = pawn,
                        is_local = isLocal,
                        player_id = playerIdFor(pawn),
                        x = loc.X,
                        y = loc.Y,
                        z = loc.Z,
                        name = name,
                        steam_name = steam or name,
                        address = info and info.address or utils.getAddress(pawn),
                        world_key = info and info.world_key or utils.worldKey(pawn),
                    })
                end
            end
        end
    end
    return out
end

function M.inWorld()
    M.refresh()
    return lastDiag.in_world == true
end

function M.getLocal()
    M.refresh()
    if not lastDiag.in_world or not utils.isValid(localPawn) then
        return nil
    end
    local loc = utils.getActorLocation(localPawn)
    if loc == nil then return nil end
    local name = displayNameFor(localPawn, true)
    return {
        pawn = localPawn,
        is_local = true,
        x = loc.X,
        y = loc.Y,
        z = loc.Z,
        name = name,
        steam_name = name,
        address = utils.getAddress(localPawn),
        world_key = lastDiag.world_key,
    }
end

function M.diagnostics()
    return {
        pc = lastDiag.pc,
        chars = lastDiag.chars,
        tracked = lastDiag.tracked,
        local_ok = lastDiag.local_ok,
        in_world = lastDiag.in_world,
        world_key = lastDiag.world_key,
        pawn_name = lastDiag.pawn_name,
        world_name = lastDiag.world_name,
    }
end

function M.normalizeName(name)
    if name == nil then return "" end
    local s = tostring(name)
    -- Strip Discord-style clan tags / brackets: "addi-4th [tag]" → "addi-4th"
    s = s:gsub("%s*%b[]", "")
    s = s:gsub("^%s+", ""):gsub("%s+$", ""):lower()
    -- Drop object-path noise if somehow passed in
    if s:find("/", 1, true) then
        local leaf = s:match("([^/%.]+)$")
        if leaf then s = leaf end
    end
    return s
end

return M

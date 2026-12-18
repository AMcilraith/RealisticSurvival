local M = {}

local unpackArgs = table.unpack or unpack

M.ENV_SURFACE = 0
M.ENV_UNDERWATER = 1
M.ENV_INTERIOR = 2
M.ENV_VEHICLE = 3

M.RADIO_TX = 1
M.RADIO_VEHICLE = 2
M.RADIO_BASE = 4

M.MOD_TAG = "[ProximityVoice]"

function M.log(message)
    print(string.format("%s %s\n", M.MOD_TAG, tostring(message)))
end

function M.modRoot()
    local src = debug.getinfo(1, "S").source
    local dir = src:match("@(.+[\\/])") or ""
    return dir:gsub("[\\/]Scripts[\\/]?$", "")
end

--- Only unwrap true Lua soft/weak wrappers (Get/get as a Lua function).
--- Do NOT probe value.Get on UObjects — __index returns a UFunction userdata and
--- calling it nukes the reference (chars found but tracked stays 0).
function M.unwrap(value)
    if value == nil then return nil end
    local ok, got = pcall(function()
        if type(value.get) == "function" then
            return value:get()
        end
        if type(value.Get) == "function" then
            return value:Get()
        end
        return value
    end)
    if ok and got ~= nil then
        return got
    end
    return value
end

function M.isValid(object)
    if object == nil then return false end
    -- Soft type gate: calling methods on non-UObject tables blows up differently.
    local t = type(object)
    if t ~= "userdata" and t ~= "table" then
        return false
    end
    local ok, valid = pcall(function()
        return object:IsValid()
    end)
    return ok and valid == true
end

function M.safeGet(object, property)
    if not M.isValid(object) then return nil end
    local ok, value = pcall(function() return object[property] end)
    if not ok or value == nil then return nil end
    -- Never unwrap / re-call UFunction userdata via colon; that yields
    -- "Tried calling a member function but the UObject instance is nullptr".
    if type(value) == "userdata" then
        local nameOk, full = pcall(function() return tostring(value) end)
        if nameOk and type(full) == "string" and full:find("UFunction", 1, true) then
            return nil
        end
    end
    return M.unwrap(value)
end

function M.getPlayerPawn(pc)
    if not M.isValid(pc) then return nil end
    -- Prefer property reads first (SN2 PlayerController is happier than K2_GetPawn).
    local pawn = M.safeGet(pc, "Pawn")
    if M.isValid(pawn) then return pawn end
    pawn = M.safeGet(pc, "AcknowledgedPawn")
    if M.isValid(pawn) then return pawn end
    local ok, k2 = pcall(function() return pc:K2_GetPawn() end)
    if ok and M.isValid(k2) then return k2 end
    return nil
end

function M.getAddress(object)
    if not M.isValid(object) then return nil end
    local ok, address = pcall(function() return object:GetAddress() end)
    return ok and address or nil
end

function M.getFullName(object)
    if not M.isValid(object) then return "" end
    local ok, name = pcall(function() return object:GetFullName() end)
    return ok and name or ""
end

function M.getActorLocation(actor)
    if not M.isValid(actor) then return nil end
    local function asVec3(loc)
        if loc == nil then return nil end
        local x = loc.X or loc.x
        local y = loc.Y or loc.y
        local z = loc.Z or loc.z
        if type(x) ~= "number" or type(y) ~= "number" or type(z) ~= "number" then
            return nil
        end
        -- Reject NaN / absurd values that would break distance.
        if x ~= x or y ~= y or z ~= z then
            return nil
        end
        return { X = x, Y = y, Z = z }
    end

    local ok, loc = pcall(function() return actor:K2_GetActorLocation() end)
    if ok then
        local v = asVec3(loc)
        if v then return v end
    end
    -- World-space component location only — never RelativeLocation (local to parent ≈ 0).
    local root = M.safeGet(actor, "RootComponent")
    if M.isValid(root) then
        ok, loc = pcall(function() return root:K2_GetComponentLocation() end)
        if ok then
            local v = asVec3(loc)
            if v then return v end
        end
    end
    return nil
end

function M.getWorld(object)
    if not M.isValid(object) then return nil end
    local ok, world = pcall(function() return object:GetWorld() end)
    if ok and M.isValid(world) then
        return world
    end
    local cur = object
    for _ = 1, 10 do
        local outer = M.safeGet(cur, "Outer")
        if not M.isValid(outer) then
            break
        end
        local name = M.getFullName(outer)
        if type(name) == "string" then
            local lower = name:lower()
            if lower:find("world ", 1, true) or lower:match("^world ") then
                return outer
            end
        end
        cur = outer
    end
    return nil
end

function M.worldKey(object)
    if not M.isValid(object) then return nil end
    local world = M.getWorld(object)
    if M.isValid(world) then
        local addr = M.getAddress(world)
        if addr then return "w:" .. tostring(addr) end
        local name = M.getFullName(world)
        if type(name) == "string" and name ~= "" then
            return "n:" .. name
        end
    end
    local full = M.getFullName(object)
    if type(full) == "string" then
        local level = full:match("([%w_]+%.PersistentLevel)")
        if level then
            return "l:" .. level
        end
    end
    return nil
end

function M.isMenuOrLobbyWorldName(name)
    -- Unknown/empty is NOT menu — requiring a name previously stuck in-world detection.
    if type(name) ~= "string" or name == "" then
        return false
    end
    local lower = name:lower()
    local markers = {
        "mainmenu",
        "clientlobby",
        "frontend",
        "entrylevel",
        "titlescreen",
        "bp_mainmenupawn",
        "mainmenupawn",
    }
    for _, m in ipairs(markers) do
        if lower:find(m, 1, true) then
            return true
        end
    end
    return false
end

function M.isMenuPawnName(name)
    if type(name) ~= "string" or name == "" then
        return false
    end
    local lower = name:lower()
    return lower:find("mainmenupawn", 1, true) ~= nil
        or lower:find("clientlobbypawn", 1, true) ~= nil
        or lower:find("menupawn", 1, true) ~= nil
        or lower:find("bp_mainmenu", 1, true) ~= nil
end

-- True for gameplay player pawns (local or remote). Rejects menu pawns only.
function M.isGameplayPlayerName(name)
    if type(name) ~= "string" or name == "" then
        return false
    end
    if M.isMenuPawnName(name) or M.isMenuOrLobbyWorldName(name) then
        return false
    end
    local lower = name:lower()
    if lower:find("sn2playercharacter", 1, true) then
        return true
    end
    if lower:find("playercharacter", 1, true) then
        return true
    end
    if lower:find("tadpole", 1, true) or lower:find("seafrog", 1, true) or lower:find("submarine", 1, true) then
        return true
    end
    -- Broad fallback: any Character that is not a menu pawn (local PC resolution).
    if lower:find("character", 1, true) then
        return true
    end
    return false
end

function M.dist3D(a, b)
    if a == nil or b == nil then return math.huge end
    local dx, dy, dz = a.X - b.X, a.Y - b.Y, a.Z - b.Z
    return math.sqrt(dx * dx + dy * dy + dz * dz)
end

local function looksLikeMethodName(functionName)
    if type(functionName) ~= "string" or functionName == "" then
        return false
    end
    -- Skip property-style names (bIsSwimming, WaterDepth, …). Calling those as
    -- UFunctions is what produces the UE4SS nullptr member-call errors.
    if functionName:sub(1, 1) == "b" and functionName:sub(2, 2):match("%u") then
        return false
    end
    return functionName:match("^Is%u")
        or functionName:match("^Get%u")
        or functionName:match("^Has%u")
        or functionName:match("^Can%u")
        or false
end

function M.callIfPresentReturning(object, functionName, ...)
    if not M.isValid(object) or not looksLikeMethodName(functionName) then
        return false, nil
    end
    local args = { ... }
    local ok, result = pcall(function()
        local fn = object[functionName]
        if fn == nil then
            return nil
        end
        return fn(object, unpackArgs(args))
    end)
    if not ok then
        return false, nil
    end
    return true, result
end

--- Minimal TOML loader for flat keys + [section] string maps (no nested tables/arrays).
function M.loadToml(path)
    local result = { user_map = {} }
    local f = io.open(path, "r")
    if not f then
        return nil, "cannot open " .. tostring(path)
    end

    local section = nil
    for line in f:lines() do
        line = line:match("^%s*(.-)%s*$") or ""
        if line ~= "" and not line:match("^#") then
            local sec = line:match("^%[([%w_]+)%]$")
            if sec then
                section = sec
                if sec == "user_map" and type(result.user_map) ~= "table" then
                    result.user_map = {}
                end
            else
                local key, raw = line:match("^([%w_]+)%s*=%s*(.+)$")
                local qkey, qraw = line:match("^\"([^\"]+)\"%s*=%s*(.+)$")
                if not key and qkey then
                    key, raw = qkey, qraw
                end
                if key and raw then
                    raw = raw:match("^%s*(.-)%s*$")
                    local value
                    if raw:match("^\"") then
                        value = raw:match("^\"(.*)\"$") or raw
                    elseif raw == "true" then
                        value = true
                    elseif raw == "false" then
                        value = false
                    elseif tonumber(raw) then
                        value = tonumber(raw)
                    else
                        value = raw
                    end
                    if section == "user_map" then
                        result.user_map[key] = tostring(value)
                    elseif section == nil then
                        result[key] = value
                    else
                        result[section] = result[section] or {}
                        result[section][key] = value
                    end
                end
            end
        end
    end
    f:close()
    return result
end

function M.parseUInt64(str)
    if str == nil then return nil end
    local s = tostring(str):match("^%s*(.-)%s*$")
    if s == nil or s == "" or not s:match("^%d+$") then
        return nil
    end
    -- Discord snowflakes exceed IEEE-754's exact integer range. Keep the
    -- decimal representation intact through Lua and parse it in native C++.
    return s
end

return M

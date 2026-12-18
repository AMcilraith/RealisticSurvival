--[[
  bridge.lua — Call PV_* registered by the UE4SS C++ mod (preferred).

  Shared contract: ProximityVoice/native/include/proximity_voice_api.h

  UE4SS Game builds typically do NOT include LuaJIT FFI. The C++ mod
  (dlls/main.dll with start_mod/uninstall_mod) registers globals:
    PV_Init, PV_Tick, PV_SetLocalState, ... PV_IsNativeReady
]]

local utils = require("utils")

local M = {}

local available = false
local degradedReason = "not initialized"
local api = {}
local hasIdentityApi = false
local usingCppMod = false

local function stub(_name)
    return function(...)
        return nil
    end
end

local function installStubs(reason)
    available = false
    hasIdentityApi = false
    usingCppMod = false
    degradedReason = reason or "native DLL unavailable"
    api.PV_Init = function(_) return 1 end
    api.PV_Shutdown = stub("PV_Shutdown")
    api.PV_Tick = stub("PV_Tick")
    api.PV_SetLocalState = stub("PV_SetLocalState")
    api.PV_SetRemotePose = stub("PV_SetRemotePose")
    api.PV_ClearRemotePose = stub("PV_ClearRemotePose")
    api.PV_SetRadio = stub("PV_SetRadio")
    api.PV_SetRadioKey = stub("PV_SetRadioKey")
    api.PV_SetSelfMute = stub("PV_SetSelfMute")
    api.PV_GetStatus = function() return "" end
    api.PV_SetLocalSteamName = stub("PV_SetLocalSteamName")
    api.PV_GetLocalDiscordName = function() return "" end
    api.PV_GetLobbyMembers = function() return "" end
    api.PV_SetInWorld = stub("PV_SetInWorld")
    utils.log("bridge degraded: " .. degradedReason)
end

local function bindGlobal(name)
    local fn = _G[name]
    if type(fn) == "function" then
        return fn
    end
    return nil
end

local function tryCppModApi()
    if type(_G.PV_IsNativeReady) ~= "function" and type(_G.PV_Tick) ~= "function" then
        return false, "UE4SS C++ mod has not registered PV_* (rebuild dlls/main.dll against RE-UE4SS)"
    end

    api.PV_Init = bindGlobal("PV_Init") or function(_) return 0 end
    api.PV_Shutdown = bindGlobal("PV_Shutdown") or stub("PV_Shutdown")
    api.PV_Tick = bindGlobal("PV_Tick") or stub("PV_Tick")
    api.PV_SetLocalState = bindGlobal("PV_SetLocalState") or stub("PV_SetLocalState")
    api.PV_SetRemotePose = bindGlobal("PV_SetRemotePose") or stub("PV_SetRemotePose")
    api.PV_ClearRemotePose = bindGlobal("PV_ClearRemotePose") or stub("PV_ClearRemotePose")
    api.PV_SetRadio = bindGlobal("PV_SetRadio") or stub("PV_SetRadio")
    api.PV_SetRadioKey = bindGlobal("PV_SetRadioKey") or stub("PV_SetRadioKey")
    api.PV_SetSelfMute = bindGlobal("PV_SetSelfMute") or stub("PV_SetSelfMute")
    api.PV_GetStatus = bindGlobal("PV_GetStatus") or function() return "" end
    api.PV_SetLocalSteamName = bindGlobal("PV_SetLocalSteamName") or stub("PV_SetLocalSteamName")
    api.PV_GetLocalDiscordName = bindGlobal("PV_GetLocalDiscordName") or function() return "" end
    api.PV_GetLobbyMembers = bindGlobal("PV_GetLobbyMembers") or function() return "" end
    api.PV_SetInWorld = bindGlobal("PV_SetInWorld") or stub("PV_SetInWorld")
    api.PV_PollRadioKey = bindGlobal("PV_PollRadioKey")
    api.PV_IsKeyDown = bindGlobal("PV_IsKeyDown")
    hasIdentityApi = true
    available = true
    usingCppMod = true
    degradedReason = nil
    utils.log("using UE4SS C++ mod PV_* Lua API (no FFI)")
    return true
end

function M.init(modRoot, configPath)
    local ok, reason = tryCppModApi()
    if not ok then
        installStubs(reason)
        utils.log("voice disabled until dlls/main.dll is a UE4SS C++ mod (RE-UE4SS + Discord SDK)")
        return false
    end

    local path = configPath or ((modRoot or utils.modRoot()) .. "/config.toml")
    path = path:gsub("\\", "/")
    local rc = api.PV_Init(path)
    if rc ~= 0 and rc ~= nil then
        utils.log(string.format("PV_Init returned %s for %s", tostring(rc), path))
        return false
    end
    utils.log("voice bridge ready (cpp-mod)")
    return true
end

function M.available()
    return available
end

-- Alias used by main.lua status logging.
function M.isAvailable()
    return available
end

function M.degradedReason()
    return degradedReason
end

function M.hasIdentity()
    return available and hasIdentityApi
end

function M.tick()
    if available then api.PV_Tick() end
end

function M.setLocalState(x, y, z, env, radio)
    if available then
        local flags = type(radio) == "number" and radio or ((radio and 1) or 0)
        api.PV_SetLocalState(x, y, z, env, flags)
    end
end

function M.setRemotePose(userId, x, y, z, env, radio)
    if not available then return end
    local flags = type(radio) == "number" and radio or ((radio and 1) or 0)
    api.PV_SetRemotePose(tostring(userId), x, y, z, env, flags)
end

function M.clearRemotePose(userId)
    if available then api.PV_ClearRemotePose(tostring(userId)) end
end

function M.setRadio(ptt)
    if available then
        local flags = type(ptt) == "number" and ptt or ((ptt and 1) or 0)
        api.PV_SetRadio(flags)
    end
end

function M.setRadioKey(key)
    if available and api.PV_SetRadioKey and key then
        api.PV_SetRadioKey(tostring(key))
    end
end

function M.setSelfMute(muted)
    if available and api.PV_SetSelfMute then
        api.PV_SetSelfMute(muted and 1 or 0)
    end
end

function M.setInWorld(inWorld)
    if available and api.PV_SetInWorld then
        api.PV_SetInWorld(inWorld and 1 or 0)
    end
end

function M.pollRadioKey()
    if available and type(api.PV_PollRadioKey) == "function" then
        local ok, v = pcall(api.PV_PollRadioKey)
        if ok then
            return v == 1 or v == true
        end
    end
    return nil
end

function M.isKeyDown(vk)
    if available and type(api.PV_IsKeyDown) == "function" then
        local ok, v = pcall(api.PV_IsKeyDown, vk)
        if ok then
            return v == 1 or v == true
        end
    end
    return nil
end

function M.getStatus()
    if not available then return degradedReason or "down" end
    local s = api.PV_GetStatus()
    if type(s) == "string" then return s end
    return "ok"
end

function M.getLocalDiscordUserId()
    local status = M.getStatus()
    if type(status) ~= "string" then return "" end
    return status:match("%f[%w]me=(%d+)") or ""
end

function M.setLocalSteamName(name)
    if available and hasIdentityApi and name then
        api.PV_SetLocalSteamName(tostring(name))
    end
end

function M.getLocalDiscordName()
    if not available or not hasIdentityApi then return "" end
    local s = api.PV_GetLocalDiscordName()
    return type(s) == "string" and s or ""
end

function M.getLobbyMembersRaw()
    if not available or not hasIdentityApi then return "" end
    local s = api.PV_GetLobbyMembers()
    return type(s) == "string" and s or ""
end

function M.parseLobbyMembers(raw)
    local members = {}
    if type(raw) ~= "string" or raw == "" then
        return members
    end
    for line in raw:gmatch("[^\r\n]+") do
        local id, discordName, steamName = line:match("^([^\t]+)\t([^\t]*)\t?(.*)$")
        if id then
            members[#members + 1] = {
                id = id,
                discord_name = discordName or "",
                steam_name = steamName or "",
            }
        end
    end
    return members
end

function M.getLobbyMembers()
    return M.parseLobbyMembers(M.getLobbyMembersRaw())
end

return M

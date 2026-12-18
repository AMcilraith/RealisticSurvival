local utils = require("utils")
local bridge = require("bridge")

local M = {}

local cachedPollRadioKey = rawget(_G, "PV_PollRadioKey")
local cachedIsKeyDown = rawget(_G, "PV_IsKeyDown")

local pttHeld = false
local keyLabel = "LALT"
local keyCandidates = { "LeftAlt" }
local virtualKeys = { 0x12, 0xA4, 0xA5 }
local pollMode = false
local installed = false
local lastReported = false
local currentConfigKey = nil

-- Mute hotkey edge detection
local muteKeyLabel = "M"
local muteKeyCandidates = { "M" }
local muteVirtualKeys = { string.byte("M") }
local muteWasDown = false

-- Map config tokens → UE4SS Key enum name candidates (tried in order).
local KEY_RESOLUTIONS = {
    ALT = { "LeftAlt", "RightAlt", "Left_Alt", "Right_Alt", "ALT", "Alt" },
    LALT = { "LeftAlt", "Left_Alt", "LALT", "LeftAlternate" },
    RALT = { "RightAlt", "Right_Alt", "RALT", "RightAlternate" },
    LEFTALT = { "LeftAlt", "Left_Alt" },
    RIGHTALT = { "RightAlt", "Right_Alt" },
    R = { "R" },
    V = { "V" },
    T = { "T" },
    B = { "B" },
    M = { "M" },
    F13 = { "F13" },
}

local VK_RESOLUTIONS = {
    ALT = { 0x12, 0xA4, 0xA5 },
    LALT = { 0xA4, 0x12 },
    RALT = { 0xA5, 0x12 },
    LEFTALT = { 0xA4, 0x12 },
    RIGHTALT = { 0xA5, 0x12 },
    F13 = { 0x7C },
}

local function resolveCandidates(name)
    local raw = tostring(name or "LALT")
    local upper = raw:upper():gsub("[%s_%-]", "")
    local list = KEY_RESOLUTIONS[upper]
    if list then
        return list, upper
    end
    return { raw, upper, raw:sub(1, 1):upper() .. raw:sub(2) }, upper
end

local function resolveVirtualKeys(label)
    local vks = VK_RESOLUTIONS[label]
    if vks then
        return vks
    end
    local fn = label:match("^F(%d+)$")
    if fn then
        local n = tonumber(fn)
        if n and n >= 1 and n <= 24 then
            return { 0x70 + (n - 1) }
        end
    end
    if #label == 1 then
        local c = label:byte(1)
        if c then
            return { c }
        end
    end
    return {}
end

local function keyEnumValue(candidate)
    local KeyEnum = rawget(_G, "Key")
    if type(KeyEnum) ~= "table" then
        return nil, candidate
    end
    if KeyEnum[candidate] ~= nil then
        return KeyEnum[candidate], candidate
    end
    return nil, candidate
end

local function configurePtt(configKey)
    keyCandidates, keyLabel = resolveCandidates(configKey or "LALT")
    virtualKeys = resolveVirtualKeys(keyLabel)
    currentConfigKey = keyLabel
    pollMode = true

    if type(RegisterKeyBind) == "function" then
        for _, candidate in ipairs(keyCandidates) do
            local keyCode = keyEnumValue(candidate)
            if keyCode ~= nil then
                pcall(RegisterKeyBind, keyCode, function()
                    pttHeld = true
                end)
                pcall(function()
                    if RegisterKeyBindRelease ~= nil then
                        RegisterKeyBindRelease(keyCode, function()
                            pttHeld = false
                        end)
                    end
                end)
            end
        end
    end
end

--- Try UE4SS RegisterKeyBind / Key enum; fall back to IsKeyDown polling.
function M.install(configKey)
    if installed then
        return
    end
    installed = true
    configurePtt(configKey or "LALT")
    utils.log(string.format(
        "radio PTT polling UE + Win32 for %s (%s)",
        keyLabel,
        table.concat(keyCandidates, ",")
    ))
end

--- Live-rebind radio PTT (Mod Settings / config change).
function M.setKey(configKey)
    local _, label = resolveCandidates(configKey or "LALT")
    if installed and label == currentConfigKey then
        return false
    end
    if not installed then
        M.install(configKey)
        return true
    end
    configurePtt(configKey)
    utils.log(string.format("radio PTT rebound to %s", keyLabel))
    return true
end

function M.setMuteKey(configKey)
    local candidates, label = resolveCandidates(configKey or "M")
    muteKeyCandidates = candidates
    muteKeyLabel = label
    muteVirtualKeys = resolveVirtualKeys(label)
    if #muteVirtualKeys == 0 and #label == 1 then
        muteVirtualKeys = { string.byte(label) }
    end
end

local function pollWin32(vks)
    if not vks or #vks == 0 then
        return nil
    end
    local fn = cachedIsKeyDown or rawget(_G, "PV_IsKeyDown")
    for _, virtualKey in ipairs(vks) do
        if type(fn) == "function" then
            local ok, down = pcall(fn, virtualKey)
            if ok and (down == true or down == 1) then
                return true
            end
        else
            local bDown = bridge.isKeyDown(virtualKey)
            if bDown == true then
                return true
            end
        end
    end
    return false
end

local function pollIsKeyDown(candidates)
    if type(IsKeyDown) ~= "function" then
        return nil
    end
    local anyKnown = false
    for _, candidate in ipairs(candidates) do
        local keyCode = keyEnumValue(candidate)
        if keyCode ~= nil then
            anyKnown = true
            local ok, down = pcall(IsKeyDown, keyCode)
            if ok and down == true then
                return true
            end
        else
            local ok, down = pcall(IsKeyDown, candidate)
            if ok then
                anyKnown = true
                if down == true then
                    return true
                end
            end
        end
    end
    if anyKnown then
        return false
    end
    return nil
end

function M.tick()
    local pollFn = cachedPollRadioKey or rawget(_G, "PV_PollRadioKey")
    if type(pollFn) == "function" then
        local ok, v = pcall(pollFn)
        if ok and (v == 1 or v == true) then
            pttHeld = true
        elseif ok then
            pttHeld = false
        end
    else
        local bPoll = bridge.pollRadioKey()
        if bPoll ~= nil then
            pttHeld = bPoll == true
        else
            local nativeDown = pollWin32(virtualKeys)
            local ueDown = nil
            if pollMode or type(IsKeyDown) == "function" then
                ueDown = pollIsKeyDown(keyCandidates)
            end
            if nativeDown ~= nil or ueDown ~= nil then
                pttHeld = nativeDown == true or ueDown == true
            end
        end
    end
    if pttHeld and not lastReported then
        utils.log(string.format("radio PTT pressed (%s)", keyLabel))
        M.setNativePushToTalk(true)
    elseif not pttHeld and lastReported then
        utils.log(string.format("radio PTT released (%s)", keyLabel))
        M.setNativePushToTalk(false)
    end
    lastReported = pttHeld
    return pttHeld
end

--- Drive Subnautica 2's native UUWEVoiceChatStatics:PushToTalkEnableVoice UFunction.
local cachedVoiceStatics = nil
function M.setNativePushToTalk(enable)
    pcall(function()
        if not utils.isValid(cachedVoiceStatics) and type(StaticFindObject) == "function" then
            cachedVoiceStatics = StaticFindObject("/Script/UWEVoiceChat.Default__UWEVoiceChatStatics")
        end
        if utils.isValid(cachedVoiceStatics) and cachedVoiceStatics.PushToTalkEnableVoice ~= nil then
            cachedVoiceStatics:PushToTalkEnableVoice(enable == true)
        end
    end)
end

--- Compose radio bitmask (RADIO_TX=1, RADIO_VEHICLE=2, RADIO_BASE=4) for a player.
function M.computeRadioFlags(txActive, env, loc, envMod)
    local flags = 0
    if txActive then
        flags = flags + utils.RADIO_TX
    end
    if env == utils.ENV_VEHICLE then
        flags = flags + utils.RADIO_VEHICLE
    elseif envMod and loc and envMod.isNearVehicleRadio(loc, 650.0) then
        flags = flags + utils.RADIO_VEHICLE
    end
    if envMod and loc and envMod.isNearBaseRadio(loc, 550.0) then
        flags = flags + utils.RADIO_BASE
    end
    return flags
end

--- Returns true once per press edge of the mute hotkey.
function M.tickMuteEdge()
    local nativeDown = pollWin32(muteVirtualKeys)
    local ueDown = pollIsKeyDown(muteKeyCandidates)
    local down = nativeDown == true or ueDown == true
    local edge = down and not muteWasDown
    muteWasDown = down
    return edge
end

function M.isPttHeld()
    return pttHeld == true
end

function M.getKeyName()
    return keyLabel
end

function M.getMuteKeyName()
    return muteKeyLabel
end

return M

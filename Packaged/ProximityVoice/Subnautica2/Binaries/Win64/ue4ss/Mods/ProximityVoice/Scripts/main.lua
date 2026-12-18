local utils = require("utils")
local players = require("players")
local environment = require("environment")
local radio = require("radio")
local bridge = require("bridge")
local mod_settings = require("mod_settings")

local MOD_ROOT = utils.modRoot()
local CONFIG_PATH = (MOD_ROOT .. "/config.toml"):gsub("\\", "/")

local config = {
    proximity_min = 500.0,
    proximity_max = 4000.0,
    underwater_max = 1800.0,
    interior_radius = 2500.0,
    cross_medium_attenuation = 0.25,
    radio_key = "ALT",
    mute_key = "M",
    tick_ms = 150,
    -- If game pawns cannot be mapped, still unmute Discord lobby peers (open-mic).
    lobby_voice_fallback = true,
    user_map = {},
}

local lastRemoteIds = {}
local tickCount = 0
local lastStatusLog = 0
local lastPublishedSteam = nil
local lastUnmappedLog = 0
local lastFallbackLog = 0
local lastLobbyDump = 0
local wasInWorld = false
local lastWorldLog = 0
local micMuted = false
local lastAppliedRadioKey = nil
local lastAppliedMuteKey = nil
local lastSeenSettingsMuted = nil

local function clearAllMappedRemotes()
    for id, _ in pairs(lastRemoteIds) do
        bridge.clearRemotePose(id)
    end
    lastRemoteIds = {}
end

local function applyMuteState(muted, reason)
    muted = muted and true or false
    if micMuted == muted then
        return
    end
    micMuted = muted
    mod_settings.setMuted(micMuted)
    bridge.setSelfMute(micMuted)
    if micMuted then
        bridge.setRadio(false)
    end
    utils.log(string.format("mic mute=%s (%s)", tostring(micMuted), tostring(reason or "settings")))
end

local function applyModSettings()
    local s, changed = mod_settings.poll()
    if s == nil then
        return
    end
    local radioToken = mod_settings.toNativeKeyToken(s.RadioKey or config.radio_key)
    if radioToken ~= lastAppliedRadioKey then
        lastAppliedRadioKey = radioToken
        config.radio_key = radioToken
        radio.setKey(radioToken)
        bridge.setRadioKey(radioToken)
        if changed then
            utils.log("radio key from Mod Settings: " .. tostring(radioToken))
        end
    end
    local muteToken = mod_settings.toNativeKeyToken(s.MuteKey or config.mute_key)
    if muteToken ~= lastAppliedMuteKey then
        lastAppliedMuteKey = muteToken
        config.mute_key = muteToken
        radio.setMuteKey(muteToken)
        if changed then
            utils.log("mute key from Mod Settings: " .. tostring(muteToken))
        end
    end
    -- Only apply Muted when the settings value itself changes (not on every poll),
    -- so the in-game MuteKey hotkey is not overwritten by a stale saved toggle.
    if s.Muted ~= nil and s.Muted ~= lastSeenSettingsMuted then
        lastSeenSettingsMuted = s.Muted
        applyMuteState(s.Muted, "mod settings")
    end
end

local function loadConfig()
    local parsed, err = utils.loadToml(CONFIG_PATH)
    if not parsed then
        utils.log("config load failed (" .. tostring(err) .. "); using defaults")
        return
    end
    for k, v in pairs(parsed) do
        if k ~= "user_map" then
            config[k] = v
        end
    end
    if type(parsed.user_map) == "table" then
        config.user_map = parsed.user_map
    end
    utils.log(string.format(
        "config: tick=%sms interior_radius=%s radio_key=%s app_id=%s lobby_fallback=%s",
        tostring(config.tick_ms),
        tostring(config.interior_radius),
        tostring(config.radio_key),
        tostring(config.discord_application_id or "?"),
        tostring(config.lobby_voice_fallback ~= false)
    ))
end

local function namesMatch(a, b)
    local na = players.normalizeName(a)
    local nb = players.normalizeName(b)
    if na == "" or nb == "" then
        return false
    end
    if na == nb then
        return true
    end
    -- Discord display may include clan tags already stripped by normalizeName;
    -- also allow substring when one name contains the other (min length 3).
    if #na >= 3 and #nb >= 3 and (na:find(nb, 1, true) or nb:find(na, 1, true)) then
        return true
    end
    return false
end

local function isPublishableSteamName(name)
    if type(name) ~= "string" or name == "" or name == "unknown" then
        return false
    end
    -- Reject UObject paths / BP class names published as "steam" identity.
    if name:find("/", 1, true) or name:find("PersistentLevel", 1, true) then
        return false
    end
    if name:match("^BP_") or name:match("_C$") then
        return false
    end
    return true
end

local function resolveFromUserMap(entry)
    if entry == nil then return nil end
    local map = config.user_map or {}
    local candidates = { entry.name, entry.steam_name }
    for _, candidate in ipairs(candidates) do
        if candidate and map[candidate] then
            return utils.parseUInt64(map[candidate]) or map[candidate]
        end
    end
    for name, mapped in pairs(map) do
        for _, candidate in ipairs(candidates) do
            if namesMatch(name, candidate) then
                return utils.parseUInt64(mapped) or mapped
            end
        end
    end
    return nil
end

local function resolveFromLobby(entry, lobbyMembers)
    if entry == nil or type(lobbyMembers) ~= "table" then
        return nil
    end
    -- Primary match: exact native APlayerState::PlayerId == FUWEVoiceChatClient::InternalPlayerId
    if entry.player_id ~= nil then
        local pidStr = tostring(entry.player_id)
        for _, member in ipairs(lobbyMembers) do
            if tostring(member.id) == pidStr then
                return utils.parseUInt64(member.id) or member.id
            end
        end
    end
    local steam = entry.steam_name or entry.name
    for _, member in ipairs(lobbyMembers) do
        if namesMatch(steam, member.steam_name) or namesMatch(steam, member.discord_name)
            or namesMatch(entry.name, member.steam_name) or namesMatch(entry.name, member.discord_name) then
            return utils.parseUInt64(member.id) or member.id
        end
    end
    return nil
end

local function resolveDiscordId(entry, lobbyMembers)
    local id = resolveFromLobby(entry, lobbyMembers)
    if id ~= nil then
        return id, "auto"
    end
    id = resolveFromUserMap(entry)
    if id ~= nil then
        return id, "user_map"
    end
    return nil, nil
end

local function isSelfLobbyMember(member, localDiscordId, localDiscordName)
    if member == nil then return false end
    if localDiscordId and localDiscordId ~= "" then
        return tostring(member.id or "") == tostring(localDiscordId)
    end
    if localDiscordName and localDiscordName ~= "" then
        if namesMatch(member.discord_name, localDiscordName) then
            return true
        end
        -- Discord display may include clan tags / suffixes; substring check on normalized forms.
        local a = players.normalizeName(member.discord_name)
        local b = players.normalizeName(localDiscordName)
        if a ~= "" and b ~= "" and (a:find(b, 1, true) or b:find(a, 1, true)) then
            return true
        end
    end
    return false
end

-- Do NOT invent mid-range poses for unmapped Discord peers. That glued them to a
-- fixed offset from the local player so gain never changed with movement. Unmapped
-- peers stay silent until a real world pawn pose is published (native mute-seeds only).
local function applyLobbyVoiceFallback(_seen, _lobbyMembers, _localPos, _localEnv)
    return 0
end

local function pushState()
    tickCount = tickCount + 1

    local inWorld = players.inWorld()
    if inWorld ~= wasInWorld then
        wasInWorld = inWorld
        if inWorld then
            utils.log("entered game world — enabling Discord lobby")
        else
            utils.log("left game world — leaving Discord lobby / clearing poses")
            clearAllMappedRemotes()
            lastPublishedSteam = nil
        end
    end
    bridge.setInWorld(inWorld)

    if not inWorld then
        bridge.setRadio(false)
        bridge.tick()
        if tickCount % 40 == 0 then
            local now = os.clock()
            if now - lastWorldLog > 15.0 then
                lastWorldLog = now
                local diag = players.diagnostics()
                utils.log(string.format(
                    "waiting for world tracked=%s local_ok=%s pawn=%s world=%s native=%s",
                    tostring(diag.tracked),
                    tostring(diag.local_ok),
                    tostring(diag.pawn_name or "?"),
                    tostring(diag.world_name or "?"),
                    bridge.isAvailable() and "up" or ("down:" .. tostring(bridge.degradedReason()))
                ))
            end
        end
        return
    end

    local ptt = radio.tick()
    if radio.tickMuteEdge() then
        applyMuteState(not micMuted, "mute hotkey")
    end
    applyModSettings()
    if micMuted then
        ptt = false
    end
    bridge.setRadio(ptt)

    local snap = players.snapshot()
    local lobbyMembers = bridge.getLobbyMembers()
    local seen = {}
    local interiorRadius = tonumber(config.interior_radius) or 2500.0
    local unmapped = {}
    local localPos = nil
    local localEnv = utils.ENV_SURFACE
    local snapLocal = 0
    local snapRemote = 0
    local distParts = {}

    for _, entry in ipairs(snap) do
        local locVec = { X = entry.x, Y = entry.y, Z = entry.z }
        local env = environment.classify(entry.pawn, locVec, interiorRadius)

        if entry.is_local then
            snapLocal = snapLocal + 1
            localPos = { x = entry.x, y = entry.y, z = entry.z }
            localEnv = env
            local steam = entry.steam_name or entry.name
            if isPublishableSteamName(steam) and steam ~= lastPublishedSteam then
                bridge.setLocalSteamName(steam)
                lastPublishedSteam = steam
                utils.log("published local player name='" .. tostring(steam) .. "'")
            end
            local localRadioFlags = radio.computeRadioFlags(ptt, env, locVec, environment)
            bridge.setRadio(localRadioFlags)
            bridge.setLocalState(entry.x, entry.y, entry.z, env, localRadioFlags)
        else
            snapRemote = snapRemote + 1
            local remoteRadioFlags = radio.computeRadioFlags(false, env, locVec, environment)
            local discordId, how = resolveDiscordId(entry, lobbyMembers)
            if discordId ~= nil then
                seen[tostring(discordId)] = true
                bridge.setRemotePose(discordId, entry.x, entry.y, entry.z, env, remoteRadioFlags)
                if localPos then
                    local d = utils.dist3D(
                        { X = localPos.x, Y = localPos.y, Z = localPos.z },
                        { X = entry.x, Y = entry.y, Z = entry.z }
                    )
                    distParts[#distParts + 1] = string.format("%s:%.0f", tostring(entry.name or "?"), d)
                end
            elseif entry.player_id ~= nil then
                -- Even before lobbyMembers populates, publish directly under APlayerState::PlayerId
                -- so native UWEVoiceChat client matching has immediate env & vehicle/base radio state.
                local pidKey = tostring(entry.player_id)
                seen[pidKey] = true
                bridge.setRemotePose(entry.player_id, entry.x, entry.y, entry.z, env, remoteRadioFlags)
            else
                table.insert(unmapped, (entry.name or "?") .. (how and "" or ""))
            end
        end
    end

    local fallbackAdded = 0

    -- Single unmatched player pawn ↔ single unmatched Discord peer (name mismatch).
    do
        local localDiscordId = bridge.getLocalDiscordUserId()
        local localDiscordName = bridge.getLocalDiscordName()
        local freePeers = {}
        for _, member in ipairs(lobbyMembers) do
            local id = tostring(member.id or "")
            if id ~= "" and not seen[id]
                and not isSelfLobbyMember(member, localDiscordId, localDiscordName) then
                freePeers[#freePeers + 1] = member
            end
        end
        local freePawns = {}
        for _, entry in ipairs(snap) do
            if not entry.is_local then
                local id = resolveDiscordId(entry, lobbyMembers)
                if id == nil and isPublishableSteamName(entry.name or entry.steam_name) then
                    freePawns[#freePawns + 1] = entry
                end
            end
        end
        if #freePeers == 1 and #freePawns == 1 then
            local member = freePeers[1]
            local entry = freePawns[1]
            local locVec = { X = entry.x, Y = entry.y, Z = entry.z }
            local env = environment.classify(entry.pawn, locVec, interiorRadius)
            local remoteRadioFlags = radio.computeRadioFlags(false, env, locVec, environment)
            seen[tostring(member.id)] = true
            bridge.setRemotePose(member.id, entry.x, entry.y, entry.z, env, remoteRadioFlags)
            utils.log(string.format(
                "auto-bound sole peer '%s' ↔ UWEVoiceChat '%s' (%s)",
                tostring(entry.name), tostring(member.discord_name), tostring(member.id)))
            if localPos then
                local d = utils.dist3D(
                    { X = localPos.x, Y = localPos.y, Z = localPos.z },
                    { X = entry.x, Y = entry.y, Z = entry.z }
                )
                distParts[#distParts + 1] = string.format("%s:%.0f", tostring(entry.name or "?"), d)
            end
        end
    end

    fallbackAdded = applyLobbyVoiceFallback(seen, lobbyMembers, localPos, localEnv)

    -- Always drop poses for Discord users we no longer map to a world pawn.
    -- (Previously fallback mode kept mid-range seeds forever → constant volume.)
    for id, _ in pairs(lastRemoteIds) do
        if not seen[id] then
            bridge.clearRemotePose(id)
        end
    end
    lastRemoteIds = seen

    bridge.tick()

    if tickCount % 40 == 0 then
        local envStr = "?"
        if localPos then
            envStr = environment.envName(localEnv)
        end
        local remoteCount = 0
        for _ in pairs(seen) do remoteCount = remoteCount + 1 end
        local diag = players.diagnostics()
        utils.log(string.format(
            "tick env=%s ptt=%s remotes_mapped=%s lobby_members=%s snap=%s/%s pc=%s chars=%s tracked=%s world=%s dists=[%s] native=%s",
            envStr,
            tostring(ptt),
            tostring(remoteCount),
            tostring(#lobbyMembers),
            tostring(snapLocal),
            tostring(snapRemote),
            tostring(diag.pc),
            tostring(diag.chars),
            tostring(diag.tracked),
            tostring(diag.in_world),
            table.concat(distParts, ","),
            bridge.isAvailable() and "up" or ("down:" .. tostring(bridge.degradedReason()))
        ))
        if #unmapped > 0 then
            local now = os.clock()
            if now - lastUnmappedLog > 15.0 then
                lastUnmappedLog = now
                utils.log("unmapped remotes (set [user_map] or match Steam/Discord names): "
                    .. table.concat(unmapped, ", "))
            end
        end
        if fallbackAdded > 0 then
            local now = os.clock()
            if now - lastFallbackLog > 15.0 then
                lastFallbackLog = now
                utils.log("lobby voice fallback: mid-range unmuted " .. tostring(fallbackAdded)
                    .. " Discord peer(s) until game remotes map")
            end
        end
        if #lobbyMembers > 0 then
            local now = os.clock()
            if now - lastLobbyDump > 30.0 then
                lastLobbyDump = now
                local parts = {}
                for _, m in ipairs(lobbyMembers) do
                    parts[#parts + 1] = string.format("%s|%s|%s",
                        tostring(m.id), tostring(m.discord_name), tostring(m.steam_name))
                end
                utils.log("lobby members: " .. table.concat(parts, " ; "))
            end
        end
        if bridge.isAvailable() then
            local now = os.clock()
            if now - lastStatusLog > 10.0 then
                lastStatusLog = now
                local discordName = bridge.getLocalDiscordName()
                utils.log("native status: " .. tostring(bridge.getStatus()))
                if discordName ~= "" then
                    utils.log("local discord name: " .. discordName)
                end
            end
        end
    end
end

loadConfig()
players.install()
radio.install(config.radio_key)
radio.setMuteKey(config.mute_key or "M")
bridge.init(MOD_ROOT, CONFIG_PATH)
mod_settings.init(config.radio_key, config.mute_key or "M")
lastAppliedRadioKey = mod_settings.toNativeKeyToken(config.radio_key)
lastAppliedMuteKey = mod_settings.toNativeKeyToken(config.mute_key or "M")
bridge.setRadioKey(lastAppliedRadioKey)
applyModSettings()

local tickMs = tonumber(config.tick_ms) or 150
if tickMs < 50 then tickMs = 50 end
if tickMs > 1000 then tickMs = 1000 end

utils.log(string.format("ProximityVoice Lua starting (tick %sms, radio=%s, mute_key=%s)",
    tostring(tickMs), tostring(config.radio_key), tostring(config.mute_key or "M")))

LoopAsync(tickMs, function()
    local ok, err = pcall(pushState)
    if not ok then
        utils.log("tick error: " .. tostring(err))
    end
    return false
end)

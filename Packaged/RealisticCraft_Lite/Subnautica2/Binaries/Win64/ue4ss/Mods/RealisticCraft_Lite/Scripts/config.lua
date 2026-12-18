local TomlParser = require("tomlparser")

local Config = {}

local MOD_ROOT = (debug.getinfo(1, "S").source:match("@(.+[\\/])") or ""):gsub("[\\/]Scripts[\\/]?$", "")
-- Keep overrides OUTSIDE SDF/ so the SDF DLL never parses item_type_modify.
local ITEMS_DIR = (MOD_ROOT .. "/ItemOverrides"):gsub("\\", "/")

local function log(msg)
    print("[RealisticCraft Lite] " .. msg .. "\n")
end

local function listTomlFiles(dir)
    local files = {}
    local seen = {}

    local function add(path)
        if type(path) ~= "string" or path == "" then
            return
        end
        local normalized = path:gsub("\\", "/")
        if not seen[normalized] then
            seen[normalized] = true
            table.insert(files, normalized)
        end
    end

    local handle = io.popen('dir /b "' .. dir:gsub("/", "\\") .. '\\*.toml" 2>nul')
    if handle then
        for name in handle:lines() do
            name = name:match("^%s*(.-)%s*$")
            if name and name:sub(-5) == ".toml" then
                add(dir .. "/" .. name)
            end
        end
        handle:close()
    end

    if #files == 0 then
        handle = io.popen('find "' .. dir .. '" -maxdepth 1 -type f -name "*.toml" 2>/dev/null')
        if handle then
            for path in handle:lines() do
                add(path)
            end
            handle:close()
        end
    end

    table.sort(files)
    return files
end

local function guessPaths(id)
    return {
        string.format("/Game/Data/ItemType/DA_%s_ItemType.DA_%s_ItemType", id, id),
        string.format("/Game/Data/ItemType/Resource/DA_%s_ItemType.DA_%s_ItemType", id, id),
        string.format("/Game/Data/ItemType/Equipment/DA_%s_ItemType.DA_%s_ItemType", id, id),
    }
end

local function normalizeOverride(entry)
    if not entry or type(entry.id) ~= "string" or entry.id == "" then
        return nil
    end

    local paths = {}
    if type(entry.path) == "string" and entry.path ~= "" then
        table.insert(paths, entry.path)
    end
    if type(entry.paths) == "table" then
        for _, path in ipairs(entry.paths) do
            if type(path) == "string" and path ~= "" then
                table.insert(paths, path)
            end
        end
    elseif type(entry.paths) == "string" and entry.paths ~= "" then
        table.insert(paths, entry.paths)
    end
    if #paths == 0 then
        paths = guessPaths(entry.id)
    end

    local tunable = nil
    if type(entry.tunable_data) == "table" then
        tunable = {}
        for key, value in pairs(entry.tunable_data) do
            if type(key) == "string" and type(value) == "number" then
                tunable[key] = value
            end
        end
        if next(tunable) == nil then
            tunable = nil
        end
    end

    return {
        id = entry.id,
        name = entry.name,
        description = entry.description,
        paths = paths,
        tunable = tunable,
    }
end

function Config.load()
    local items = {}
    local byId = {}

    log("ItemOverrides dir: " .. ITEMS_DIR)

    local files = listTomlFiles(ITEMS_DIR)
    if #files == 0 then
        log("No item override TOML files found.")
        return {
            items = items,
            byId = byId,
            debug = true,
            apply_interval_ms = 5000,
            warmup_passes = 36,
            items_dir = ITEMS_DIR,
        }
    end

    local parsed = 0
    local errors = 0

    for _, path in ipairs(files) do
        local file = io.open(path, "r")
        if not file then
            errors = errors + 1
            log("Could not open: " .. path)
        else
            local content = file:read("*a")
            file:close()

            local ok, doc = pcall(TomlParser.parse, content)
            if not ok or type(doc) ~= "table" then
                errors = errors + 1
                log("Failed to parse: " .. path)
            else
                local modifies = doc.item_type_modify or {}
                for _, entry in ipairs(modifies) do
                    local override = normalizeOverride(entry)
                    if override then
                        byId[override.id] = override
                        table.insert(items, override)
                        parsed = parsed + 1

                        local tunables = {}
                        if override.tunable then
                            for k, v in pairs(override.tunable) do
                                table.insert(tunables, string.format("%s=%.1f", k, v))
                            end
                        end
                        log(string.format(
                            "Loaded %s (%s)",
                            override.id,
                            (#tunables > 0) and table.concat(tunables, ", ") or "name/desc only"
                        ))
                    end
                end
            end
        end
    end

    log(string.format("Parsed %d override(s) from %d file(s). errors=%d", parsed, #files, errors))

    return {
        items = items,
        byId = byId,
        debug = true,
        apply_interval_ms = 5000,
        warmup_passes = 36,
        items_dir = ITEMS_DIR,
    }
end

return Config

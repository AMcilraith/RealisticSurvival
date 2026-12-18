-- Minimal TOML parser with support for nested array tables:
--   [[item_type_modify]]
--   [[item_type_modify.tunable_data]]
local M = {}

local function trim(s)
    return (s:match("^%s*(.-)%s*$"))
end

local function parseString(raw)
    local quote = raw:sub(1, 1)
    local body = raw:sub(2, -2)
    if quote == '"' then
        body = body:gsub("\\n", "\n"):gsub("\\t", "\t"):gsub('\\"', '"'):gsub("\\\\", "\\")
    end
    return body
end

local function parseValue(raw)
    raw = trim(raw)
    if raw == "" then
        return ""
    end
    if raw == "true" then
        return true
    end
    if raw == "false" then
        return false
    end
    local first = raw:sub(1, 1)
    if (first == '"' or first == "'") and raw:sub(-1) == first then
        return parseString(raw)
    end
    if first == "[" and raw:sub(-1) == "]" then
        local arr = {}
        local inner = raw:sub(2, -2)
        for item in inner:gmatch("[^,]+") do
            table.insert(arr, parseValue(item))
        end
        return arr
    end
    local n = tonumber(raw)
    if n then
        return n
    end
    return raw
end

local function splitDotted(key)
    local parts = {}
    for part in key:gmatch("[^%.]+") do
        table.insert(parts, trim(part))
    end
    return parts
end

local function lastArrayEntry(root, arrayKey)
    root[arrayKey] = root[arrayKey] or {}
    local arr = root[arrayKey]
    if #arr == 0 then
        local entry = {}
        table.insert(arr, entry)
        return entry
    end
    return arr[#arr]
end

function M.parse(text)
    local root = {}
    local current = root

    for line in text:gmatch("[^\r\n]+") do
        line = trim(line)
        if line ~= "" and line:sub(1, 1) ~= "#" then
            local arrayHeader = line:match("^%[%[(.+)%]%]$")
            if arrayHeader then
                local parts = splitDotted(arrayHeader)
                if #parts == 1 then
                    local key = parts[1]
                    root[key] = root[key] or {}
                    local entry = {}
                    table.insert(root[key], entry)
                    current = entry
                else
                    local parentKey = parts[1]
                    local childKey = table.concat(parts, ".", 2)
                    local parent = lastArrayEntry(root, parentKey)

                    -- Tunable data is a flat map of float values.
                    if childKey == "tunable_data" then
                        parent.tunable_data = parent.tunable_data or {}
                        current = parent.tunable_data
                    else
                        parent[childKey] = parent[childKey] or {}
                        if type(parent[childKey]) ~= "table" or parent[childKey][1] == nil and next(parent[childKey]) ~= nil then
                            -- Convert accidental map into array container.
                            parent[childKey] = {}
                        end
                        local entry = {}
                        table.insert(parent[childKey], entry)
                        current = entry
                    end
                end
            else
                local section = line:match("^%[(.+)%]$")
                if section then
                    local key = trim(section)
                    root[key] = root[key] or {}
                    current = root[key]
                else
                    local key, value = line:match("^([%w_%.%-]+)%s*=%s*(.+)$")
                    if key and value then
                        current[key] = parseValue(value)
                    end
                end
            end
        end
    end

    return root
end

return M

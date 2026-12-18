-- Container panel scrollbar (ported from BiggerStorage v1.3.2's ExpandUI).
--
-- RealisticStorage raises container MaxItems past what the vanilla WBP_Inventory panel can show;
-- the overflow rows are clipped and their items cannot be reached. While a container panel is
-- open this grows the panel's grids to the real row count and, when that exceeds the panel's
-- native height, moves the item overlay into a fixed-height ScrollBox.
--
-- UE 5.7 tree (verified): GridPanel_DynamicContainer -[GridSlot]-> Overlay_0 -> { GridBackground, Items }.
local config = require("config")

local StorageUI = {}

local TAG = "[RealisticStorage:UI] "
local UI_REFRESH_TICKS = 3   -- with no visible panel, re-query WBP_Inventory_C every ~1.2 s

local function log(msg)
    print(TAG .. tostring(msg) .. "\n")
end

local function debugLog(msg)
    if config.ui and config.ui.Debug then log(msg) end
end

local function safe(f, ...)
    local ok, value = pcall(f, ...)
    if ok then return value end
    return nil
end

local function valid(o)
    if o == nil then return false end
    return safe(function() return o:IsValid() end) == true
end

-- UE4SS sometimes hands back RemoteUnrealParam / LocalUnrealParam wrappers.
local function unwrap(v)
    for _ = 1, 4 do
        if type(v) ~= "userdata" then return v end
        local kind = safe(function() return v:type() end)
        if kind ~= "RemoteUnrealParam" and kind ~= "LocalUnrealParam" then return v end
        v = safe(function() return v:get() end)
        if v == nil then return nil end
    end
    return v
end

local function className(o)
    local cls = safe(function() return o:GetClass() end)
    if not valid(cls) then return nil end
    return safe(function() return cls:GetFName():ToString() end)
end

local function fullName(o)
    return safe(function() return o:GetFullName() end)
end

local warned = {}
local function warnOnce(key, msg)
    if warned[key] then return end
    warned[key] = true
    log(msg)
end

local function isPlayerInventory(inv)
    local owner = unwrap(safe(function() return inv:GetOwner() end))
    local cls = valid(owner) and className(owner) or nil
    return cls ~= nil and (cls:find("PlayerCharacter", 1, true) ~= nil)
end

--------------------------------------------------------------------------------
-- Scroll box installation
--------------------------------------------------------------------------------

local SUPPORTED_SLOTS = {
    GridSlot = true, OverlaySlot = true, SizeBoxSlot = true, BorderSlot = true,
    ScaleBoxSlot = true, CanvasPanelSlot = true, HorizontalBoxSlot = true, VerticalBoxSlot = true,
}

local function create(kind, tree, name, serial)
    local cls = StaticFindObject("/Script/UMG." .. kind)
    if not valid(cls) then return nil end
    local obj = StaticConstructObject(cls, tree, FName(name .. serial), 0, 0, nil, false, false, nil)
    if not valid(obj) then return nil end
    return obj
end

-- Copy the layout of the slot we replace so the scroll box lands exactly where the overlay was.
local function snapshot(slot)
    local data = { kind = className(slot) }
    for _, field in ipairs({ "HorizontalAlignment", "VerticalAlignment", "Row", "Column",
        "RowSpan", "ColumnSpan", "Layer", "ZOrder", "bAutoSize" }) do
        data[field] = safe(function() return slot[field] end)
    end
    local pad = safe(function() return slot.Padding end)
    if pad then data.padding = { Left = pad.Left, Top = pad.Top, Right = pad.Right, Bottom = pad.Bottom } end
    local nudge = safe(function() return slot.Nudge end)
    if nudge then data.nudge = { X = nudge.X, Y = nudge.Y } end
    local size = safe(function() return slot.Size end)
    if size then data.size = { SizeRule = size.SizeRule, Value = size.Value } end
    if data.kind == "CanvasPanelSlot" then
        local d = safe(function() return slot.LayoutData end)
        if d then
            data.anchors = {
                Minimum = { X = d.Anchors.Minimum.X, Y = d.Anchors.Minimum.Y },
                Maximum = { X = d.Anchors.Maximum.X, Y = d.Anchors.Maximum.Y },
            }
            data.offsets = { Left = d.Offsets.Left, Top = d.Offsets.Top, Right = d.Offsets.Right, Bottom = d.Offsets.Bottom }
            data.alignment = { X = d.Alignment.X, Y = d.Alignment.Y }
        end
    end
    return data
end

local function place(parent, child, layoutData)
    local slot = parent:AddChild(child)
    if not valid(slot) then return nil end
    if layoutData.padding then safe(function() slot:SetPadding(layoutData.padding) end) end
    if layoutData.HorizontalAlignment ~= nil then safe(function() slot:SetHorizontalAlignment(layoutData.HorizontalAlignment) end) end
    if layoutData.VerticalAlignment ~= nil then safe(function() slot:SetVerticalAlignment(layoutData.VerticalAlignment) end) end
    if layoutData.kind == "GridSlot" then
        safe(function() slot:SetRow(layoutData.Row) end)
        safe(function() slot:SetColumn(layoutData.Column) end)
        safe(function() slot:SetRowSpan(layoutData.RowSpan) end)
        safe(function() slot:SetColumnSpan(layoutData.ColumnSpan) end)
        safe(function() slot:SetLayer(layoutData.Layer) end)
        if layoutData.nudge then safe(function() slot:SetNudge(layoutData.nudge) end) end
    elseif layoutData.kind == "CanvasPanelSlot" then
        if layoutData.anchors then safe(function() slot:SetAnchors(layoutData.anchors) end) end
        if layoutData.offsets then safe(function() slot:SetOffsets(layoutData.offsets) end) end
        if layoutData.alignment then safe(function() slot:SetAlignment(layoutData.alignment) end) end
        if layoutData.bAutoSize ~= nil then safe(function() slot:SetAutoSize(layoutData.bAutoSize) end) end
        if layoutData.ZOrder ~= nil then safe(function() slot:SetZOrder(layoutData.ZOrder) end) end
    elseif layoutData.kind == "HorizontalBoxSlot" or layoutData.kind == "VerticalBoxSlot" then
        if layoutData.size then safe(function() slot:SetSize(layoutData.size) end) end
    end
    return slot
end

local limitsCache = {}
local attached = {}
local serial = 0

-- The panel's vanilla row count and grid height, read from the class default object so a panel
-- we already grew is never mistaken for a bigger native one.
local function nativeLimits(widget)
    local key = fullName(widget) or "?"
    local cached = limitsCache[key]
    if cached then return cached end

    local rows = tonumber(safe(function() return widget.MaxRows end)) or 0
    local height = tonumber(safe(function() return widget.MaxBackgroundHeight end)) or 0
    local cdo = safe(function() return widget:GetClass():GetCDO() end)
    if valid(cdo) then
        local r = tonumber(safe(function() return cdo.MaxRows end)) or 0
        local h = tonumber(safe(function() return cdo.MaxBackgroundHeight end)) or 0
        if r > 0 then rows = r end
        if h > 0 then height = h end
    end
    if rows <= 0 then rows = 5 end
    if height <= 0 then
        local cell = tonumber(safe(function() return widget.ColumnWidth end)) or 0
        height = (cell > 0) and (rows * cell) or 420
    end
    cached = { rows = rows, height = height }
    limitsCache[key] = cached
    debugLog(string.format("native panel size %s: rows=%d height=%d", key, rows, height))
    return cached
end

local function installScroll(widget, rows, limits)
    local grid = safe(function() return widget.Items end)
    local tree = safe(function() return widget.WidgetTree end)
    if not valid(grid) or not valid(tree) then return nil end

    local content = safe(function() return grid:GetParent() end)
    if not valid(content) or className(content) ~= "Overlay" then
        warnOnce("struct", "Inventory panel layout differs from UE 5.7 (Items parent is not an Overlay); scrollbar skipped.")
        return nil
    end
    local parent = safe(function() return content:GetParent() end)
    if not valid(parent) then return nil end

    local slot = safe(function() return content.Slot end)
    local kind = slot and className(slot) or nil
    if not kind or not SUPPORTED_SLOTS[kind] then
        warnOnce("slot:" .. tostring(kind), "Unsupported panel slot type " .. tostring(kind) .. "; scrollbar skipped.")
        return nil
    end

    local layoutData = snapshot(slot)
    local cell = tonumber(safe(function() return widget.ColumnWidth end)) or 0
    if cell <= 0 then cell = limits.height / math.max(1, limits.rows) end

    serial = serial + 1
    local ok, result = pcall(function()
        local box = create("SizeBox", tree, "RealisticStorageViewport", serial)
        local panelBox = create("SizeBox", tree, "RealisticStorageContent", serial)
        local scroll = create("ScrollBox", tree, "RealisticStorageScroll", serial)
        assert(valid(box) and valid(panelBox) and valid(scroll), "could not construct scroll widgets")

        panelBox:SetHeightOverride(math.ceil(rows * cell))
        box:SetHeightOverride(limits.height)

        scroll:SetOrientation(1) -- vertical
        safe(function() scroll:SetScrollBarVisibility(0) end)
        safe(function() scroll:SetAlwaysShowScrollbar(true) end)
        safe(function() scroll:SetConsumeMouseWheel(0) end)
        safe(function() scroll:SetAllowOverscroll(false) end)
        safe(function() scroll:SetScrollbarThickness({ X = 8, Y = 8 }) end)

        local viewport = box:SetContent(scroll)
        assert(valid(viewport), "could not attach scroll box")
        viewport:SetHorizontalAlignment(0)
        viewport:SetVerticalAlignment(0)

        content:RemoveFromParent()
        local contentSlot = panelBox:SetContent(content)
        assert(valid(contentSlot), "could not move item overlay into content box")
        contentSlot:SetHorizontalAlignment(0)
        contentSlot:SetVerticalAlignment(0)

        local inner = scroll:AddChild(panelBox)
        assert(valid(inner), "could not add content box to scroll box")
        inner:SetHorizontalAlignment(0)
        inner:SetVerticalAlignment(1)

        place(parent, box, layoutData)
        safe(function() widget:ForceLayoutPrepass() end)
        return { box = box, scroll = scroll, panelBox = panelBox, cell = cell }
    end)

    if not ok then
        log("Scrollbar install failed: " .. tostring(result) .. " (capacity still applies; overflow rows may be hidden).")
        -- Put the overlay back where it was so the panel keeps working.
        pcall(function()
            content:RemoveFromParent()
            place(parent, content, layoutData)
        end)
        return nil
    end
    debugLog("Scrollbar installed (viewport height " .. limits.height .. ")")
    return result
end

local function layoutWidget(widget, target, columns)
    local limits = nativeLimits(widget)
    local rows = math.ceil(target / math.max(1, columns))

    local vm = unwrap(safe(function() return widget.ViewModel end))
    if valid(vm) then safe(function() vm.InventorySize = target end) end

    local background = safe(function() return widget.GridBackground end)
    local cells = valid(background) and safe(function() return background:GetChildrenCount() end) or nil
    if cells ~= target then safe(function() widget:UpdateInventorySize(target) end) end

    if safe(function() return widget.MaxRows end) ~= rows then
        safe(function() widget.MaxRows = rows end)
    end
    for _, field in ipairs({ "Items", "GridBackground" }) do
        local grid = safe(function() return widget[field] end)
        if valid(grid) then
            local n = safe(function() return grid:GetNumRows() end)
            if type(n) == "number" and n ~= rows then safe(function() grid:SetNumRows(rows) end) end
        end
    end

    local key = fullName(widget)
    local state = key and attached[key]
    if state and (not valid(state.box) or not valid(state.scroll)) then
        attached[key] = nil
        state = nil
    end
    if not state and rows > limits.rows then
        state = installScroll(widget, rows, limits)
        if state and key then attached[key] = state end
    end
    if state then
        safe(function() state.box:SetHeightOverride(limits.height) end)
        if valid(state.panelBox) then
            safe(function() state.panelBox:SetHeightOverride(math.ceil(rows * state.cell)) end)
        end
    end
end

--------------------------------------------------------------------------------
-- Tick
--------------------------------------------------------------------------------

local uiWidgets, uiWidgetAge = {}, 0

-- Reuse the cached panel list while one is open; re-query only when none are visible.
local function inventoryWidgets()
    local alive, anyVisible = {}, false
    for _, w in ipairs(uiWidgets) do
        if valid(w) then
            alive[#alive + 1] = w
            if safe(function() return w:IsVisible() end) then anyVisible = true end
        end
    end
    uiWidgets = alive
    uiWidgetAge = uiWidgetAge + 1
    if not anyVisible then
        local refresh = (#uiWidgets == 0) and 2 or UI_REFRESH_TICKS
        if uiWidgetAge >= refresh then
            uiWidgetAge = 0
            uiWidgets = FindAllOf("WBP_Inventory_C") or {}
        end
    end
    return uiWidgets
end

function StorageUI.Tick()
    if not (config.ui and config.ui.ScrollBar) then return end

    for _, widget in ipairs(inventoryWidgets()) do
        if valid(widget) and safe(function() return widget:IsVisible() end) then
            local vm = unwrap(safe(function() return widget.ViewModel end))
            local inv = valid(vm) and unwrap(safe(function() return vm.InventoryComponent end)) or nil
            if valid(inv) and not isPlayerInventory(inv) then
                local target = tonumber(safe(function() return inv.MaxItems end)) or 0
                local columns = tonumber(safe(function() return inv.Columns end)) or 0
                if target > 0 and columns > 0 then
                    layoutWidget(widget, target, columns)
                end
            end
        end
    end

    for key, state in pairs(attached) do
        if not valid(state.box) or not valid(state.scroll) then attached[key] = nil end
    end
end

-- Log every inventory panel's layout values (bound to F10 when ui.Debug is on).
function StorageUI.Dump()
    local widgets = FindAllOf("WBP_Inventory_C") or {}
    log(string.format("=== %d inventory panel(s) ===", #widgets))
    for i, w in ipairs(widgets) do
        if valid(w) then
            local vm = unwrap(safe(function() return w.ViewModel end))
            local inv = valid(vm) and unwrap(safe(function() return vm.InventoryComponent end)) or nil
            local bg = safe(function() return w.GridBackground end)
            log(string.format(" #%d visible=%s inv=%s MaxItems=%s Columns=%s MaxRows=%s BgHeight=%s ColWidth=%s cells=%s scroll=%s",
                i, tostring(safe(function() return w:IsVisible() end)),
                tostring(valid(inv) and className(unwrap(safe(function() return inv:GetOwner() end))) or "none"),
                tostring(valid(inv) and safe(function() return inv.MaxItems end)),
                tostring(valid(inv) and safe(function() return inv.Columns end)),
                tostring(safe(function() return w.MaxRows end)),
                tostring(safe(function() return w.MaxBackgroundHeight end)),
                tostring(safe(function() return w.ColumnWidth end)),
                tostring(valid(bg) and safe(function() return bg:GetChildrenCount() end) or "-"),
                tostring(attached[fullName(w) or ""] ~= nil)))
        end
    end
end

return StorageUI

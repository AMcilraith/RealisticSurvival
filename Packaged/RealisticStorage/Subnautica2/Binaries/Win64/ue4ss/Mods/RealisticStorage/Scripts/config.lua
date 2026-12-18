local config = {
    inventory = {
        -- RealisticStorage: 20 base slots at game start, +5 per endurance biobed upgrade (up to 35 max).
        StartingSlots = 20,
        MaxSlots = 35,
        Increment = 5,
        -- Three endurance biobeds grant 3 upgrades (20 -> 25 -> 30 -> 35).
        MaxUpgrades = 3,
        -- Vanilla Subnautica 2 starting slots and per-terminal increment
        VanillaBaseSlots = 20,
        VanillaIncrement = 3
    },
    hotbar = {
        StartingSlots = 6,
        MaxSlots = 8,
        Increment = 1,
        MaxUpgrades = 2
    },
    ui = {
        -- Grow container panels to their real row count and add a scrollbar when they exceed
        -- the vanilla panel height (otherwise overflow slots are clipped and unreachable).
        ScrollBar = true,
        -- Log panel sizes; F10 dumps every inventory panel's layout to UE4SS.log.
        Debug = false
    },
    biomods = {
        -- Inventory starting amount, max, etc.
        -- Each threshold crossed grants +1 mod passive biomod slot (additive on top of vanilla).
        Milestones = {4, 8, 12, 16},
        -- Maximum extra passive slots granted by this mod (vanilla story slots are unaffected).
        MaxSlots = 4,
        -- Only count creature scans under /Game/Data/BioScans/.
        ScansPerCreatureOnly = true
    }
}

return config

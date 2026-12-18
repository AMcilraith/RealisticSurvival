-- InvalidItemCleanup configuration

local Config = {
    debug = false,

    -- Delay after load before first sweep (ms)
    warmup_delay_ms = 30000,

    -- Periodic resweep (ms). Set 0 to only run warmup + keybind.
    interval_ms = 15000,

    -- Console key: press to force a sweep (optional)
    -- Leave empty string to disable.
    force_key = "",

    -- Also remove slots whose ItemType name contains any of these (case-insensitive),
    -- even if the UObject still looks "valid". Useful for corrupted SDF clones.
    force_remove_name_contains = {
        -- "oxycandle",
        -- "biogenicpfc",
    },

    -- World ground-item actor classes to scan (FindAllOf short names)
    world_item_classes = {
        "UWEBaseItem",
        "UWEBaseEquippable",
    },

    -- Storage / container actor classes (FindAllOf short names)
    storage_classes = {
        "SN2Locker",
        "BP_Locker_Floor_C",
        "BP_Locker_Wall_C",
        "BP_Storage_Cache_C",
        "BP_StorageCache_C",
        "BP_Tailing_Chest_C",
        "BP_FloatingLocker_Carryable_C",
        "BP_HeavyFloatingLocker_Carryable_C",
        "BP_SuperHeavyFloatingLocker_Carryable_C",
        "BP_Haul_TadpoleChassis_C",
        "BP_Bioreactor_C",
        "BP_ProcessorStation_C",
        "BP_Fabricator_C",
        "BP_BasicBatteryTerminal_C",
    },
}

return Config

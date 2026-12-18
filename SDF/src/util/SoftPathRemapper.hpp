//
// Soft-path remapper for SDF inventory ItemType soft refs after LoadMap / join.
// Resolves host soft refs onto each peer's locally recreated SDF ItemTypes by object name.
//

#pragma once

class SoftPathRemapper {
public:
    /**
     * Rewrite ItemType soft refs so every peer points at its local SDF asset of the same name.
     * Covers Transient, /Game/Mods/SDF, and mismatched /Game/<pkg> parasitizing paths.
     */
    static void RemapInventoryItemTypes();

    /** Drop frontend/class caches so the next apply re-probes the new map. */
    static void ResetSessionState();

    /** Queue a few delayed remaps for inventory that replicates after LoadMap. */
    static void ScheduleFollowUpRemaps(int passes = 6);

    /** Drain one follow-up remap if due (call from periodic tick). */
    static void TickFollowUpRemaps();
};

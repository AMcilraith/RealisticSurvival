# RealisticSurvival — Subnautica 2 UE 5.7 update

These changes follow Subnautica 2's December update, which moved the game to Unreal Engine 5.7.
RealisticCraft 2.1 and RealisticCraft Plus 2.1 need **SDF Repack 2.1**. Every other SDF mod needs **SDF Repack 2.0 or newer**, because the old SDF build does not load on the updated game.

## Upgrading from an earlier version (read this first)

The old RealisticCraft, RealisticCraft Lite and RealisticCraft Plus releases came with `.pak` files that
replaced vanilla game data. Those files no longer work on UE 5.7, and they now break item text. Delete them
before you install the update:

- `Subnautica2/Content/Paks/~mods/RealisticCraft/` (the `RealisticCraft_P` and `Descriptions_P` `.pak/.ucas/.utoc` files)
- `Subnautica2/Content/Paks/~mods/RealisticCraft_Plus/` (the `ExtraItems_P` `.pak/.ucas/.utoc` files)

The mods are now made of SDF TOML files and no longer replace any vanilla files. RealisticCraft and RealisticCraft Plus 2.1
add one small icon pak, `~mods/RealisticCraft_Plus/RealisticCraft_Icons_P`, which only adds new textures. Delete the old files first,
then install, so that you keep it. Both mods ship the same copy, so you can overwrite it.

---

## SDF Repack 2.1

- New item key `consume_effects`: gameplay effects to apply when the item is used.
- Builder actions can be modified by asset path, and modifying one no longer resets the settings you leave out.
- Items added by SDF now show up in mods that list every item, such as the filter picker of Bergs Better Auto Sorting.
- `icon = "FILE Icons/Name.png"` imports a PNG from the mod's own folder, like `FILE MOD`. Both now prefer the PNG over a cooked texture.
- **Known issue:** imported PNG icons are the likely cause of a crash when the inventory opens. Mods should use a cooked texture with `PATH` instead.

## RealisticCraft 2.1

Needs SDF Repack 2.1. If you also use RealisticCraft Plus, update it at the same time.

- The Isotonic Drink icon is now a real game texture instead of an imported PNG, which was the likely cause of a crash when the inventory opened.
- Flares now need 1 Sulfur as well and burn for 180 seconds instead of 60.
- The Fabricator's Consumables tab now has Health and Utility headings.
- Several items moved to better-fitting categories, including the Power Transmitter, Tailing Chest, Enameled Glass, Pavlova and Plasteel Ingot.
- Restored the scan unlocks of 18 furniture and storage recipes and of Strong Acid from Sulfur and Gold.
- Processor recipes with broken unlock rules, such as the ingot and biofuel recipes, are now always available. So is the second Tadpole depth upgrade.
- First Aid Kits, the Beacon and the Tadpole engine efficiency upgrade use the game's own unlocks again.
- New and corrected descriptions for several items.

## RealisticCraft Plus 2.1

Needs SDF Repack 2.1.

- New items: Saline Rehydration Pack, Expedition Ration, Oxy-Candle Mk II, Thermal Gel (short heat resistance) and Night-Dive Drops (short night vision).
- New Processor recipes: Fiber (x5) and Grease (x3) from Caustic Lye, and Advanced Wiring Kit (x2) from Gold Ingot.
- The Oxy-Candle now needs Gold instead of Lithium, and no Wiring Kit. It also has a new icon.
- Item icons are now real game textures instead of imported PNGs, which were the likely cause of a crash when the inventory opened.
- New Oxygen and Utility headings in the Fabricator's Consumables tab.

## SDF Repack 2.0

- Rebuilt for UE 5.7 (Subnautica 2 CL 141370) against RE-UE4SS v4. Use the current UE4SS experimental build, because UE4SS 3.0.x cannot attach to the 5.7 game.
- Item lookup now also searches `/Game/Blueprints/...`. That is where 5.7 stores some resources, such as Graphene Ingot, Caustic Lye and Methane Clathrate, and the name-based lookup did not find them.
- Recipes and categories can be registered by asset path when their cooked asset name does not follow the `DA_{id}Recipe` pattern.
- Fixed a crash in category registration while the map loads. SDF no longer force-loads other `DA_*` packages.
- Fixed SDF clones that took vanilla Fabricator and Vehicle categories off their packages.
- Fixed custom item icons showing up white in inventory slots. PNG icons are now kept loaded under a `/Game` package.
- Icons are now loaded by soft reference instead of a blocking load, which fixes a crash under Proton.
- Updated the Lua type stubs (`types/recipe.lua`, `types/sdf.lua`).

## RealisticCraft 2.0

- **No more paks:** RealisticCraft now runs on SDF alone. Item names and descriptions are set at runtime in `SDF/Items/ItemText.toml`, which covers 116 items. 5.7 renamed most of the string-table keys, so the text from the old `Descriptions_P` pak stopped appearing in game.
- Added `SDF/Recipes/RecipeNames.toml` with 13 recipe names that are missing from the 5.7 string tables.
- Realistic recipes for content new in 5.7:
  - Solar Panel V2: Titanium 2, Copper 2, Strontium 1, Graphene Ingot 1, Copper Wire 2, Enameled Glass 2
  - EMT Tool: Plasteel Ingot 2, Advanced Wiring Kit 1, Tar Graphene 3, Hydraulic Bulb 1, Basic Battery 1, Rubber 1
  - Tracking Tag (makes 2): Copper 1, Quartz 1, Copper Wire 1
  - Seafrog Chassis: Plasteel Ingot 4, Graphene Ingot 3, Hydraulic Bulb 3, Fiber Mesh 2, Computer Chip Mk2 1, Grease 2
  - Tadpole Leapfrog upgrade: Graphene Ingot 4, Hydraulic Bulb 3, Wiring Kit 1, Grease 2
  - Methane Clathrate → Biofuel Block: 2 clathrates for 1 block, 120 s
  - Furniture: Axum Barrel, Axum Crate, Coat Rack, Alterra Rug, Tadpole Rug, Pool Table, Floor Lava Lamp
- Processor recipes moved for 5.7's new Processor layout:
  - Celestine → Strontium Ingot now takes Celestine 4 and Strong Acid 1 (30 s). 5.7 renamed this recipe to `CelestineToStrontiumIngot`.
  - Axum Alloy Ingot now takes Titanium 4, Conduit Crystal 1, Atacamite 1 and Troilite 1 (30 s).
  - Graphene Ingot now appears under Specialised Ingots.
- Fixed the icons for Strontium Ingot and Axum Alloy Ingot. The 5.7 item types pointed to the default image.
- Added display names for Strontium Ingot and Germanium Ingot.
- Updated many existing recipe files for 5.7 asset paths.

## RealisticCraft Lite 2.0

- **No more paks:** item text now comes from SDF, as in RealisticCraft. Delete the old `~mods/RealisticCraft` paks before installing (see above).
- Category mappings added for 5.7 content: EMT Tool, Tracking Tag, Solar Panel V2, Seafrog Chassis, Tadpole Leapfrog, the Methane Clathrate biofuel recipe, Axum Barrel and Crate, Coat Rack, both rugs, Pool Table and Floor Lava Lamp. Ingredients stay vanilla.
- Celestine → Strontium Ingot and Graphene Ingot moved to the 5.7 Specialised Ingots category.

## RealisticCraft Plus 2.0

- **No more paks:** Biogenic PFC Emulsion, Cherimoya Smoothie and Oxy-Candle are now built entirely by SDF, so `ExtraItems_P` is gone. Delete the old `~mods/RealisticCraft_Plus` paks before installing.
- These items now have their proper icons instead of the default placeholder image.
- Strong Acid (Pent 2, Lead 1, Sulfur 1) now takes 60 s in both the Fabricator and the Processor. Before, it took the ~2 s default.
- Fixed the Fabricator and Processor Strong Acid recipes overwriting each other. They shared one ID.

## RealisticScans 2.0

Added realistic scan times and fragment counts for 98 entries that are new in UE 5.7:

- **Base building:** Alterra and Tadpole rugs, Coat Rack, Pool Table, Floor Lava Lamp, Storage Cache, Round Room, Solar Panel V2, Resource Crusher, Axum Barrel and Crate, Community and Wanted posters
- **Fauna:** Tar Crab, Canyon Jelly (both variants), Needler Egg, Tar Eel, Descender, Hill Ray (both variants), Snorkelback, Dead Great Jaw
- **Flora:** 33 new plants and corals
- **Resources:** Axum Bacterial Culture, Power Core, Caustic Lye, Collector Curio, Deepwing Brooder Egg Clump, Hydraulic Bulb, Ignis Coil, Mega Acid Sac, Methane Clathrate, Tar and Tar Graphene
- **Story and ruins:** 14 new Axum, Collector and Scorpius locations and objects
- **Tools and vehicles:** EMT Tool, Seafrog (and its wreck fragment), Trident Core

## RealisticStorage 2.0

- Container panels now scroll. Containers larger than the vanilla panel used to cut off their lower rows, so those items could not be reached. Set `ui.ScrollBar` in `config.lua` to turn this off.
- Added the new 5.7 storage: the heavy carryable locker (7×5) and the buildable Axum Crate (8×5).
- Changing to a smaller configured size no longer hides items in existing saves. Capacity never drops below what a container already holds.
- The player inventory starts at 20 slots, matching vanilla 5.7, and grows by 5 per endurance biobed up to 35.
- Added a debug option: with `ui.Debug = true`, F10 writes every inventory panel's layout to `UE4SS.log`.

## ProximityVoice 2.0

First GitHub release.

- Proximity voice built on Subnautica 2's own voice chat (`UWEVoiceChat`). It needs no Discord SDK and no separate host program.
- Acoustics for underwater, inside a base, inside a vehicle cabin, across the water surface, and through walls.
- Handheld, vehicle and base radios: push-to-talk on `B`, mute on `M`, longer range from vehicles and base transceivers, and radio effects (squelch, static, click).
- Built for UE 5.7 against UE4SS v4. Every setting is in `Mods/ProximityVoice/config.toml`.

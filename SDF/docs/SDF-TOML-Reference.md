# SDF TOML Reference (derived from source)

Subnautica Data Framework (SDF) `0.2.0-alpha` (`include/SDF/Version.hpp:3`), UE4SS C++ mod for Subnautica 2 (UE 5.7, UE4SS v4).

Everything here comes from reading the C++ in `src/`. Each statement cites `file:line` (paths are relative to `src/` unless stated). Anything that does **not** follow directly from the code is marked **(inferred)**: usually game-side behaviour SDF only writes data for.

---

## 0. Quick facts

| Question | Answer | Source |
|---|---|---|
| Where are TOML files read from? | `ue4ss\Mods\<Mod>\SDF\**\*.toml` (recursive), for enabled mods only | `parsing/FileTraversal.cpp:51-84` |
| When is content applied? | On every `LoadMapPost`, synchronously. A full apply is skipped if the last one finished < 45 s ago | `Mod.cpp:209-213`, `Mod.cpp:40`, `Mod.cpp:115-127` |
| Are files re-read? | Yes. Every full apply clears the cache and re-scans the disk | `Mod.cpp:139-141` |
| `recipe_modify` + `unlocking_rule` | **Replaces** all existing `UpdatedUnlockingRequirements` (if at least one rule entry resolved) | `registering/RecipeFactory.cpp:321-327` |
| `remove_unlocking_rules = true` | Clears all unlock rules **and the ingredient list (`Requirements`)** | `registering/RecipeFactory.cpp:309-310`, `:321-322` |
| Scan-data unlock entry | `EventType = OnFullScan (10)`, `RequirementScope = PlayerSpecific (1)`, `RequiredCount = 1`, `EventAsset = UWEScanData`; verb/event tags are left at their default (None) | `registering/RecipeFactory.cpp:155-164`, `sdk/RecipeStructHelpers.hpp:195-205` |
| Can `scan_data(_modify)` add story goals / recipe unlocks? | Only one story goal (`unlock_story_goal`, replaces the single `UnlockStoryGoal` ref) and one databank entry (`encyclopedia`/`encyclopedia_path`, replaces `EncyclopediaEntry`). There are no `ExtraUnlocks`, `ExtraStoryGoals` or `UnlockedStoryGoalsRef` keys. You unlock a recipe from the recipe side. | `parsing/ScanDataParser.cpp:31-43`, `registering/ScanDataFactory.cpp:76-96` |
| Lua API | Registered **only** when compiled with `DEVELOPMENT`, which the CMake build does not define | `Mod.cpp:239-245`, `CMakeLists.txt:21,119` |

---

## 1. File discovery, load order, timing

### 1.1 Which mods and files

`FileTraversal::ScanFiles` (`parsing/FileTraversal.cpp:31-123`):

1. Reads `ue4ss\Mods\mods.txt` relative to the process working directory (`:35`). Lines starting with `;` and empty lines are skipped. Each line is `Name : status`, and a mod counts as enabled when the status is exactly `1` (`:39-49`).
2. Iterates `ue4ss\Mods` with `fs::directory_iterator` (`:51`). It uses a directory **only if** it is in the enabled list from `mods.txt` **or** contains `enabled.txt` (`:56`). `mods.json` is not read anywhere.
3. Requires a sub-folder named exactly `SDF` (`:59-61`).
4. Walks `SDF/` recursively with `skip_permission_denied` and skips symlinks (`:66-82`).
5. Parses every regular file whose name ends in `.toml` (`:84-88`). On a parse error it logs `Failed to parse file ...` and skips that file only (`:107-108`).
6. Sorts each file into one or more buckets by top-level key (`:91-106`):

| Bucket | Top-level keys that put a file in it |
|---|---|
| categories | `category`, `category_modify`, `category_delete` |
| recipes | `recipe`, `recipe_modify`, `recipe_delete`, `recipe_register` |
| item types | `item_type`, `item_type_modify`, `item_type_register`, `item_modify` |
| builder actions | `builder_action`, `builder_action_modify` |
| scan data | `scan_data`, `scan_data_modify` |
| databank | `databank_entry`, `databank_entry_modify` |
| story goals | `story_goal` |

A single file can hold several kinds. Any other top-level key, such as `bio_mod` from `examples/biomods.toml`, is **ignored**. No parser exists for it.

### 1.2 Load order

* **Across mods:** the order `std::filesystem::directory_iterator` returns sub-folders of `ue4ss\Mods`. The order in `mods.txt` is **not** used (`parsing/FileTraversal.cpp:51`). On NTFS this is effectively alphabetical **(inferred: OS behaviour; the standard leaves it unspecified)**.
* **Within a mod:** `recursive_directory_iterator` order (also unspecified; alphabetical on NTFS) **(inferred)**.
* **Across kinds**, a fixed pipeline per apply (`Mod.cpp:148-164`):
  1. `story_goal`
  2. `item_type_register`, then `item_type`, then `item_modify`, then `item_type_modify` (per file, `parsing/ItemTypeParser.cpp:171-236`)
  3. `scan_data`, then `scan_data_modify` (per file)
  4. `category`, then `category_modify`, then `category_delete` (per file)
  5. `recipe_register` (**pre-pass across all files**, `parsing/RecipeParser.cpp:208-234`), then for each file `recipe`, then `recipe_modify`, then `recipe_delete` (`:236-291`)
  6. `builder_action`, then `builder_action_modify`
  7. `databank_entry`, then `databank_entry_modify`
* Consequences:
  * Scans exist before recipes reference them (comment at `Mod.cpp:147`).
  * Story goals exist before scans and databank entries reference them.
  * **Databank entries are created after scans.** On the first apply, a `[[scan_data]] encyclopedia = "MyNewEntry"` that points at an SDF-created databank entry will **not** resolve. You get the warning `ScanData X: encyclopedia entry Y not found` (`registering/ScanDataFactory.cpp:79-82`). On a later full apply the rooted Transient object exists and resolves **(inferred from `RegistryHelper::FindExisting`)**. Workaround **(inferred)**: `encyclopedia_path = "/Engine/Transient.DA_<Id>_DatabankEntry"`.
  * Builder actions are parsed after recipes, so they copy the recipe's final unlock rules (`registering/BuilderActionFactory.cpp:131`).

### 1.3 When changes are applied

* `on_unreal_init` registers a `LoadMapPre` callback that does nothing and a `LoadMapPost` callback that calls `applyContent("LoadMapPostBlocking")` (`Mod.cpp:200-214`).
* That means it runs on **every map load**: main menu, loading a save, joining a session. It does **not** run at DLL startup or on individual asset loads.
* **Debounce:** if a full apply finished less than 45 s ago (`kSkipPostIfPreWithin`, `Mod.cpp:40`), only a light soft-path remap runs (`Mod.cpp:115-127`). Re-entrant applies are rejected (`Mod.cpp:105-108`).
* **Retry:** if the apply throws, a deferred apply runs 8 s later from `on_update`, at most twice (`Mod.cpp:188-197`, `:216-220`).
* Every full apply clears and re-scans the files (`Mod.cpp:139-141`) and replays every TOML entry. Factories are written to be idempotent: `FindOrConstructPersistent` reuses existing objects, and arrays are cleared before they are re-filled (`registering/RecipeFactory.cpp:307-315`).
* Edits are applied in memory only. Removing a TOML entry does **not** undo an earlier modification in the same session **(inferred: nothing restores the original values)**.
* The registry getters `GetAllCraftingRecipes`, `GetAllBuilderActions`, `GetAllDatabankEntries` and `GetAllScanData` are detoured once and append SDF's lists (`util/Hooks.cpp:163-219`).

### 1.4 Where created objects live

New assets are constructed under `/Engine/Transient` with stable names (`util/RegistryHelper.hpp:13-23`, `util/RegistryHelper.cpp:225-227`). They are flagged `RF_MarkAsRootSet|Public|Standalone|Transactional` (`util/RegistryHelper.cpp:311-317`), so their soft paths are `/Engine/Transient.<ObjectName>`. Transient clones are constructed with **`Template = nullptr`** (`util/RegistryHelper.cpp:309-310`). The "base" object only supplies the class, so any field SDF does not copy explicitly starts at its default value.

| Kind | Created object name | Source |
|---|---|---|
| Item type | `DA_<id>_ItemType` | `registering/ItemTypeFactory.cpp:151` |
| Recipe | `DA_<id>Recipe`, or `DA_<id>` if the id already contains `Recipe` | `registering/RecipeFactory.cpp:217-219` |
| Category | `DA_<id>` | `registering/CategoryFactory.cpp:118` |
| Scan data | `DA_<id>_ScanData` | `registering/ScanDataFactory.cpp:50` |
| Databank entry | `DA_<id>_DatabankEntry` | `registering/DatabankEntryFactory.cpp:152` |
| Story goal | `DA_StoryGoal_<id>` | `registering/StoryGoalRuleFactory.cpp:103-104` |
| Builder action | `DA_<id>_ConstructData` | `registering/BuilderActionFactory.cpp:117` |

---

## 2. ID notation (how an id string resolves to an object)

All lookups live in `util/Finders.cpp`.

| Kind | Tried, in order | Loads from disk? |
|---|---|---|
| **Item** (`searchItem`, `:175-219`) | Alias map (`item_type_register`/modify) → if the id contains `ItemType`: `DA_<id>`, `DA_<id>_01`. Otherwise: `DA_<id>_ItemType`, `DA_<id>_ItemType_01`, then any resident `DA_<id>` or `DA_<id>_*`. Each name tries Transient, then `FindObject`, then a `FindAllOf` scan, then a soft-load from `/Game/Data/ItemType/{,Deprecated,Modifications,Resource,WrecksAndScraps,BaseBuilding/BaseObjects,Tools,Deployables,Resource/Mega,BaseBuilding,…/Axum,…/Decorative}` and `/Game/Blueprints/Items/Resources` | **Yes** (soft-load fallback, `:89-130`) |
| **Recipe** (`searchRecipe`, `:221-273`) | Alias map → `DA_<id>Recipe` → (recursively with `<id>_`) `DA_<id>_Recipe`, `DA_<id>_` → `DA_<id>` → `FindAllOf` scan → soft-load from `/Game/Data/CraftingRecipes/{Processor/Ingots,…,VehicleCrafter,}` → nested `DA_GenericLockerRecipe.DA_<id>Recipe` | **Yes** (`:132-171`) |
| **Category** (`searchRecipeCategory`, `:275-331`) | `DA_<id>` on Transient → resident by exact name → unique resident whose name ends with `<id>` → soft-load from `/Game/Data/CraftingRecipes/Categories/{Fabricator,Processor,ModificationStation,VehicleBay,Builder,Builder/Deprecated,}` | **Yes** |
| **Scan data** (`searchScanData`, `:333-338`) | `DA_<id>_ScanData`: `StaticFindObject("/Engine/Transient.DA_<id>_ScanData")`, then name-only `StaticFindObject("DA_<id>_ScanData")` (`util/RegistryHelper.hpp:60-90`), then `FindObject("UWEScanData", name)` | **No** soft-load or asset-registry query. The object must already exist in memory. |
| **Databank entry** (`searchDatabankEntry`, `:340-345`) | `DA_<id>_DatabankEntry` (same strategy as scan data) | No |
| **Story goal** (`searchStoryGoal`, `:347-355`) | `DA_StoryGoal_<id>` (Transient/name), `DA_<id>_StoryGoal`, `DA_<id>_SG` | No |
| **Story-goal rule** (`:357-359`) | `DA_<id>` | No |
| **Builder action** (`:361-368`) | `DA_<id>_ConstructData`, then `DA_<id>` | No |

So vanilla `DA_Titanium_ScanData` is written as `"Titanium"`. A scan id that does not resolve **does not crash**: the rule entry is dropped with a warning (see §3.4).

Note: `RegistryHelper.hpp:73-75` says that name-only `StaticFindObject` "force-loads other /Game DA_* packages". The scan/databank/story-goal lookups do go through that name-only call. This doc does not verify whether it loads anything under UE4SS v4. **(Unverified)**

---

## 3. Recipes

Tables: `[[recipe]]` (create), `[[recipe_modify]]` (modify), `[[recipe_delete]]`, `[[recipe_register]]`. Parser: `parsing/RecipeParser.cpp`. Factory: `registering/RecipeFactory.cpp`.

### 3.1 `[[recipe]]` / `[[recipe_modify]]` keys

| Key | Type | Create | Modify | Semantics | Source |
|---|---|---|---|---|---|
| `id` | string | **required** | **required** | Create: the new object name (§1.4). Modify: resolved with `searchRecipe` (§2). Missing in modify mode → `recipe_modify X not found — skipping` | `RecipeParser.cpp:15-19`, `RecipeFactory.cpp:230-236` |
| `name` | string | **required** | optional | `FText`. The literal value `"Empty"` is treated as "not set" | `RecipeParser.cpp:21-25,38-39`, `RecipeFactory.cpp:295-296` |
| `description` | string | **required** | optional | Same as `name` | `RecipeParser.cpp:27-31,40-41` |
| `category` | string (category id) | **required (see pitfall)** | optional | Sets `Category`. Unknown in create mode → recipe aborted. Unknown in modify mode → warning and the rest still applies | `RecipeParser.cpp:33-51`, `RecipeFactory.cpp:300-301` |
| `icon` | string | optional | optional | `ITEM <itemId>` copies that item's `Thumbnail` soft ref, or falls back to `/Game/Utility/Editor/IconBaker/IconTextures/IconBaker_Misc/T_<id>_Icon.T_<id>_Icon`. Other forms are listed in §8. With no icon, a new recipe inherits the first output's Thumbnail | `RecipeParser.cpp:53-76`, `RecipeFactory.cpp:55-70,261-294` |
| `ingredients` | array of tables `{ <itemId> = int, ... }` | expected (warning if missing) | optional | **Replaces** the entire `Requirements` array if at least one entry is given. Items that fail to resolve, or amounts < 1, are skipped with a warning | `RecipeParser.cpp:78-95`, `RecipeFactory.cpp:105-110,309-312` |
| `outputs` | array of tables `{ <itemId> = int }` | expected | optional | **Replaces** the entire `Output` array if given. In create mode (or with `published`), each output item is also set to Published | `RecipeParser.cpp:97-114`, `RecipeFactory.cpp:314-317,333-338` |
| `unlocking_rule` | array of tables (§3.2) | optional | optional | Builds unlock rule sets. See §3.3 for replace semantics | `RecipeParser.cpp:116-160` |
| `remove_unlocking_rules` | bool | n/a | optional | When `true`, clears `UpdatedUnlockingRequirements` **and `Requirements` (ingredients)** | `RecipeParser.cpp:174-176`, `RecipeFactory.cpp:309-310,321-322` |
| `crafting_time` | **float** | optional (default 2.0) | optional | Must be a TOML float (`5.0`, not `5`). An integer logs a warning and is ignored | `RecipeParser.cpp:162-168`, `RecipeFactory.hpp:46`, `RecipeFactory.cpp:302-303` |
| `available_in_lifepod` | bool | optional | optional | `true` appends the recipe to `BP_Fabricator_Lifepod` CDO `Crafter.AllowedRecipesOverride`. `false` in modify mode removes the first matching entry | `RecipeParser.cpp:170-172`, `RecipeFactory.cpp:348-377` |
| `ordering_index` | int | optional | optional | `SetOrderingIndex` | `RecipeParser.cpp:178-180`, `RecipeFactory.cpp:258-259` |
| `published` | bool | optional (default true) | optional | Sets `PublishedStatus`. In modify mode it also adds the recipe to the `GetAllCraftingRecipes` hook list (needed for unpublished vanilla recipes) | `RecipeParser.cpp:182-184`, `RecipeFactory.cpp:249-256,344-347` |
| `default_recipe_state` (alias `DefaultRecipeState`) | `"Unlocked"` \| `"Locked"` | optional | optional | Applied **last**, so it overrides the automatic state | `RecipeParser.cpp:186-197`, `RecipeFactory.cpp:330-331` |

Automatic `DefaultRecipeState` (`RecipeFactory.cpp:324-331`):
* If any rule set was added → `Locked`.
* Else if (create mode, or `published`/`default_recipe_state` given) and published → `Unlocked`.
* Then `default_recipe_state`, if present, overrides both.

Other create-mode details:
* A new recipe is built from the first of `IsotonicDrink`, `FirstAidKit`, `Tadpole_HAUL_Chassis`, `Tadpole`, or any `UWECraftingRecipe` (`RecipeFactory.cpp:205-215`). Because the Transient clone uses `Template = nullptr`, only the class is inherited.
* Create mode sets `DuplicatesBuilderActionData = false` (`:304-305`).
* Create mode always clears unlock rules (`:321`).

### 3.2 `[[recipe.unlocking_rule]]` / `[[recipe_modify.unlocking_rule]]` keys

| Key | Type | Required | Semantics | Source |
|---|---|---|---|---|
| `set_id` | string | **yes (a missing key crashes, see §9)** | Rule set name. Written to the rule's `RuleName` as `FText`. Entries with the same `set_id`, even from several `[[…unlocking_rule]]` tables, are merged into **one** set | `RecipeParser.cpp:123-128`, `RecipeFactory.cpp:166-170`, `sdk/RecipeStructHelpers.hpp:171-175` |
| `pickup_items` | array of strings (item ids) | optional | One entry per id: `EventType=OnPickup(0)`, `Scope=PlayerSpecific(1)`, `RequiredCount=1`, `EventAsset=<ItemType>`. If the id is not an item but is a **recipe** id, the recipe's first output item is used | `RecipeParser.cpp:131-142`, `RecipeFactory.cpp:123-149` |
| `scan_data` | array of strings (scan ids, §2) | optional | One entry per id: `EventType=OnFullScan(10)`, `Scope=PlayerSpecific(1)`, `RequiredCount=1`, `EventAsset=<UWEScanData>` | `RecipeParser.cpp:144-155`, `RecipeFactory.cpp:151-164` |

No other keys are read. There is no TOML key for `RequiredCount`, `RequirementScope`, `EventType`, `OnFirstScan`, `OnRecipeUnlocked`, `OnDataCardCollected`, `EventTrackerVerbTag` or `EventTag`. The `ERecipeEventTypes` enum in the stubs also lists `OnFirstScan=5`, `OnRecipeUnlocked=15`, `OnDataCardCollected=20`, `OnEntitlement=25` and `Custom=255` (`sdk/Fixed.hpp:94-103`), but TOML only produces 0 and 10.

How each `FUWERecipeUnlockRuleEntry` is written (`sdk/RecipeStructHelpers.hpp:145-208`):
* `UpdatedUnlockingRequirements` gets one new element per `set_id`, created with `AddConstructed` (`InitializeValue`, `sdk/ScriptArrayHelpers.hpp:42-53`).
* `RuleName` is set to the `set_id`.
* For each entry, a new `Entries` element is constructed and these fields are written **by reflected property name**: `EventType` (uint8), `RequirementScope` (uint8), `RequiredCount` (int32).
* `EventAsset` is written only when non-null, via `AssignObjectLikeProperty`. That function writes a soft-object path for soft properties and a raw pointer for object properties (`:117-129`).
* `EventTrackerVerbTag` and `EventTag` are **never written**, so they keep their constructed default (empty `FGameplayTag`).
* Rule sets are added in `std::map` key order, i.e. **sorted alphabetically by `set_id`** (`registering/RecipeFactory.hpp:45`).
* Whether separate sets are OR-ed and entries inside a set AND-ed is game logic. **(inferred, not in SDF code)**

### 3.3 Replace and append semantics (modify mode)

From `RecipeFactory.cpp:307-331`:

```cpp
if (!ingredients.empty() || (modifyMode && removeRequirementsModify))
    RecipeStructHelpers::ClearArray(recipe, L"Requirements");          // :309-310
...
if (!modifyMode || !unlockingRules.empty() || removeRequirementsModify)
    RecipeStructHelpers::ClearUnlockingRequirements(recipe);           // :321-322
for (const auto& [ruleSet, entries] : unlockingRules) {
    RecipeStructHelpers::AddUnlockingRuleSet(recipe, ..., entries);    // :324-327
    recipe->SetDefaultRecipeState(ERecipeState::Locked);
}
```

* **`unlocking_rule` in `recipe_modify` REPLACES every existing rule.** If at least one entry resolved, the whole `UpdatedUnlockingRequirements` array, including all vanilla rule sets, is emptied before SDF's sets are added. Nothing is appended to the vanilla rules. If no entry resolved (every id unknown), `unlockingRules` stays empty and **the vanilla rules are left untouched**.
* **`remove_unlocking_rules = true`** empties `UpdatedUnlockingRequirements` **and also empties `Requirements` (the ingredient list)**. The flag is named `removeRequirementsModify`, and the same flag drives both clears. To keep ingredients, re-specify `ingredients` in the same table. With no rules left and no `published`/`default_recipe_state` key, the recipe keeps its current `DefaultRecipeState`. If that was `Locked`, the recipe can no longer unlock, so add `default_recipe_state = "Unlocked"` **(inferred consequence)**.
* `ingredients` and `outputs` each fully replace their array when present. Scalars only change when their key is present.
* Create mode always clears unlock rules first, so a new recipe has only its own rules.

### 3.4 What happens when a scan id does not resolve

`addUnlockingRequirementScanData(set, "X")` calls `Finders::searchScanData("X")`, which returns `nullptr`. The function then returns `false` (`RecipeFactory.cpp:151-157`), and the parser logs `Failed to add scan data rule to rule set S of recipe R` (`RecipeParser.cpp:150-151`). The entry is skipped and no null `EventAsset` is written. If a set gets no entries, it is never created and you see `Recipe R has no unlocking rules in rule set S` (`RecipeParser.cpp:157-158`).

* Create mode with **all** ids unresolved: no rules, and the recipe defaults to **Unlocked** (`RecipeFactory.cpp:328-329`). It is available from the start.
* Modify mode with all ids unresolved: the vanilla rules are kept (§3.3).

### 3.5 Several mods modifying the same recipe

Nothing is merged. Each `[[recipe_modify]]` table is a separate `RecipeFactory` that runs immediately against the same `UObject` in traversal order (§1.2; `RecipeParser.cpp:252-265`).
* Scalars: the last table that sets a key wins.
* `ingredients`/`outputs`: the last table that specifies them replaces the whole list.
* Unlock rules: the last table with a resolving `unlocking_rule` (or `remove_unlocking_rules`) wipes all earlier rules, including another mod's. Sets merge by `set_id` **only within one table**.
* On a re-apply the whole sequence replays in the same order, so the final state is deterministic.

### 3.6 `[[recipe_delete]]` and `[[recipe_register]]`

* `[[recipe_delete]] id = "<recipeId>"` is implemented as a modify that sets `category = "Fabricator"` (the Fabricator root category) (`RecipeParser.cpp:267-289`). That it then disappears from the UI is **(inferred)**. The Lua docs describe it as "moves … to an invalid category" (`api/types/sdf.lua:51`).
* `[[recipe_register]] id = "<alias>", path = "/Game/…/DA_X.DA_X"` uses `StaticFindObject`, or soft-loads the path. It adds the recipe to the registry and binds `id` as an alias for `searchRecipe` (`RecipeParser.cpp:208-234`, `RecipeFactory.cpp:384-397`). This runs before any other recipe table in any file.

### 3.7 Example (verbatim from `examples/recipes.toml`)

```toml
[[recipe_modify]]
id = "MetalSalvage"
description = "This is a modified description :)"
available_in_lifepod = false # You can override the lifepod state
ordering_index = -999

[[recipe_modify.ingredients]]
MetalSalvage = 2
Copper = 2

[[recipe_modify.outputs]]
Titanium = 6

[[recipe_modify]]
id = "BuilderTool"
remove_unlocking_rules = true # This will remove all unlocking requirements. Not necessary when overwriting.

[[recipe]]
id = "CustomRecipe"
name = "Custom Recipe"
description = "This is a custom and data driven recipe"
available_in_lifepod = true
category = "CustomCategory"
icon = "ITEM CookedBluemoon"
crafting_time = 5.0

[[recipe.ingredients]]
Titanium = 2

[[recipe.outputs]]
CookedBluemoon = 6

[[recipe.unlocking_rule]]
set_id = "PickupRuleSet"
pickup_items = [
    "Titanium"
]

[[recipe.unlocking_rule]]
set_id = "ScanDataSet"
scan_data = [
    "Titanium"
]
```

Note: in that `BuilderTool` example, `remove_unlocking_rules = true` also clears BuilderTool's ingredients (§3.3).

Gating a vanilla recipe behind a scan **(composed example, not from the repo)**:

```toml
[[recipe_modify]]
id = "Knife"
[[recipe_modify.unlocking_rule]]
set_id = "ScanKnifeFragment"
scan_data = ["MyKnifeFragment"]   # resolves DA_MyKnifeFragment_ScanData
```

---

## 4. Scan data

Tables: `[[scan_data]]` (create `DA_<id>_ScanData` on Transient) and `[[scan_data_modify]]` (find an existing `DA_<id>_ScanData`). Parser: `parsing/ScanDataParser.cpp`. Factory: `registering/ScanDataFactory.cpp`.

| Key | Type | Required | Semantics | Source |
|---|---|---|---|---|
| `id` | string | yes | Scan id (§2) | `ScanDataParser.cpp:23-27` |
| `scan_duration` | **float** (must be a TOML float; an integer crashes, see §9) | optional | `ScanDuration` | `ScanDataParser.cpp:31-32`, `ScanDataFactory.cpp:69-70` |
| `num_required` | int | optional | `NumRequired` (fragment count) | `ScanDataParser.cpp:33-34`, `ScanDataFactory.cpp:71-72` |
| `is_fragment` | bool | optional | `bIsFragment` | `ScanDataParser.cpp:35-36`, `ScanDataFactory.cpp:73-74` |
| `encyclopedia` | string (databank id) | optional | Resolves `DA_<id>_DatabankEntry` and writes the single `EncyclopediaEntry` ref (**replace**). If not found: warning, no change | `ScanDataParser.cpp:38-39`, `ScanDataFactory.cpp:78-83` |
| `encyclopedia_path` | string (soft path, optional `PATH ` prefix) | optional | Writes `EncyclopediaEntry` via `ImportText` (no load). **Takes precedence** over `encyclopedia` | `ScanDataParser.cpp:40-41,11-17`, `ScanDataFactory.cpp:76-77` |
| `unlock_story_goal` | string (story goal id) | optional | Resolves the goal (§2) and writes the single `UnlockStoryGoal` ref (**replace**). If not found: warning | `ScanDataParser.cpp:42-43`, `ScanDataFactory.cpp:85-96` |

All values are **single values**. Nothing is a list and nothing is appended. The source has no `ExtraUnlocks`, `ExtraStoryGoals`, `UnlockedStoryGoalsRef` or recipe-unlock keys. The only scan-related matches for those names are the two fields above (`sdk/Types.hpp:84-94`).

* **Unlocking a recipe from a scan:** not possible from the scan side. Put `scan_data = ["<scanId>"]` in the recipe's `unlocking_rule` (§3.2).
* **Unlocking a story goal from a scan:** exactly one, via `unlock_story_goal`, which overwrites any vanilla value. What the game does with `UnlockStoryGoal` on scan is **(inferred)**.
* **Unlocking a databank entry from a scan:** one, via `encyclopedia` / `encyclopedia_path`. Alternatively, chain them: the scan sets story goal G, and the databank entry has `unlocked_by = "'G'"` (§6).

Create-mode specifics (`ScanDataFactory.cpp:45-67`):
* The "template" is the first resident `UWEScanData` (`FindFirstOf`, `:46`), which is effectively arbitrary.
* On every apply, **`EncyclopediaEntry`, `UnlockStoryGoal`, `ScanDuration` and `NumRequired` are copied from that template** (`:59-67`). The TOML values then override them. A new scan that does not set `encyclopedia*`/`unlock_story_goal` therefore **inherits some vanilla scan's databank entry and story goal**.
* `PublishedStatus` is set to `Published`.

In both modes the object is added to the `UWEScanData` registry bucket and to `registeredScanData`, which the `GetAllScanData` hook appends (`ScanDataFactory.cpp:98-100`, `util/Hooks.cpp:181-183`). For `scan_data_modify` this also appends a vanilla scan that the original getter already returns, which can create a duplicate entry **(inferred; the hook does not de-duplicate, `util/Hooks.cpp:42-53`)**.

Modify mode with an unknown id: `ScanData X failed to modify` (`ScanDataParser.cpp:45-46`).

Example (verbatim, `examples/scans.toml`):

```toml
[[scan_data]]
id = "CustomScan"
scan_duration = 2.5
num_required = 1
is_fragment = false
# Link to a databank entry id (created via [[databank_entry]]) and/or a story goal.
encyclopedia = "CustomDatabankEntry"
unlock_story_goal = "CustomStoryGoal"
```

---

## 5. Story goals

`[[story_goal]]` (create only; there is no modify table). Code: `parsing/StoryGoalParser.cpp`, `registering/StoryGoalRuleFactory.cpp:98-116`.

| Key | Type | Required | Semantics |
|---|---|---|---|
| `id` | string | yes | Creates `DA_StoryGoal_<id>` on Transient (`StoryGoalRuleFactory.cpp:103-104`) |
| `type` | `"Databank"` \| `"Player"` \| `"World"` | optional (default `NotSet`) | `StoryGoalType`. Any other value logs a warning and the goal is skipped (`StoryGoalParser.cpp:13-17,28-34`) |

Story goals are parsed first in each apply (`Mod.cpp:148`). To reference one from elsewhere, use the bare id. Lookup tries `DA_StoryGoal_<id>`, then `DA_<id>_StoryGoal`, then `DA_<id>_SG` (`util/Finders.cpp:347-355`). Vanilla goals use whichever naming matches, e.g. `hidden_by = "Rebreather_Crafted"` in the example. SDF has no API to *complete* a story goal. It only creates goal assets and wires references to them.

---

## 6. Databank entries

`[[databank_entry]]` creates `DA_<id>_DatabankEntry`. `[[databank_entry_modify]]` finds an existing `DA_<id>_DatabankEntry` (`registering/DatabankEntryFactory.cpp:150-152`). Parser: `parsing/DatabankEntryParser.cpp`. `databank_entry_delete` is commented out (`:142-166`).

| Key | Type | Create | Modify | Semantics | Source |
|---|---|---|---|---|---|
| `id` | string | req | req | | `:16-20` |
| `title` | string | **req** | opt | `EntryTitle`. Literal `"Empty"` is treated as unset | `:22-26,34-35`; factory `:160-161` |
| `text` | string | expected (warning only; the entry is still created with text `"Empty"`) | opt | `EntryText` | `:28-31,36-37`; factory `:162-163` |
| `icon` | string (§8) | opt | opt | `EntryImage` | `:39-54`; factory `:158-159` |
| `categories` | array of strings | opt | opt | **Replaces** the `Categories` `TArray<FText>` | `:56-64`; factory `:165-173` |
| `unlocked_by` | string (rule DSL below) | opt | opt | Builds a `UWEStoryGoalRule` tree and sets `UnlockingRequirements` (**replace**) | `:66-78`; factory `:175-176` |
| `hidden_by` | string (story goal id) | opt | opt | `HideOnStoryGoal`. If unresolved, the **whole entry is aborted** | `:80-83`; factory `:177-178` |
| `audio` | string soft path (`PATH ` prefix optional) | opt | opt | Soft-loads the path. Assigns the first existing property among `EntryAudio, Audio, VoiceOver, Narration, NarrationAudio, Sound, SoundWave, PDAAudio, LogAudio` | `:93-97`; factory `:78-86,115-140,180-186` |
| `triggered_dialogue` | string soft path | opt | opt | Soft-loads a `UWEDialogueStoryEvent` and sets `TriggeredDialogue` | `:98-102`; factory `:104-111,188-191` |

### 6.1 `unlocked_by` rule DSL (`parsing/generic/StoryGoalRuleParser.cpp`)

**All whitespace is removed before parsing** (`:75-77`), including inside quotes.

| Syntax | Meaning | Source |
|---|---|---|
| `'GoalId'` | `UWERequiredStoryGoalRule` with `RequiredStoryGoalRef` = the goal. An unresolved goal makes the whole parse fail | `:11-22`, `StoryGoalRuleFactory.cpp:79-83` |
| `And[r1,r2,…]` | `UWEStoryGoalRuleAnd` | `:34-70` |
| `Or[r1,r2,…]` | `UWEStoryGoalRuleOr` | same |
| `Count[n;r1,r2,…]` | `UWEStoryGoalRuleCount`, `MinimumCount = n` | `:42-52`, factory `:72-77` |
| `Negate(r)` | **Broken: infinite recursion, crashes the game** (§9) | `:23-33` |

The top-level rule is named `DA_<entryId>`. Nested rules are named `<Class>_SDF_<n>` under the parent rule (`StoryGoalRuleFactory.cpp:14-25`). If parsing or registration fails, the entry is skipped (`DatabankEntryParser.cpp:68-76`).

Example (verbatim, `examples/databank.toml`):

```toml
[[story_goal]]
id = "CustomStoryGoal"
type = "Databank"

[[databank_entry]]
id = "CustomDatabankEntry"
icon = "PATH /Game/UI/Materials_test/Glitch/T_UI_Alterra_LOgo.T_UI_Alterra_LOgo"
title = "Custom Databank Entry"
text = """
This is a custom databank entry for testing SDF PDA support, including optional audio logs.

Have fun with custom databank entries!
"""
categories = [
    "A Category",
    "Another Category"
]
unlocked_by = "'CustomStoryGoal'"
hidden_by = "Rebreather_Crafted"
```

New and modified entries are added to `registeredDatabankEntries`, which the `GetAllDatabankEntries` hook appends (`DatabankEntryFactory.cpp:193-195`, `util/Hooks.cpp:175-177`). As with scans, a modified vanilla entry may be listed twice **(inferred)**.

---

## 7. Other tables (complete key lists)

### 7.1 Categories: `[[category]]`, `[[category_modify]]`, `[[category_delete]]` (`parsing/CategoryParser.cpp`)

| Key | Type | Create | Notes |
|---|---|---|---|
| `id` | string | req | Object `DA_<id>` |
| `name` | string | req | |
| `description` | string | opt | |
| `crafted_by` | `Fabricator`\|`ModificationStation`\|`Processor`\|`BuilderTool`\|`VehicleFabricator` | req | `Processor` maps to `ECrafterType::Refinery` (`:14-20,42-51`) |
| `parent_category` | string | opt | Not applied to cooked `/Game` categories (`registering/CategoryFactory.cpp:167-168`) |
| `icon` | string (§8) | opt | |
| `ordering_index` | int | opt | |
| `show_when_empty` | bool | opt | |

`[[category_delete]] id = "X"` sets `ParentCategory = nullptr` (`:130-153`).

### 7.2 Item types: `[[item_type]]`, `[[item_type_modify]]` / `[[item_modify]]`, `[[item_type_register]]` (`parsing/ItemTypeParser.cpp`)

| Key | Type | Notes |
|---|---|---|
| `id` | string | Required. Creates `DA_<id>_ItemType` |
| `name`, `description` | string | Required in create mode |
| `path` | string | Modify only: explicit object path to find or soft-load (`registering/ItemTypeFactory.cpp:155-167`) |
| `template` | string item id | Create: the base class. Modify: copies consume/gameplay data from it (`ItemTypeFactory.cpp:143-147,231-234`). Note that the Transient clone is `Template=nullptr`; specific fields are copied explicitly (`:208-230`) |
| `type_tag`, `equipment_slot`, `pickup_cue_tag`, `drop_cue_tag` | string (gameplay tag) | Create default `type_tag` = `ItemType.Custom.<id>` (`:244-247`) |
| `use_from_inventory`, `tool`, `published` | bool | |
| `consume_effects` | string array | GameplayEffect class paths applied on use, for example `"/Game/X/GE_Y.GE_Y_C"`. Replaces the list copied from `template`; `[]` clears it. A path that does not load is skipped with a warning |
| `icon` | string (§8) | |
| `actor_path` | string class path | `ActorClass` |
| `tunable_data` | inline table `{Food = 20.0}` or array of tables | **Merges** keys in modify mode. Create mode replaces (`MapHelpers::ApplyTunableData`, `ItemTypeFactory.cpp:265-273`) |
| `replace_tunable_data` | same shape | Empties `TunableData` first. Takes precedence over `tunable_data` |
| `gameplay_tag` / `gameplay_tags` | array of `{ tag = "..." }` | Appended without duplicates |
| `replace_gameplay_tags` | array of `{ tag = "..." }` | Empties `GameplayTags` first, then adds |
| `adaptation` / `adaptations` | array of `{ tag = "..." }` | Currently added as gameplay tags (`ItemTypeParser.cpp:156-158`) |

`[[item_type_register]] id, path` binds a cooked item to an alias (`ItemTypeFactory.cpp:282-294`).

### 7.3 Builder actions: `[[builder_action]]`, `[[builder_action_modify]]` (`parsing/BuilderActionParser.cpp`)

Keys: `id` (req), `path` (modify only: explicit object path to find or soft-load), `recipe` (req on create; on modify copies everything here except the unlock state and rules; copies the recipe's name, description, thumbnail, category, `DefaultRecipeState` and **unlock rules**, `BuilderActionFactory.cpp:123-132`), `secondary_description`, `power_drain`, `power_generation` (alias `power_gain`), `remove_power_text` (bool), `ghost_mesh` (soft path), `category` (`sculpt`, `base`, `world`, `interior`, `predefined`), `spawn_as_dynamic`, `deconstruct_only`, `render_ghost_overlay_separately`, `use_ghost_camera_offset_override` (bools), `ghost_camera_offset`, `location_snap_size`, `interact_distance` (**floats**), `snapping` (`freeform`, `base`, `none`).

Modify-mode caveats (`registering/BuilderActionFactory.cpp`):
* Changes only the keys you give, on top of the existing action. Unlock rules, menu category, event tag, placement params and `bSpawnAsDynamicItem` are kept.
* `power_drain` wins over `power_generation` (`:137-144`).

---

## 8. Icon notation (`parsing/generic/IconParser.cpp`)

| Form | Behaviour |
|---|---|
| `DEFAULT` | `T_DefaultImage` |
| `ITEM <itemId>` | The item's already-loaded Thumbnail. Recipes handle `ITEM` themselves (§3.1) |
| `PATH <object path>` | `StaticFindObject`, then a soft-load |
| `FILE <rel>` | Imports the PNG from `ue4ss/Mods/<Mod>/<rel>`. **Not recommended:** the texture lives on `/Engine/Transient`, which the UI cannot load, and this is the likely cause of a crash when the inventory opens. Use a cooked texture with `PATH`. Uses a cooked `/Game/Mods/<Mod>/Icons/T_<stem>` only if the PNG is missing |
| `FILE MOD <rel>` | Same as `FILE <rel>` |
| `FILE SDF <rel>` | Imports from `ue4ss/Mods/<Mod>/SDF/<rel>`. Same crash risk as `FILE <rel>` |
| `FILE UE4SS <rel>` | Imports from `ue4ss/<rel>`. Same crash risk as `FILE <rel>` |

---

## 9. Pitfalls and crash risks (found in code)

**Hard crashes (null dereference or unbounded recursion):**

1. **`unlocking_rule` without `set_id`.** `unlockingRuleTable->get("set_id")->is_string()` dereferences the `nullptr` that `get` returns (`parsing/RecipeParser.cpp:123`). Always include `set_id`.
2. **`[[recipe]]` without `category`, or a non-string `category`.** The parser only warns (`:33-35`), then calls `table["category"].as_string()->get()` on a null pointer (`:43-44`). The same happens in modify mode if `category` is present but not a string.
3. **Integer where a float is expected.** `scan_duration`, `ghost_camera_offset`, `location_snap_size` and `interact_distance` check `is_number()` and then call `as_floating_point()->get()`. That pointer is null for TOML integers (`ScanDataParser.cpp:31-32`, `BuilderActionParser.cpp:116-121`). Write `2.0`, not `2`. (`crafting_time` checks `is_floating_point` and only warns. `tunable_data` handles both.)
4. **`Negate(...)` in `unlocked_by`.** `parseRuleSegment` recurses on the unchanged string, which overflows the stack (`StoryGoalRuleParser.cpp:23-26`).
5. **Story-goal rule classes not resident.** If `FindFirstOf("UWEStoryGoalRuleAnd"/…)` finds nothing, `registerBase` returns null, and `entry->GetRules()` / `SetRuleToNegate` / `SetMinimumCount` / `SetRequiredStoryGoalRef` dereference it (`StoryGoalRuleFactory.cpp:16-17,54-83`).
6. **`unlock_story_goal` writes a raw `UObject*`** into the `UnlockStoryGoal` property whatever the property type is (`ScanDataFactory.cpp:87-89`). If that property is a `TSoftObjectPtr`, this corrupts it. SDF does not check the type. **(Risk inferred; the property type is not declared in the stubs, `sdk/Types.hpp:92-93`.)**
7. The C++ API `DeleteRecipeCategory` dereferences an unresolved category (`api/cpp/SDF.cpp:58-61`).

**Silent or behavioural traps:**

* `remove_unlocking_rules = true` also wipes the ingredients (§3.3).
* `unlocking_rule` in `recipe_modify` replaces all vanilla rules. It is never additive.
* A new recipe whose unlock ids all fail to resolve becomes **Unlocked** (§3.4).
* A new `[[scan_data]]` inherits an arbitrary vanilla scan's `EncyclopediaEntry`, `UnlockStoryGoal`, `ScanDuration` and `NumRequired` (§4).
* A malformed table, for example a top-level key that is not an array of tables, or a non-table element, hits `return` instead of `continue`. That **aborts parsing of every remaining file of that kind** in the apply (e.g. `RecipeParser.cpp:238-241`, `ScanDataParser.cpp:54-57`, `StoryGoalParser.cpp:44-46`). Malformed ingredient/output/rule entries abort the rest of that recipe (`RecipeParser.cpp:80-83,119-126`).
* A `hidden_by` that does not resolve aborts the whole databank entry (`DatabankEntryParser.cpp:80-83`).
* The literal string `"Empty"` for `name`, `description` or `title` is treated as "not set".
* `scan_data` / `databank` / `story_goal` lookups never load assets (§2). A vanilla asset that is not in memory at `LoadMapPost` will not resolve.
* `[[scan_data]] encyclopedia` → an SDF databank entry fails on the first apply because of ordering (§1.2).
* `bio_mod` tables are ignored.
* `HookCreateAsset` reports databank entries as `AssetType.Category`, not `DatabankEntry` (`DatabankEntryFactory.cpp:198`).

**How SDF avoids the `UWERecipeUnlockRuleEntry` / `EventAsset` crash class:**

* Unlock rules are kept host-side as plain `UnlockRuleEntryDesc {uint8 EventType; uint8 RequirementScope; int32 RequiredCount; UObject* EventAsset;}` (`sdk/RecipeStructHelpers.hpp:131-137`; comment at `registering/RecipeFactory.hpp:44`, "never write stub unlock structs into game memory").
* They are written into game memory only through reflection (`RecipeStructHelpers.hpp:116`, "never memcpy stub FUWERecipeUnlock* into game arrays"): `GetPropertyByName`, `ContainerPtrToValuePtr`, with every property pointer null-checked (`:153-205`).
* Array elements are allocated with the property's real element size and alignment and initialised with `InitializeValue` (`sdk/ScriptArrayHelpers.hpp:42-53`).
* `EventAsset` is written only for non-null assets (`RecipeStructHelpers.hpp:201`). The soft/object kind is chosen from the live property (`:117-129`).
* SDF never **reads** `EventAsset` or the existing rule entries. It only clears whole arrays (`ClearArray`, `:83-89`) and appends.
* Unresolved assets are filtered out before rules are built (`RecipeFactory.cpp:129-132,151-157`).
* Exception: builder actions copy the recipe's `UpdatedUnlockingRequirements` `TArray` by value through a stub setter (`BuilderActionFactory.cpp:131`). Whether that is a deep copy depends on the UE4SS `TArray` copy semantics. **(Unverified risk)**

**Other defensive measures:**
* Applies never throw out of the `LoadMap` hook (`Mod.cpp:188-197`).
* The registry hook skips null or dead entries (`util/Hooks.cpp:42-53`).
* `AddToRegistry` is wrapped in `try/catch` (`util/RegistryHelper.cpp:392-431`).
* Content is applied only in `LoadMapPost`, not `LoadMapPre` (Proton access violations, `Mod.cpp:203-207`).
* Category soft-loads are avoided in `FindExisting` (`util/RegistryHelper.hpp:73-77`).

---

## 10. Lua API (`api/lua/`, type stubs in `api/types/*.lua`)

**Availability:** `SDF_Lua::RegisterLuaTypes` is called only under `#ifdef DEVELOPMENT` (`Mod.cpp:239-245`). `CMakeLists.txt` defines only `TOML_ENABLE_SIMD=0` and `NOMINMAX` (`CMakeLists.txt:21,119`), so a normal build has **no `SDF` Lua global**. The C++ API (`sdf_get_sdf` export, `api/cpp/SDF.cpp:77-81`) is always present.

When it is available, global `SDF` (`api/lua/SDF.cpp:120-135`):

| Function | Notes |
|---|---|
| `SDF.Event` enum | `PreTraverse=0, PostTraverse=1, PreCategory=2, PostCategory=3, PreRecipe=4, PostRecipe=5, PreDatabankEntry=6, PostDatabankEntry=7`. Fired from `Mod.cpp:143-164`. There are no events for items, scans, story goals or builder actions. Pre/PostTraverse both fire after the scan |
| `SDF.AssetType` enum | `Recipe=0, Category=1, DatabankEntry=2` |
| `SDF.HookEvent(fn(event)) -> id` | |
| `SDF.HookCreateAsset(fn(type, id, obj)) -> id` | Fired by recipe, category and databank factories |
| `SDF.Unhook(id)` | |
| `SDF.CreateRecipe(id) -> SDFRecipe` | `RecipeFactory(id, false)` |
| `SDF.ModifyRecipe(id) -> SDFRecipe` | `RecipeFactory(id, true)` |
| `SDF.DeleteRecipe(id)` | Same as `recipe_delete` |

`SDFRecipe` methods (`api/lua/SDFRecipe.cpp:273-293`): `setName`, `setDescription`, `setCategory(str|obj)`, `setIcon(str|obj|softref)`, `addIngredient(item, n)`, `addOutput(item, n)`, `addItemPickupUnlockingRequirement(setId, item)`, `addScanDataUnlockingRequirement(setId, scan)`, `removeUnlockingRequirements()`, `setCraftingTime`, `setAvailableInLifepod`, `setOrderingIndex`, `createOrModifyRecipe() -> UObject|nil`. There is no `setPublished` or `setDefaultRecipeState`.

* `addScanDataUnlockingRequirement` is the same `RecipeFactory` call as TOML `scan_data`. Under `ModifyRecipe` it therefore **replaces all existing unlock rules** when `createOrModifyRecipe()` runs (§3.3).
* `removeUnlockingRequirements()` is TOML `remove_unlocking_rules`: it also clears the ingredients.
* Lua changes are not replayed on later applies unless you make them inside a `HookEvent` callback, e.g. on `PostRecipe`. Lua calls made before a map has loaded can fail to resolve ids (the stub says it returns nil if "executed too early", `api/types/recipe.lua:93`). **(inferred)**

---

## 11. Checklist for content authors

* Put files under `ue4ss/Mods/<YourMod>/SDF/…/*.toml`. Enable the mod in `mods.txt` (`YourMod : 1`) or add `enabled.txt`.
* Always give `set_id` in an unlocking rule. Always give `category` in `[[recipe]]`. Write floats with a decimal point.
* Do not use `Negate(...)`.
* To add a scan gate to a vanilla recipe, repeat the vanilla rules you want to keep in the same `[[recipe_modify]]`. They are replaced, not merged.
* If you use `remove_unlocking_rules`, re-state `ingredients` and set `default_recipe_state = "Unlocked"`.
* Give new `[[scan_data]]` explicit `encyclopedia*` and `unlock_story_goal` values to avoid inheriting a vanilla scan's.
* Check `UE4SS.log` for `SDF` warnings. Every unresolved id is logged.

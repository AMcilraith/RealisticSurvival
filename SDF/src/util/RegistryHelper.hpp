//
// Created by Limo on 09/06/2026.
//

#pragma once

#include "sdk/Types.hpp"
#include "UtfN.hpp"

#include <optional>
#include <string>

/**
 * Runtime data assets stay under /Engine/Transient with stable object names so every
 * multiplayer peer resolves the same soft path: /Engine/Transient.DA_<Id>_ItemType.
 * Inventing UPackages crashes SN2; parasitizing arbitrary /Game packages breaks MP
 * because each peer would pick a different outer.
 *
 * SoftPathRemapper rewrites host/client inventory soft refs onto each peer's local
 * Transient asset by object name after LoadMap and during follow-up ticks.
 *
 * Icons alone may rename under a deterministically chosen /Game package for UI streaming.
 */
class RegistryHelper {
    static void InitCache();

    static UObject* FindOrCreatePackage(const std::wstring& packagePath);
    static uintptr_t StaticConstructTemplateInternal(
        UObject* base,
        const std::string& objectName,
        const std::string& packageKind,
        const std::optional<UObject*>& overrideOuter);

public:
    /** Preferred soft path: always /Engine/Transient.<ObjectName> for MP parity. */
    static std::wstring StablePackagePath(const std::string& packageKind, const std::string& objectName);
    static std::wstring StableObjectPath(const std::string& packageKind, const std::string& objectName);

    /** Deterministic /Game package for icon textures only (sorted allowlist). */
    static UObject* FindStableContentOuter();

    /** Reset cached icon outer between map applies so Pre/Post don't lock a bad outer. */
    static void ResetStableOuterCache();

    /**
     * Keep content assets on Transient (MP-stable soft path). Root flags only.
     * Do not rename ItemTypes/Recipes into random /Game packages.
     */
    static UObject* MakePersistentAsset(UObject* asset);

    /** True when the object lives under the engine Transient package (MP-stable SDF outer). */
    static bool LivesOnEngineTransient(UObject* obj);

    /** Cooked /Game DA_* package.Object with matching names — never Rename these. */
    static bool IsCookedPrimaryAsset(UObject* obj);

    /** Rename a mis-parented SDF asset (e.g. GenericLockerRecipe child) onto Transient. */
    static UObject* EnsureTransientOuter(UObject* asset, const std::string& objectName);

    template <typename T, typename = std::enable_if_t<std::is_base_of_v<UObject, T>>>
    static T* FindExisting(const std::string& packageKind, const std::string& objectName) {
        const auto path = StableObjectPath(packageKind, objectName);
        if (auto* byPath = reinterpret_cast<T*>(
                UObjectGlobals::StaticFindObject(nullptr, nullptr, path.c_str())))
            return byPath;

        // Transient fallback (pre-rename or Proton when no /Game outer was available).
        const auto transient = L"/Engine/Transient." + UtfN::StringToWString(objectName);
        if (auto* byTransient = reinterpret_cast<T*>(
                UObjectGlobals::StaticFindObject(nullptr, nullptr, transient.c_str())))
            return byTransient;

        // Name-only StaticFindObject force-loads other /Game DA_* packages. Doing that
        // during LoadMapPre AVd on DA_ResourcesAdvancedMaterials (0xC0000005). Categories
        // that are already resident are found via FindAllOf in searchRecipeCategory.
        if (packageKind == "Categories")
            return nullptr;

        // Name-only also hits cooked /Game DA_* assets. Do not Rename those — that
        // yanked Fabricator/Vehicles categories off their packages. Only rehome
        // nested SDF clones (e.g. GenericLockerRecipe.DA_Tadpole_Seafrog_ChassisRecipe).
        auto* named = reinterpret_cast<T*>(
            UObjectGlobals::StaticFindObject(nullptr, nullptr, UtfN::StringToWString(objectName).c_str()));
        if (!named)
            return nullptr;
        if (LivesOnEngineTransient(named) || IsCookedPrimaryAsset(named))
            return named;
        // Do not Rename resident objects onto Transient (Shipping AV in UStruct::Link).
        return named;
    }

    /**
     * Find existing persistent SDF asset or construct under Transient then rename to /Game.
     * packageKind examples: "ItemTypes", "Recipes", "Categories", "Databank", "BuilderActions",
     * "BioMods", "StoryGoals", "ScanData"
     */
    template <typename T, typename = std::enable_if_t<std::is_base_of_v<UObject, T>>>
    static T* FindOrConstructPersistent(T* base, const std::string& objectName, const std::string& packageKind) {
        if (auto* existing = FindExisting<T>(packageKind, objectName))
            return existing;
        return reinterpret_cast<T*>(
            StaticConstructTemplateInternal(base, objectName, packageKind, std::nullopt));
    }

    /** Legacy helper — prefer FindOrConstructPersistent for new content. */
    template <typename T, typename = std::enable_if_t<std::is_base_of_v<UObject, T>>>
    static T* StaticConstructTemplate(T* base, const std::string& name, const std::optional<UObject*> overrideOuter = std::nullopt) {
        return reinterpret_cast<T*>(StaticConstructTemplateInternal(base, name, "Runtime", overrideOuter));
    }

    /** Clone beside a cooked template (same package outer + Template=base). */
    template <typename T, typename = std::enable_if_t<std::is_base_of_v<UObject, T>>>
    static T* ConstructBeside(T* base, const std::string& objectName) {
        if (!base)
            return nullptr;
        UObject* outer = base->GetOutermost();
        if (!outer)
            outer = base->GetOuterPrivate();
        const std::optional<UObject*> overrideOuter{outer};
        return reinterpret_cast<T*>(
            StaticConstructTemplateInternal(base, objectName, "Recipes", overrideOuter));
    }

    /** Engine Transient UPackage (`/Engine/Transient`) if already loaded. */
    static UObject* FindEngineTransientPackage();

    /**
     * Construct a new category under Transient (never as an export in a cooked
     * /Game category package — that AVd while spawning ExtraBlueprints siblings).
     */
    static uintptr_t StaticConstructOnTemplateOuterImpl(UObject* base, const std::string& objectName);

    template <typename T, typename = std::enable_if_t<std::is_base_of_v<UObject, T>>>
    static T* StaticConstructOnTemplateOuter(T* base, const std::string& objectName) {
        return reinterpret_cast<T*>(StaticConstructOnTemplateOuterImpl(base, objectName));
    }

    static void AddToRegistry(UUWEPrimaryDataAssetBase* asset, const std::string& type);

    /**
     * ImportBufferAsTexture2D / ImportFileAsTexture2D produce RF_Transient textures.
     * SoftObject Thumbnail soft-refs async-load by path — /Engine/Transient.* fails in UI even
     * when the object is GC-rooted. Rename under a loaded /Game package outer when possible,
     * mark NeverStream + Public|Standalone|RootSet, and keep a strong root.
     */
    static UTexture2D* MakePersistentIconTexture(UTexture2D* texture, const std::string& preferredName);

    /** Soft-path candidates for cooked mod icon assets (ExtraItems / .pak). */
    static UTexture2D* TryLoadCookedModIcon(const std::string& modName, const std::string& textureStem);

    /** Register custom runtime icon texture in SDF's lookup tables. */
    static void RegisterCustomIcon(UTexture2D* texture, const std::string& name);

    /** Check if an object is a known custom icon texture. */
    static bool IsCustomIcon(UObject* object);

    /** Look up a registered custom icon texture by asset name, full path, or without T_ prefix. */
    static UTexture2D* FindCustomIcon(const std::wstring& nameOrPath);

    /** Look up a custom icon from a raw soft-object pointer and optional soft property. */
    static UTexture2D* FindCustomIcon(const void* softValuePtr, FProperty* softProp);
};

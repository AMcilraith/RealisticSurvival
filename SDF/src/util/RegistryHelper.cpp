//
// Created by Limo on 09/06/2026.
//

#include "util/RegistryHelper.hpp"

#include "sdk/SoftObjectHelpers.hpp"
#include "util/Finders.hpp"
#include "util/Log.hpp"
#include "UObject.hpp"
#include "UObjectGlobals.hpp"
#include "UObjectMacros.hpp"
#include "UPackage.hpp"
#include "UnrealFlags.hpp"
#include "CoreUObject/UObject/UnrealType.hpp"
#include "UtfN.hpp"

#include <algorithm>
#include <format>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using namespace RC;
using namespace Unreal;

static UObject* assetRegistrySubsystem = nullptr;
// Strong roots for PNG icons — SoftObject Thumbnail alone does not prevent GC.
static std::vector<UTexture2D*> g_RootedIconTextures;
static std::mutex g_CustomIconsMutex;
static std::unordered_map<std::wstring, UTexture2D*> g_CustomIconsByName;
static std::unordered_set<UTexture2D*> g_KnownCustomIcons;

void RegistryHelper::InitCache() {
    if (!assetRegistrySubsystem) {
        std::vector<UObject*> list{};
        UObjectGlobals::FindAllOf(L"UWEAssetRegistrySubsystem", list);

        for (const auto& obj : list) {
            if (!obj->GetFullName().contains(L"/Engine/Transient.GameEngine"))
                continue;
            assetRegistrySubsystem = obj;
            break;
        }
    }
}

/**
 * Soft path: /Engine/Transient.<ObjectName>
 * Deterministic across clients; recreated on every LoadMap before inventory soft-resolve.
 * Avoid inventing UPackages via StaticConstructObject — that hard-crashed SN2/UE5.6.
 *
 * Never StaticFindObject("/Engine/Transient"): UE4SS throws GetPackageNameFromLongName
 * ("Name wasn't long") for paths with '/' but no '.'.
 */
static UObject* g_CachedTransient = nullptr;

static bool IsTransientPackage(UObject* obj)
{
    if (!obj)
        return false;
    try {
        if (obj->GetName() == STR("Transient"))
            return true;
        const auto path = obj->GetPathName();
        return path == STR("/Engine/Transient") || path.ends_with(STR(".Transient"));
    } catch (...) {
        return false;
    }
}

static UObject* TransientFromSeed(UObject* seed)
{
    if (!seed)
        return nullptr;
    try {
        const auto name = seed->GetName();
        // CDO lives under /Script/Engine, not the Transient package.
        if (name.starts_with(STR("Default__")))
            return nullptr;
        for (UObject* o = seed; o; o = o->GetOuterPrivate()) {
            if (IsTransientPackage(o))
                return o;
        }
        if (auto* pkg = seed->GetOutermost(); IsTransientPackage(pkg))
            return pkg;
    } catch (...) {
    }
    return nullptr;
}

static UObject* FindTransientPackage() {
    if (g_CachedTransient)
        return g_CachedTransient;

    auto cache = [](UObject* pkg) -> UObject* {
        g_CachedTransient = pkg;
        Log::Normal(
            "SDF Transient package soft={}",
            UtfN::WStringToString(pkg->GetPathName()));
        return pkg;
    };

    // Live GameEngine is /Engine/Transient.GameEngine — FindAllOf also returns the
    // /Script CDO whose outer is not Transient (that miss made every SDF asset
    // inject into cooked ExtraBlueprints / HAUL packages and AV).
    static constexpr const wchar_t* kSeedTypes[] = {
        L"GameEngine",
        L"GameInstance",
        L"World",
        L"UWEAssetRegistrySubsystem",
        L"Package",
    };
    for (const wchar_t* type : kSeedTypes) {
        std::vector<UObject*> seeds{};
        try {
            UObjectGlobals::FindAllOf(type, seeds);
        } catch (...) {
            continue;
        }
        for (auto* seed : seeds) {
            if (auto* pkg = TransientFromSeed(seed))
                return cache(pkg);
            if (IsTransientPackage(seed))
                return cache(seed);
        }
    }

    static constexpr const wchar_t* kDotted[] = {
        STR("/Engine/Transient.GameEngine"),
        STR("/Engine/Transient.Transient"),
    };
    for (const wchar_t* path : kDotted) {
        try {
            if (auto* obj = UObjectGlobals::StaticFindObject(nullptr, nullptr, path)) {
                if (auto* pkg = TransientFromSeed(obj))
                    return cache(pkg);
                if (IsTransientPackage(obj))
                    return cache(obj);
            }
        } catch (...) {
        }
    }

    try {
        if (auto* pkg = UObjectGlobals::StaticFindObject(nullptr, nullptr, STR("Transient"))) {
            if (IsTransientPackage(pkg))
                return cache(pkg);
        }
    } catch (...) {
    }

    return nullptr;
}

/** Stable Transient outer for custom icons and SDF assets. */
static UObject* FindStableIconOuter()
{
    return FindTransientPackage();
}

void RegistryHelper::ResetStableOuterCache() {
    g_CachedTransient = nullptr;
}

static void PrepareIconTextureForUI(UTexture2D* texture)
{
    if (!texture)
        return;

    try {
        if (auto* prop = texture->GetPropertyByName(L"NeverStream")) {
            if (auto* boolProp = CastField<FBoolProperty>(prop))
                boolProp->SetPropertyValueInContainer(texture, true);
        }
    } catch (...) {
    }
    try {
        if (auto* prop = texture->GetPropertyByName(L"SRGB")) {
            if (auto* boolProp = CastField<FBoolProperty>(prop))
                boolProp->SetPropertyValueInContainer(texture, true);
        }
    } catch (...) {
    }

    try {
        if (auto* fn = texture->GetFunctionByNameInChain(L"UpdateResource"))
            texture->ProcessEvent(fn, nullptr);
    } catch (...) {
    }
}

static void RootIconTexture(UTexture2D* texture)
{
    if (!texture)
        return;
    texture->ClearFlags(RF_Transient);
    texture->SetFlags(static_cast<EObjectFlags>(RF_Public | RF_Standalone));
    // RF_MarkAsRootSet is construction-only; set the internal RootSet flag on an existing object.
    texture->SetRootSet();
    PrepareIconTextureForUI(texture);
    if (std::find(g_RootedIconTextures.begin(), g_RootedIconTextures.end(), texture) ==
        g_RootedIconTextures.end())
        g_RootedIconTextures.push_back(texture);
}

static std::string SoftPathStringFor(UObject* obj)
{
    if (!obj)
        return {};
    return UtfN::WStringToString(obj->GetPathName());
}

UObject* RegistryHelper::FindStableContentOuter() {
    // Content assets intentionally use Transient — this is only for icons.
    return FindStableIconOuter();
}

std::wstring RegistryHelper::StablePackagePath(const std::string& /*packageKind*/, const std::string& /*objectName*/) {
    // MP: identical soft package on every peer.
    return L"/Engine/Transient";
}

std::wstring RegistryHelper::StableObjectPath(const std::string& /*packageKind*/, const std::string& objectName) {
    return L"/Engine/Transient." + UtfN::StringToWString(objectName);
}

UObject* RegistryHelper::MakePersistentAsset(UObject* asset) {
    if (!asset)
        return nullptr;

    // Keep Transient outer so soft path is /Engine/Transient.<Name> on host and clients.
    // Renaming into random /Game packages made inventory soft refs diverge across peers.
    asset->SetFlags(static_cast<EObjectFlags>(
        RF_MarkAsRootSet | RF_Public | RF_Standalone | RF_Transactional));
    Log::Verbose("Persistent SDF asset (Transient MP path) soft={}", SoftPathStringFor(asset));
    return asset;
}

bool RegistryHelper::LivesOnEngineTransient(UObject* obj)
{
    for (UObject* o = obj; o; o = o->GetOuterPrivate()) {
        if (o->GetName() == STR("Transient"))
            return true;
    }
    return false;
}

bool RegistryHelper::IsCookedPrimaryAsset(UObject* obj)
{
    if (!obj)
        return false;
    UObject* pkg = obj->GetOutermost();
    if (!pkg)
        return false;
    const auto path = obj->GetPathName();
    if (!path.starts_with(STR("/Game/")))
        return false;
    return obj->GetName() == pkg->GetName();
}

UObject* RegistryHelper::EnsureTransientOuter(UObject* asset, const std::string& objectName)
{
    (void)objectName;
    // Rename() of cooked/nested DA_* onto Transient AVs in Shipping (UStruct::Link).
    return asset;
}

UObject* RegistryHelper::FindOrCreatePackage(const std::wstring& /*packagePath*/) {
    return FindTransientPackage();
}

uintptr_t RegistryHelper::StaticConstructTemplateInternal(
    UObject* base,
    const std::string& objectName,
    const std::string& packageKind,
    const std::optional<UObject*>& overrideOuter) {
    if (!base)
        return 0;

    // Full soft path has a '.' — safe for UE4SS StaticFindObject.
    if (!overrideOuter.has_value() || !overrideOuter.value()) {
        if (auto* byPath = UObjectGlobals::StaticFindObject(
                nullptr, nullptr, StableObjectPath(packageKind, objectName).c_str())) {
            return reinterpret_cast<uintptr_t>(byPath);
        }
    }

    UObject* outer = nullptr;
    if (overrideOuter.has_value() && overrideOuter.value()) {
        outer = *overrideOuter;
    } else {
        outer = FindTransientPackage();
    }
    if (!outer) {
        Log::Error("No Transient package — refusing to parent {} under template outer", objectName);
        return 0;
    }

    if (auto* existing = UObjectGlobals::StaticFindObject(
            base->GetClassPrivate(), outer, UtfN::StringToWString(objectName).c_str())) {
        return reinterpret_cast<uintptr_t>(existing);
    }

    FStaticConstructObjectParameters params(base->GetClassPrivate(), outer);
    params.Name = FName(UtfN::StringToWString(objectName).c_str());
    // Beside a cooked template: copy CDO-adjacent fields from the live recipe.
    // Transient clones stay Template-null (explicit field copies in factories).
    params.Template = (overrideOuter.has_value() && overrideOuter.value()) ? base : nullptr;
    params.SetFlags = static_cast<EObjectFlags>(
        RF_MarkAsRootSet |
        RF_Public |
        RF_Standalone |
        RF_Transactional |
        RF_WasLoaded |
        RF_LoadCompleted);

    UObject* constructed = nullptr;
    try {
        constructed = UObjectGlobals::StaticConstructObject(params);
    } catch (...) {
        constructed = nullptr;
    }
    if (!constructed) {
        Log::Error("StaticConstructObject failed for {} ({})", objectName, packageKind);
        return 0;
    }

    auto* persistent = MakePersistentAsset(constructed);
    if (persistent && !(overrideOuter.has_value() && overrideOuter.value()) &&
        !LivesOnEngineTransient(persistent))
        persistent = EnsureTransientOuter(persistent, objectName);
    Log::Verbose(
        "Created persistent SDF asset {} soft={}",
        objectName,
        SoftPathStringFor(persistent));
    (void)packageKind;
    return reinterpret_cast<uintptr_t>(persistent);
}

UObject* RegistryHelper::FindEngineTransientPackage()
{
    return FindTransientPackage();
}

uintptr_t RegistryHelper::StaticConstructOnTemplateOuterImpl(UObject* base, const std::string& objectName)
{
    if (!base)
        return 0;
    // Never add exports to cooked DA_* packages (ExtraBlueprints AV).
    UObject* outer = FindTransientPackage();
    if (!outer) {
        Log::Error("No Transient package — skipping category construct {}", objectName);
        return 0;
    }

    const auto wideName = UtfN::StringToWString(objectName);
    if (auto* existing = UObjectGlobals::StaticFindObject(
            base->GetClassPrivate(), outer, wideName.c_str()))
        return reinterpret_cast<uintptr_t>(existing);

    FStaticConstructObjectParameters params(base->GetClassPrivate(), outer);
    params.Name = FName(wideName.c_str());
    params.SetFlags = static_cast<EObjectFlags>(
        RF_MarkAsRootSet |
        RF_Public |
        RF_Standalone |
        RF_Transactional |
        RF_WasLoaded |
        RF_LoadCompleted);

    UObject* constructed = nullptr;
    try {
        constructed = UObjectGlobals::StaticConstructObject(params);
    } catch (...) {
        constructed = nullptr;
    }
    if (!constructed) {
        Log::Error("StaticConstructObject (Limo category path) failed for {}", objectName);
        return 0;
    }
    constructed->SetFlags(static_cast<EObjectFlags>(
        RF_MarkAsRootSet | RF_Public | RF_Standalone | RF_Transactional));
    Log::Normal(
        "Created SDF category {} soft={}",
        objectName,
        SoftPathStringFor(constructed));
    return reinterpret_cast<uintptr_t>(constructed);
}

void RegistryHelper::AddToRegistry(UUWEPrimaryDataAssetBase* asset, const std::string& type) {
    // Soft-fail: under Proton the asset-registry map may be mid-mutation during LoadMap.
    // Never let a bad TMap walk kill the process mid-SDF apply.
    try {
        InitCache();

        if (assetRegistrySubsystem == nullptr || asset == nullptr)
            return;

        auto* mapProp = assetRegistrySubsystem->GetPropertyByName(L"CachedDataAssets");
        if (!mapProp)
            return;

        auto* map = mapProp->ContainerPtrToValuePtr<TMap<UClass*, FUWEPrimaryDataAssetBaseArray>>(
            assetRegistrySubsystem);
        if (!map)
            return;

        for (auto& pair : *map) {
            if (!pair.Key)
                continue;
            if (UtfN::WStringToString(pair.Key->GetName()) != type)
                continue;

            for (int32 i = 0; i < pair.Value.Assets.Num(); ++i) {
                if (pair.Value.Assets[i] == asset)
                    return;
            }

            pair.Value.Assets.Add(asset);
            return;
        }
        // Expected when the type bucket is not created yet — hooks still expose recipes.
        Log::Verbose("Asset registry bucket missing for {} (hooks still active)", type);
    } catch (const std::exception& e) {
        Log::Warning("AddToRegistry({}) failed: {}", type, e.what());
    } catch (...) {
        Log::Warning("AddToRegistry({}) failed with unknown exception", type);
    }
}

void RegistryHelper::RegisterCustomIcon(UTexture2D* texture, const std::string& name) {
    if (!texture)
        return;

    std::lock_guard<std::mutex> lock(g_CustomIconsMutex);
    g_KnownCustomIcons.insert(texture);

    try {
        const auto texName = texture->GetName();
        if (!texName.empty())
            g_CustomIconsByName[texName] = texture;

        const auto fullPath = texture->GetPathName();
        if (!fullPath.empty())
            g_CustomIconsByName[fullPath] = texture;
    } catch (...) {
    }

    if (!name.empty()) {
        const auto wideName = UtfN::StringToWString(name);
        g_CustomIconsByName[wideName] = texture;

        std::string withT = name;
        if (!withT.starts_with("T_")) {
            withT = "T_" + withT;
            g_CustomIconsByName[UtfN::StringToWString(withT)] = texture;
        } else {
            g_CustomIconsByName[UtfN::StringToWString(withT.substr(2))] = texture;
        }
    }
}

bool RegistryHelper::IsCustomIcon(UObject* object) {
    if (!object)
        return false;

    std::lock_guard<std::mutex> lock(g_CustomIconsMutex);
    auto* tex = reinterpret_cast<UTexture2D*>(object);
    if (g_KnownCustomIcons.find(tex) != g_KnownCustomIcons.end())
        return true;

    try {
        if (object->GetName().starts_with(STR("T_")) && LivesOnEngineTransient(object))
            return true;
    } catch (...) {
    }
    return false;
}

UTexture2D* RegistryHelper::FindCustomIcon(const std::wstring& nameOrPath) {
    if (nameOrPath.empty())
        return nullptr;

    std::lock_guard<std::mutex> lock(g_CustomIconsMutex);

    auto it = g_CustomIconsByName.find(nameOrPath);
    if (it != g_CustomIconsByName.end() && it->second)
        return it->second;

    std::wstring assetName = nameOrPath;
    const auto dot = assetName.find_last_of(L'.');
    if (dot != std::wstring::npos && dot + 1 < assetName.size()) {
        assetName = assetName.substr(dot + 1);
    } else {
        const auto slash = assetName.find_last_of(L'/');
        if (slash != std::wstring::npos && slash + 1 < assetName.size())
            assetName = assetName.substr(slash + 1);
    }

    it = g_CustomIconsByName.find(assetName);
    if (it != g_CustomIconsByName.end() && it->second)
        return it->second;

    if (assetName.starts_with(L"T_")) {
        it = g_CustomIconsByName.find(assetName.substr(2));
        if (it != g_CustomIconsByName.end() && it->second)
            return it->second;
    } else {
        it = g_CustomIconsByName.find(L"T_" + assetName);
        if (it != g_CustomIconsByName.end() && it->second)
            return it->second;
    }

    return nullptr;
}

UTexture2D* RegistryHelper::FindCustomIcon(const void* softValuePtr, FProperty* softProp) {
    if (!softValuePtr)
        return nullptr;

    // Runs for every icon the UI sets: do nothing unless a PNG icon was imported.
    {
        std::lock_guard<std::mutex> lock(g_CustomIconsMutex);
        if (g_KnownCustomIcons.empty())
            return nullptr;
    }

    // 1. Try to resolve if already resident in memory
    try {
        if (auto* resolved = SoftObjectHelpers::LoadSynchronous(softValuePtr)) {
            if (IsCustomIcon(resolved))
                return reinterpret_cast<UTexture2D*>(resolved);
        }
    } catch (...) {
    }

    // 2. Export soft-object path string and look up in registry
    if (softProp) {
        try {
            const FString pathStr = SoftObjectHelpers::ToPathString(softProp, softValuePtr);
            const auto* chars = pathStr.GetCharArray().GetData();
            if (chars && chars[0]) {
                if (auto* tex = FindCustomIcon(chars))
                    return tex;
            }
        } catch (...) {
        }
    }

    // 3. Fallback: inspect raw FTopLevelAssetPath (Package FName, Asset FName) in UE5 layout
    try {
        const auto* rawFNames = reinterpret_cast<const FName*>(softValuePtr);
        const FName assetFName = rawFNames[1];
        const auto assetNameStr = assetFName.ToString();
        if (!assetNameStr.empty() && assetNameStr != STR("None")) {
            if (auto* tex = FindCustomIcon(assetNameStr.c_str()))
                return tex;
        }
    } catch (...) {
    }

    return nullptr;
}

UTexture2D* RegistryHelper::MakePersistentIconTexture(UTexture2D* texture, const std::string& preferredName) {
    if (!texture || preferredName.empty())
        return texture;

    std::string sanitized;
    sanitized.reserve(preferredName.size() + 8);
    for (const char c : preferredName) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')
            sanitized.push_back(c);
        else
            sanitized.push_back('_');
    }
    if (sanitized.empty())
        sanitized = "SDFIcon";
    if (!sanitized.starts_with("T_"))
        sanitized = "T_" + sanitized;

    // Stable soft path on /Engine/Transient: identical across peers and safe from package pollution.
    UObject* outer = FindTransientPackage();
    if (!outer)
        outer = texture->GetOuterPrivate();

    const auto wideName = UtfN::StringToWString(sanitized);

    // Re-apply path: keep the previous rooted texture instead of importing a new transient leak.
    if (outer) {
        if (auto* existing = UObjectGlobals::StaticFindObject(
                texture->GetClassPrivate(), outer, wideName.c_str())) {
            auto* existingTex = reinterpret_cast<UTexture2D*>(existing);
            if (existingTex != texture) {
                RootIconTexture(existingTex);
                RegisterCustomIcon(existingTex, sanitized);
                Log::Normal(
                    "Reusing rooted icon texture soft={}", SoftPathStringFor(existingTex));
                return existingTex;
            }
        }
    }

    // Already named correctly under the target outer.
    if (texture->GetName() == wideName && texture->GetOutermost() == outer) {
        RootIconTexture(texture);
        RegisterCustomIcon(texture, sanitized);
        return texture;
    }

    const bool renamed = texture->Rename(
        wideName.c_str(),
        outer,
        REN_DoNotDirty | REN_DontCreateRedirectors);
    if (!renamed) {
        Log::Warning(
            "Rename failed for icon texture {}; rooting as {}",
            sanitized,
            SoftPathStringFor(texture));
    }

    RootIconTexture(texture);
    RegisterCustomIcon(texture, sanitized);
    Log::Normal("Rooted icon texture soft={}", SoftPathStringFor(texture));
    return texture;
}

UTexture2D* RegistryHelper::TryLoadCookedModIcon(const std::string& modName, const std::string& textureStem)
{
    if (modName.empty() || textureStem.empty())
        return nullptr;

    std::string stem = textureStem;
    // Strip extension if a filename was passed.
    if (const auto dot = stem.find_last_of('.'); dot != std::string::npos && dot > 0)
        stem = stem.substr(0, dot);

    auto tryStem = [&](std::string candidate) -> UTexture2D* {
        if (!candidate.starts_with("T_"))
            candidate = "T_" + candidate;

        const auto withDot = UtfN::StringToWString(
            std::format("/Game/Mods/{}/Icons/{}.{}", modName, candidate, candidate));
        if (auto* obj = SoftObjectHelpers::LoadBySoftPath(withDot))
            return reinterpret_cast<UTexture2D*>(obj);

        const auto packageOnly = UtfN::StringToWString(
            std::format("/Game/Mods/{}/Icons/{}", modName, candidate));
        if (auto* obj = SoftObjectHelpers::LoadBySoftPath(packageOnly))
            return reinterpret_cast<UTexture2D*>(obj);

        // Some packs also mount under RealisticCraft without _Plus.
        if (modName.ends_with("_Plus")) {
            const auto baseMod = modName.substr(0, modName.size() - 5);
            const auto altDot = UtfN::StringToWString(
                std::format("/Game/Mods/{}/Icons/{}.{}", baseMod, candidate, candidate));
            if (auto* obj = SoftObjectHelpers::LoadBySoftPath(altDot))
                return reinterpret_cast<UTexture2D*>(obj);
        } else {
            // PNG lives in RealisticCraft but cooked ExtraItems is under RealisticCraft_Plus.
            const auto plusDot = UtfN::StringToWString(
                std::format("/Game/Mods/{}_Plus/Icons/{}.{}", modName, candidate, candidate));
            if (auto* obj = SoftObjectHelpers::LoadBySoftPath(plusDot))
                return reinterpret_cast<UTexture2D*>(obj);
        }
        return nullptr;
    };

    if (auto* tex = tryStem(stem))
        return tex;
    // IsoWater.png → cooked T_IsoWater_Icon
    if (!stem.ends_with("_Icon") && !stem.ends_with("Icon")) {
        if (auto* tex = tryStem(stem + "_Icon"))
            return tex;
    }
    return nullptr;
}

//
// Created by Limo on 20/05/2026.
//

#include "Hooks.hpp"

#include <memory>
#include <vector>

#include "Log.hpp"
#include "registering/BuilderActionFactory.hpp"
#include "registering/DatabankEntryFactory.hpp"
#include "registering/ItemTypeFactory.hpp"
#include "registering/RecipeFactory.hpp"
#include "registering/ScanDataFactory.hpp"
#include "sdk/ScriptArrayHelpers.hpp"
#include "UObjectGlobals.hpp"
#include "UFunctionStructs.hpp"
#include "CoreUObject/UObject/UnrealType.hpp"
#include "util/RegistryHelper.hpp"
#include "Windows.h"

using namespace RC;
using namespace Unreal;

namespace {

/** Append registered assets; never trust list pointers blindly (GC / failed construct). */
template <typename T>
TArray<T*> SafeAppendRegistry(TArray<T*> (*original)(), const std::vector<T*>& list, const char* label) {
    TArray<T*> empty{};
    if (!original) {
        Log::Warning("SDF {} hook invoked with null original — returning empty", label);
        return empty;
    }

    try {
        auto originalEntries = original();
        auto* entries = reinterpret_cast<Unreal::TArray<T*>*>(&originalEntries);
        if (!entries)
            return originalEntries;

        int32 added = 0;
        for (T* entry : list) {
            if (!entry)
                continue;
            try {
                // Drop obviously dead UObjects (GC'd between applies).
                if (!entry->GetClassPrivate())
                    continue;
            } catch (...) {
                continue;
            }
            entries->Add(entry);
            ++added;
        }
        (void)added;
        return originalEntries;
    } catch (const std::exception& e) {
        Log::Warning("SDF {} hook failed: {}", label, e.what());
        return empty;
    } catch (...) {
        Log::Warning("SDF {} hook failed with unknown exception", label);
        return empty;
    }
}

/** Bound call-scanner — never walk unbounded memory looking for 0xE8. */
uintptr_t ScanCallBounded(uintptr_t address, int ordinal, size_t maxBytes = 0x4000) {
    if (!address || ordinal <= 0)
        return 0;

    const uintptr_t end = address + maxBytes;
    while (address + 5 <= end) {
        if (*reinterpret_cast<uint8_t*>(address) == 0xE8) {
            --ordinal;
            if (ordinal == 0) {
                const int32_t rel = *reinterpret_cast<int32_t*>(address + 1);
                return address + static_cast<uintptr_t>(rel) + 5;
            }
            address += 5;
            continue;
        }
        ++address;
    }
    return 0;
}

uintptr_t ScanCallMultiPassBounded(uintptr_t address, const std::vector<int>& ordinals) {
    for (const int ordinal : ordinals) {
        address = ScanCallBounded(address, ordinal);
        if (!address)
            return 0;
    }
    return address;
}

bool InstallRegistryHook(
    const wchar_t* functionName,
    const std::vector<int>& ordinals,
    uint64_t detour,
    uint64_t* originalOut,
    std::unique_ptr<PLH::Detour>& hookOut,
    const char* label,
    uintptr_t moduleBase) {
    try {
        auto* func = USN2AssetRegistry::StaticFunction(functionName);
        if (!func) {
            Log::Verbose("SDF {} getter missing — skip hook", label);
            return false;
        }
        const auto funcPtr = reinterpret_cast<uintptr_t>(func->GetFuncPtr());
        if (!funcPtr) {
            Log::Warning("SDF {} GetFuncPtr null — skip hook", label);
            return false;
        }
        const auto internalPtr = ScanCallMultiPassBounded(funcPtr, ordinals);
        if (!internalPtr) {
            Log::Warning("SDF {} call-scan failed — skip hook", label);
            return false;
        }
        Log::Verbose(
            "Found {} registry getter at {:p} ({:p})",
            label,
            reinterpret_cast<void*>(internalPtr),
            reinterpret_cast<void*>(internalPtr - moduleBase));

        auto hook = std::make_unique<PLH::x64Detour>(internalPtr, detour, originalOut);
        if (!hook->hook()) {
            Log::Error("Failed to hook {} registry getter", label);
            return false;
        }
        hookOut = std::move(hook);
        Log::Verbose("Successfully hooked {} registry getter", label);
        return true;
    } catch (const std::exception& e) {
        Log::Warning("SDF {} hook install failed: {}", label, e.what());
        hookOut.reset();
        return false;
    } catch (...) {
        Log::Warning("SDF {} hook install failed with unknown exception", label);
        hookOut.reset();
        return false;
    }
}

void SafeUnhook(std::unique_ptr<PLH::Detour>& hook, const char* label) {
    if (!hook)
        return;
    try {
        if (hook->unHook())
            Log::Verbose("Successfully unhooked {} registry getter", label);
        else
            Log::Error("Failed to unhook {} registry getter", label);
    } catch (...) {
        Log::Warning("Exception while unhooking {}", label);
    }
    hook.reset();
}

} // namespace

Hooks::getRecipesT Hooks::originalGetRecipes = nullptr;
std::unique_ptr<PLH::Detour> Hooks::getRecipesHook = nullptr;
TArray<UUWECraftingRecipe*> Hooks::GetRecipesHook() {
    return SafeAppendRegistry(originalGetRecipes, RecipeFactory::registeredRecipes, "Recipes");
}

Hooks::getBuilderActionsT Hooks::originalGetBuilderActions = nullptr;
std::unique_ptr<PLH::Detour> Hooks::getBuilderActionsHook = nullptr;
TArray<USN2BuilderActionData*> Hooks::GetBuilderActionsHook() {
    return SafeAppendRegistry(originalGetBuilderActions, BuilderActionFactory::registeredActions, "BuilderActions");
}

Hooks::getDatabankEntriesT Hooks::originalGetDatabankEntries = nullptr;
std::unique_ptr<PLH::Detour> Hooks::getDatabankEntriesHook = nullptr;
TArray<UUWEDatabankEntry*> Hooks::GetDatabankEntriesHook() {
    return SafeAppendRegistry(originalGetDatabankEntries, DatabankEntryFactory::registeredDatabankEntries, "DatabankEntries");
}

Hooks::getScanDataT Hooks::originalGetScanData = nullptr;
std::unique_ptr<PLH::Detour> Hooks::getScanDataHook = nullptr;
TArray<UUWEScanData*> Hooks::GetScanDataHook() {
    return SafeAppendRegistry(originalGetScanData, ScanDataFactory::registeredScanData, "ScanData");
}

uintptr_t Hooks::ScanCall(uintptr_t address, int ordinal) {
    return ScanCallBounded(address, ordinal);
}

uintptr_t Hooks::ScanCallMultiPass(uintptr_t address, const std::vector<int>& ordinals) {
    return ScanCallMultiPassBounded(address, ordinals);
}

void Hooks::RegisterHooks() {
    Log::Verbose("Scanning internal functions");
    const auto moduleBase = reinterpret_cast<uintptr_t>(GetModuleHandle(nullptr));

    InstallRegistryHook(
        STR("GetAllCraftingRecipes"), {1},
        reinterpret_cast<uint64_t>(&GetRecipesHook),
        reinterpret_cast<uint64_t*>(&originalGetRecipes),
        getRecipesHook, "Recipes", moduleBase);

    InstallRegistryHook(
        STR("GetAllBuilderActions"), {1},
        reinterpret_cast<uint64_t>(&GetBuilderActionsHook),
        reinterpret_cast<uint64_t*>(&originalGetBuilderActions),
        getBuilderActionsHook, "BuilderActions", moduleBase);

    InstallRegistryHook(
        STR("GetAllDatabankEntries"), {1},
        reinterpret_cast<uint64_t>(&GetDatabankEntriesHook),
        reinterpret_cast<uint64_t*>(&originalGetDatabankEntries),
        getDatabankEntriesHook, "DatabankEntries", moduleBase);

    InstallRegistryHook(
        STR("GetAllScanData"), {1},
        reinterpret_cast<uint64_t>(&GetScanDataHook),
        reinterpret_cast<uint64_t*>(&originalGetScanData),
        getScanDataHook, "ScanData", moduleBase);

    RegisterDataAssetHook();
}

void Hooks::UnregisterHooks() {
    SafeUnhook(getRecipesHook, "Recipes");
    SafeUnhook(getBuilderActionsHook, "BuilderActions");
    SafeUnhook(getDatabankEntriesHook, "DatabankEntries");
    SafeUnhook(getScanDataHook, "ScanData");
    UnregisterDataAssetHook();
    UnregisterIconHooks();
}

namespace {

UFunction* g_DataAssetFunction = nullptr;
std::pair<int, int> g_DataAssetHookIds{};

/** Reflected FName fields of FAssetData that identify an asset. */
struct AssetDataFields {
    FProperty* PackageName = nullptr;
    FProperty* PackagePath = nullptr;
    FProperty* AssetName = nullptr;
    FProperty* ClassPath = nullptr;
    FProperty* ClassPackageName = nullptr;
    FProperty* ClassAssetName = nullptr;

    explicit AssetDataFields(FProperty* element) {
        auto* assetData = CastField<FStructProperty>(element);
        if (!assetData || !assetData->GetStruct().Get())
            return;
        auto* assetStruct = assetData->GetStruct().Get();
        PackageName = assetStruct->GetPropertyByName(L"PackageName");
        PackagePath = assetStruct->GetPropertyByName(L"PackagePath");
        AssetName = assetStruct->GetPropertyByName(L"AssetName");
        ClassPath = assetStruct->GetPropertyByName(L"AssetClassPath");
        auto* classPath = CastField<FStructProperty>(ClassPath);
        if (!classPath || !classPath->GetStruct().Get())
            return;
        ClassPackageName = classPath->GetStruct().Get()->GetPropertyByName(L"PackageName");
        ClassAssetName = classPath->GetStruct().Get()->GetPropertyByName(L"AssetName");
    }

    [[nodiscard]] bool IsComplete() const {
        return PackageName && PackagePath && AssetName && ClassPackageName && ClassAssetName;
    }
};

FName& NameField(FProperty* field, void* container) {
    return *field->ContainerPtrToValuePtr<FName>(container);
}

} // namespace

/**
 * Mods list items through this function, which only returns assets in the asset registry. Items
 * SDF constructs live in /Engine/Transient and never get there, so append an entry for each.
 * AssetRegistryHelpers:CreateAssetData cannot make one: it rejects objects in that package.
 */
void Hooks::AppendItemTypeAssets(UFunction* function, UnrealScriptFunctionCallableContext& context) {
    auto* arrayProp = CastField<FArrayProperty>(function->GetReturnProperty());
    auto* classProp = function->FindProperty(FName(STR("AssetClass"), FNAME_Find));
    if (!arrayProp || !classProp || !context.RESULT_DECL || !context.TheStack.Locals())
        return;

    auto* wantedClass = *classProp->ContainerPtrToValuePtr<UClass*>(context.TheStack.Locals());
    auto* element = arrayProp->GetInner();
    const AssetDataFields fields(element);
    if (!wantedClass || !fields.IsComplete())
        return;

    static const FName transientPath(STR("/Engine"), FNAME_Add);
    void* result = context.RESULT_DECL;
    const int32 originalCount = ScriptArrayHelpers::Num(result);
    int32 added = 0;
    for (auto* item : ItemTypeFactory::registeredItemTypes) {
        if (!item->IsA(wantedClass) || !RegistryHelper::LivesOnEngineTransient(item))
            continue;

        const FName packageName = item->GetOutermost()->GetNamePrivate();
        const FName assetName = item->GetNamePrivate();
        bool listed = false;
        for (int32 i = 0; i < originalCount && !listed; ++i) {
            auto* entry = ScriptArrayHelpers::GetRawPtr(result, element, i);
            listed = NameField(fields.AssetName, entry) == assetName &&
                     NameField(fields.PackageName, entry) == packageName;
        }
        if (listed)
            continue;

        const int32 index = ScriptArrayHelpers::AddConstructed(result, element);
        auto* entry = ScriptArrayHelpers::GetRawPtr(result, element, index);
        if (!entry)
            return;
        NameField(fields.PackageName, entry) = packageName;
        NameField(fields.PackagePath, entry) = transientPath;
        NameField(fields.AssetName, entry) = assetName;
        auto* itemClass = item->GetClassPrivate();
        void* classPath = fields.ClassPath->ContainerPtrToValuePtr<void>(entry);
        NameField(fields.ClassPackageName, classPath) = itemClass->GetOutermost()->GetNamePrivate();
        NameField(fields.ClassAssetName, classPath) = itemClass->GetNamePrivate();
        ++added;
    }
    if (added > 0)
        Log::Verbose("Added {} SDF item types to a data asset query ({} found by the game)", added, originalCount);
}

void Hooks::RegisterDataAssetHook() {
    if (g_DataAssetFunction)
        return;
    auto* function = UObjectGlobals::StaticFindObject<UFunction*>(
        nullptr, nullptr, STR("/Script/UWEAssetRegistry.UWEAssetRegistryStatics:GetAllDataAssetsOfClass"));
    if (!function) {
        Log::Warning("GetAllDataAssetsOfClass is missing; other mods will not list SDF items");
        return;
    }
    g_DataAssetHookIds = UObjectGlobals::RegisterHook(
        function,
        [](UnrealScriptFunctionCallableContext&, void*) {},
        [function](UnrealScriptFunctionCallableContext& context, void*) {
            AppendItemTypeAssets(function, context);
        },
        nullptr);
    g_DataAssetFunction = function;
    Log::Normal("Data asset query hook registered");
}

void Hooks::UnregisterDataAssetHook() {
    if (!g_DataAssetFunction)
        return;
    UObjectGlobals::UnregisterHook(g_DataAssetFunction, g_DataAssetHookIds);
    g_DataAssetFunction = nullptr;
}

namespace {

/** Texture slot of M_FabricatorRecipe_Icon; its default value is the scanner icon. */
constexpr auto kIconMaterialParam = STR("Icon");

struct NativeHookEntry {
    UFunction* Function;
    std::pair<int, int> HookIds;
};

std::vector<NativeHookEntry> g_LazyImageHooks;
Hook::GlobalCallbackId g_RefreshThumbnailCallback = Hook::ERROR_ID;
bool g_IconHooksRegistered = false;

void SetMaterialTexture(UObject* material, FName paramName, UTexture2D* texture) {
    static auto* setTexture = UObjectGlobals::StaticFindObject<UFunction*>(
        nullptr, nullptr, STR("/Script/Engine.MaterialInstanceDynamic:SetTextureParameterValue"));
    if (!material || !setTexture)
        return;
    struct { FName ParameterName; UTexture2D* Value; } params{ paramName, texture };
    material->ProcessEvent(setTexture, &params);
}

UObject* GetObjectPropertyValue(UObject* container, const wchar_t* name) {
    auto* prop = CastField<FObjectProperty>(container->GetPropertyByNameInChain(name));
    return prop ? *prop->ContainerPtrToValuePtr<UObject*>(container) : nullptr;
}

/** Draw the texture through the image's material when it has one, otherwise as a plain brush. */
void SetImageTexture(UObject* image, UTexture2D* texture) {
    static auto* getMaterial = UObjectGlobals::StaticFindObject<UFunction*>(
        nullptr, nullptr, STR("/Script/UMG.Image:GetDynamicMaterial"));
    static auto* setBrush = UObjectGlobals::StaticFindObject<UFunction*>(
        nullptr, nullptr, STR("/Script/UMG.Image:SetBrushFromTexture"));
    if (!getMaterial || !setBrush)
        return;

    struct { UObject* ReturnValue; } material{};
    image->ProcessEvent(getMaterial, &material);
    if (material.ReturnValue) {
        FName paramName(kIconMaterialParam, FNAME_Add);
        if (auto* prop = image->GetPropertyByNameInChain(L"MaterialTextureParamName")) {
            const FName lazyParam = *prop->ContainerPtrToValuePtr<FName>(image);
            if (lazyParam != FName())
                paramName = lazyParam;
        }
        SetMaterialTexture(material.ReturnValue, paramName, texture);
        return;
    }

    struct { UTexture2D* Texture; bool bMatchSize; } params{ texture, false };
    image->ProcessEvent(setBrush, &params);
}

/** SDF texture referenced by a soft-object parameter of the function being executed, or null. */
UTexture2D* FindCustomIconParam(FFrame& stack, UFunction* function, const wchar_t* paramName) {
    auto* prop = function->FindProperty(FName(paramName, FNAME_Find));
    if (!prop)
        return nullptr;
    // By-reference parameters live in the out-parameter list, not in Locals.
    for (auto* out = stack.OutParms(); out; out = out->NextOutParm) {
        if (out->Property == prop)
            return RegistryHelper::FindCustomIcon(out->PropAddr, prop);
    }
    if (!stack.Locals())
        return nullptr;
    return RegistryHelper::FindCustomIcon(prop->ContainerPtrToValuePtr<void>(stack.Locals()), prop);
}

/** Recipe widgets: "Refresh Thumbnail"(Image) loads by path, which never yields a runtime texture. */
void OnRefreshThumbnail(UObject* widget, FFrame& stack) {
    auto* texture = FindCustomIconParam(stack, stack.Node(), STR("Image"));
    if (!texture)
        return;

    for (const auto* name : { L"DMI_Icon", L"DMI_RecipeIcon" })
        SetMaterialTexture(
            GetObjectPropertyValue(widget, name), FName(kIconMaterialParam, FNAME_Add), texture);
    if (auto* image = GetObjectPropertyValue(widget, L"Thumbnail"))
        SetImageTexture(image, texture);
    Log::Verbose("Applied icon {} to {}",
        UtfN::WStringToString(texture->GetName()), UtfN::WStringToString(widget->GetName()));
}

void HookLazyImageSetter(const wchar_t* path, const wchar_t* paramName) {
    auto* function = UObjectGlobals::StaticFindObject<UFunction*>(nullptr, nullptr, path);
    if (!function) {
        Log::Warning("Icon hook target missing: {}", UtfN::WStringToString(std::wstring(path)));
        return;
    }
    const auto ids = UObjectGlobals::RegisterHook(
        function,
        [](UnrealScriptFunctionCallableContext&, void*) {},
        [function, paramName](UnrealScriptFunctionCallableContext& context, void*) {
            if (!context.Context)
                return;
            if (auto* texture = FindCustomIconParam(context.TheStack, function, paramName)) {
                SetImageTexture(context.Context, texture);
                Log::Verbose("Applied icon {} to {}",
                    UtfN::WStringToString(texture->GetName()),
                    UtfN::WStringToString(context.Context->GetName()));
            }
        },
        nullptr);
    g_LazyImageHooks.push_back({function, ids});
}

} // namespace

void Hooks::RegisterIconHooks() {
    if (g_IconHooksRegistered)
        return;
    g_IconHooksRegistered = true;

    // Matched by name so widgets that load after this call are covered too.
    g_RefreshThumbnailCallback = Hook::RegisterProcessLocalScriptFunctionPostCallback(
        [](Hook::TCallbackIterationData<void>&, UObject* context, FFrame& stack, void*) {
            static const FName refreshThumbnail(STR("Refresh Thumbnail"), FNAME_Add);
            if (!context || !stack.Node() || stack.Node()->GetNamePrivate() != refreshThumbnail)
                return;
            OnRefreshThumbnail(context, stack);
        },
        {false, false, STR("SDF"), STR("SDF_RefreshThumbnail")});

    HookLazyImageSetter(STR("/Script/CommonUI.CommonLazyImage:SetBrushFromLazyTexture"), STR("LazyTexture"));
    HookLazyImageSetter(STR("/Script/CommonUI.CommonLazyImage:SetBrushFromLazyDisplayAsset"), STR("LazyObject"));
    HookLazyImageSetter(STR("/Script/UWECommonUI.UWELazyImage:SetBrushFromLazyTextureMatchingSize"), STR("LazyTexture"));
    HookLazyImageSetter(STR("/Script/UWECommonUI.UWELazyImage:SetBrushFromLazyTextureKeepingSize"), STR("LazyTexture"));
    Log::Normal("Icon hooks registered ({} lazy image setters)", g_LazyImageHooks.size());
}

void Hooks::UnregisterIconHooks() {
    if (g_RefreshThumbnailCallback != Hook::ERROR_ID)
        Hook::UnregisterCallback(g_RefreshThumbnailCallback);
    for (const auto& entry : g_LazyImageHooks)
        UObjectGlobals::UnregisterHook(entry.Function, entry.HookIds);
    g_LazyImageHooks.clear();
}

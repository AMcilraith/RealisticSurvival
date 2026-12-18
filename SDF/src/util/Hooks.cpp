//
// Created by Limo on 20/05/2026.
//

#include "Hooks.hpp"

#include <memory>
#include <vector>

#include "Log.hpp"
#include "registering/BuilderActionFactory.hpp"
#include "registering/DatabankEntryFactory.hpp"
#include "registering/RecipeFactory.hpp"
#include "registering/ScanDataFactory.hpp"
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
}

void Hooks::UnregisterHooks() {
    SafeUnhook(getRecipesHook, "Recipes");
    SafeUnhook(getBuilderActionsHook, "BuilderActions");
    SafeUnhook(getDatabankEntriesHook, "DatabankEntries");
    SafeUnhook(getScanDataHook, "ScanData");
    UnregisterBlueprintUIHooks();
}

namespace {

struct BlueprintHookEntry {
    UFunction* Function;
    std::pair<int, int> HookIds;
};

static std::vector<BlueprintHookEntry> g_BlueprintUIHooks;

static void NoOpCallback(UnrealScriptFunctionCallableContext&, void*) {}

static void ApplyTextureToImageWidget(UObject* widget, UTexture2D* targetTex) {
    if (!widget || !targetTex)
        return;

    try {
        // 1. Check if widget has MaterialTextureParamName (e.g. UWELazyImage on inventory entry)
        auto* matParamProp = widget->GetClassPrivate()->FindProperty(FName(STR("MaterialTextureParamName"), FNAME_Find));
        FName paramName{};
        if (matParamProp) {
            if (auto* namePtr = matParamProp->ContainerPtrToValuePtr<FName>(widget))
                paramName = *namePtr;
        }

        const auto paramStr = paramName.ToString();
        if (!paramStr.empty() && paramStr != STR("None")) {
            static auto* getDynMatFunc = UObjectGlobals::StaticFindObject<UFunction*>(
                nullptr, nullptr, STR("/Script/UMG.Image:GetDynamicMaterial"));
            if (getDynMatFunc) {
                struct { UObject* ReturnValue; } getParams{};
                widget->ProcessEvent(getDynMatFunc, &getParams);
                if (getParams.ReturnValue) {
                    static auto* setTexParamFunc = UObjectGlobals::StaticFindObject<UFunction*>(
                        nullptr, nullptr, STR("/Script/Engine.MaterialInstanceDynamic:SetTextureParameterValue"));
                    if (setTexParamFunc) {
                        struct { FName ParameterName; UTexture2D* Value; } setParams{ paramName, targetTex };
                        getParams.ReturnValue->ProcessEvent(setTexParamFunc, &setParams);
                        Log::Verbose("Applied custom icon {} to material param {} on widget {}",
                            UtfN::WStringToString(targetTex->GetName()),
                            UtfN::WStringToString(paramStr),
                            UtfN::WStringToString(widget->GetName()));
                        return;
                    }
                }
            }
        }

        // 2. Fallback: Direct image brush (e.g. WBP_PDA_RecipeEntry.Thumbnail in Fabricator)
        static auto* setBrushFunc = UObjectGlobals::StaticFindObject<UFunction*>(
            nullptr, nullptr, STR("/Script/UMG.Image:SetBrushFromTexture"));
        if (setBrushFunc) {
            struct { UTexture2D* Texture; bool bMatchSize; uint8 Padding[7]; } params{ targetTex, false, {} };
            widget->ProcessEvent(setBrushFunc, &params);
            Log::Verbose("Applied custom icon {} via SetBrushFromTexture to widget {}",
                UtfN::WStringToString(targetTex->GetName()),
                UtfN::WStringToString(widget->GetName()));
        }
    } catch (...) {
    }
}

static void HandleRefreshThumbnail(UnrealScriptFunctionCallableContext& Context, void*) {
    if (!Context.Context)
        return;

    try {
        UTexture2D* tex = nullptr;

        // Try extracting soft path from Image parameter in Locals
        if (void* locals = Context.TheStack.Locals()) {
            if (auto* func = Context.TheStack.Node()) {
                if (auto* imgProp = func->FindProperty(FName(STR("Image"), FNAME_Find))) {
                    void* softValuePtr = imgProp->ContainerPtrToValuePtr<void>(locals);
                    tex = RegistryHelper::FindCustomIcon(softValuePtr, imgProp);
                }
            }
        }

        // Fallback: Check ViewModel on widget
        if (!tex && Context.Context->GetClassPrivate()) {
            if (auto* vmProp = Context.Context->GetClassPrivate()->FindProperty(FName(STR("ViewModel"), FNAME_Find))) {
                if (auto* vm = *vmProp->ContainerPtrToValuePtr<UObject*>(Context.Context)) {
                    if (vm->GetClassPrivate()) {
                        if (auto* recipeProp = vm->GetClassPrivate()->FindProperty(FName(STR("Recipe"), FNAME_Find))) {
                            if (auto* rec = *recipeProp->ContainerPtrToValuePtr<UObject*>(vm)) {
                                tex = RegistryHelper::FindCustomIcon(rec->GetName().c_str());
                            }
                        }
                    }
                }
            }
        }

        if (!tex)
            return;

        auto* thumbProp = Context.Context->GetClassPrivate()->FindProperty(FName(STR("Thumbnail"), FNAME_Find));
        if (!thumbProp)
            thumbProp = Context.Context->GetClassPrivate()->FindProperty(FName(STR("Image"), FNAME_Find));
        if (!thumbProp)
            return;

        auto* thumbWidget = *thumbProp->ContainerPtrToValuePtr<UObject*>(Context.Context);
        if (thumbWidget)
            ApplyTextureToImageWidget(thumbWidget, tex);
    } catch (...) {
    }
}

static void HandleInventorySetViewModel(UnrealScriptFunctionCallableContext& Context, void*) {
    if (!Context.Context)
        return;

    try {
        void* locals = Context.TheStack.Locals();
        if (!locals)
            return;
        auto* func = Context.TheStack.Node();
        if (!func)
            return;
        auto* vmProp = func->FindProperty(FName(STR("ViewModel"), FNAME_Find));
        if (!vmProp)
            return;

        auto* vm = *vmProp->ContainerPtrToValuePtr<UObject*>(locals);
        if (!vm || !vm->GetClassPrivate())
            return;

        UTexture2D* tex = nullptr;
        if (auto* vmThumbProp = vm->GetClassPrivate()->FindProperty(FName(STR("Thumbnail"), FNAME_Find))) {
            void* softVal = vmThumbProp->ContainerPtrToValuePtr<void>(vm);
            tex = RegistryHelper::FindCustomIcon(softVal, vmThumbProp);
        }

        if (!tex) {
            static auto* getItemTypeFunc = vm->GetFunctionByNameInChain(FName(STR("GetItemType"), FNAME_Find));
            if (getItemTypeFunc) {
                struct { UObject* ReturnValue; } ret{};
                vm->ProcessEvent(getItemTypeFunc, &ret);
                if (ret.ReturnValue) {
                    tex = RegistryHelper::FindCustomIcon(ret.ReturnValue->GetName().c_str());
                }
            }
        }

        if (!tex)
            return;

        auto* iconProp = Context.Context->GetClassPrivate()->FindProperty(FName(STR("Icon"), FNAME_Find));
        if (!iconProp)
            return;
        auto* iconWidget = *iconProp->ContainerPtrToValuePtr<UObject*>(Context.Context);
        if (iconWidget)
            ApplyTextureToImageWidget(iconWidget, tex);
    } catch (...) {
    }
}

static void RegisterBlueprintFuncHook(const wchar_t* path, UnrealScriptFunctionCallable callback) {
    if (auto* func = UObjectGlobals::StaticFindObject<UFunction*>(nullptr, nullptr, path)) {
        auto hookIds = UObjectGlobals::RegisterHook(func, NoOpCallback, callback, nullptr);
        g_BlueprintUIHooks.push_back({func, hookIds});
        Log::Verbose("Registered Blueprint hook for {}", UtfN::WStringToString(std::wstring(path)));
    }
}

} // namespace

void Hooks::RegisterBlueprintUIHooks() {
    // Disabled: Cooked .pak / .ucas / .utoc containers handle native UI streaming.
}

void Hooks::UnregisterBlueprintUIHooks() {
    for (const auto& entry : g_BlueprintUIHooks) {
        if (entry.Function)
            UObjectGlobals::UnregisterHook(entry.Function, entry.HookIds);
    }
    g_BlueprintUIHooks.clear();
}

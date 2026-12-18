//
// Soft-path remapper for SDF inventory ItemType soft refs after LoadMap / join.
// Crash-safe: never force-loads packages during LoadMap (Proton AV risk).
//

#include "util/SoftPathRemapper.hpp"

#include "sdk/SoftObjectHelpers.hpp"
#include "util/Finders.hpp"
#include "util/Log.hpp"
#include "util/RegistryHelper.hpp"
#include "UtfN.hpp"

#include "UObject.hpp"
#include "UObjectGlobals.hpp"

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

using namespace RC;
using namespace Unreal;

namespace {

std::atomic<int> g_follow_up_remaining{0};
std::atomic<bool> g_remap_busy{false};
std::chrono::steady_clock::time_point g_next_follow_up{};

constexpr size_t kMaxObjectsPerClass = 512;

// FindAllOf/FindFirstOf walk the whole GUObjectArray. After SDF apply that array is
// huge; doing it eight times on the frontend (no inventory) is a multi-second hitch
// every follow-up interval. Cache "this class does not exist" so later passes skip.
enum class ClassPresence { Unknown, Present, Absent };
std::unordered_map<std::wstring, ClassPresence> g_class_presence;

enum class FrontendState { Unknown, Yes, No };
FrontendState g_frontend{FrontendState::Unknown};

bool IsFrontend() {
    // A miss walks the whole GUObjectArray — cache "not frontend" after the first miss
    // so follow-up remaps in a real world do not pay that cost again.
    if (g_frontend == FrontendState::No)
        return false;
    bool yes = false;
    try {
        yes = UObjectGlobals::FindFirstOf(L"UWEFrontendPlayerController") != nullptr;
    } catch (...) {
        yes = false;
    }
    g_frontend = yes ? FrontendState::Yes : FrontendState::No;
    return yes;
}

void CancelFollowUps() {
    g_follow_up_remaining.store(0);
}

std::string PathOf(UObject* obj) {
    if (!obj)
        return {};
    try {
        return UtfN::WStringToString(obj->GetPathName());
    } catch (...) {
        return {};
    }
}

std::string ObjectNameFromSoftPath(const std::string& path) {
    if (path.empty())
        return {};
    const auto dot = path.find_last_of('.');
    if (dot != std::string::npos && dot + 1 < path.size())
        return path.substr(dot + 1);
    const auto slash = path.find_last_of('/');
    if (slash != std::string::npos && slash + 1 < path.size())
        return path.substr(slash + 1);
    return path;
}

bool LooksLikeSdfItemTypeName(const std::string& objectName) {
    return objectName.starts_with("DA_") && objectName.ends_with("_ItemType") && objectName.size() > 12;
}

std::string ItemIdFromObjectName(const std::string& objectName) {
    if (!LooksLikeSdfItemTypeName(objectName))
        return {};
    return objectName.substr(3, objectName.size() - 12);
}

UObject* ResolveLocalItemType(const std::string& objectName) {
    if (objectName.empty())
        return nullptr;

    try {
        if (const auto itemId = ItemIdFromObjectName(objectName); !itemId.empty()) {
            if (auto* byId = Finders::searchItem(itemId))
                return byId;
        }
        if (auto* stable = RegistryHelper::FindExisting<UUWEItemType>("ItemTypes", objectName))
            return stable;
        return UObjectGlobals::StaticFindObject(
            nullptr, nullptr, UtfN::StringToWString(objectName).c_str());
    } catch (...) {
        return nullptr;
    }
}

bool TryRemapSoftItemType(UObject* container, const wchar_t* propertyName) {
    if (!container || !propertyName)
        return false;

    try {
        auto* prop = container->GetPropertyByName(propertyName);
        if (!prop)
            return false;

        void* raw = prop->ContainerPtrToValuePtr<void>(container);
        if (!raw)
            return false;

        // Never LoadSynchronous here — force-loading ItemTypes mid-LoadMap crashes Proton.
        const FString softFs = SoftObjectHelpers::ToPathString(prop, raw);
        const auto* chars = softFs.GetCharArray().GetData();
        const std::string path = chars ? UtfN::WStringToString(StringType(chars)) : std::string{};
        const auto objectName = ObjectNameFromSoftPath(path);
        if (!LooksLikeSdfItemTypeName(objectName))
            return false;

        UObject* live = ResolveLocalItemType(objectName);
        if (!live)
            return false;

        const auto livePath = PathOf(live);
        if (!livePath.empty() && path == livePath)
            return false;

        if (!SoftObjectHelpers::AssignFromObject(prop, raw, live))
            return false;

        Log::Verbose(
            "MP remapped ItemType soft {} -> {} ({})",
            path.empty() ? "<empty>" : path,
            livePath,
            objectName);
        return true;
    } catch (...) {
        return false;
    }
}

void RemapOnObject(UObject* obj, int& remapped) {
    if (!obj)
        return;
    try {
        if (!obj->GetClassPrivate())
            return;
        if (TryRemapSoftItemType(obj, L"ItemType"))
            ++remapped;
    } catch (...) {
    }
}

void RemapInventoryLike(const wchar_t* className, int& remapped) {
    auto& presence = g_class_presence[className];
    if (presence == ClassPresence::Absent)
        return;
    if (presence == ClassPresence::Unknown) {
        try {
            if (!UObjectGlobals::FindFirstOf(className)) {
                presence = ClassPresence::Absent;
                return;
            }
            presence = ClassPresence::Present;
        } catch (...) {
            presence = ClassPresence::Absent;
            return;
        }
    }

    std::vector<UObject*> objs;
    try {
        UObjectGlobals::FindAllOf(className, objs);
    } catch (...) {
        return;
    }

    const size_t n = std::min(objs.size(), kMaxObjectsPerClass);
    for (size_t i = 0; i < n; ++i) {
        RemapOnObject(objs[i], remapped);
    }
}

} // namespace

void SoftPathRemapper::ResetSessionState() {
    g_frontend = FrontendState::Unknown;
    g_class_presence.clear();
    CancelFollowUps();
}

void SoftPathRemapper::RemapInventoryItemTypes() {
    if (IsFrontend()) {
        CancelFollowUps();
        Log::Verbose("SoftPathRemapper skipped (frontend — no inventory to remap)");
        return;
    }

    bool expected = false;
    if (!g_remap_busy.compare_exchange_strong(expected, true))
        return;

    const auto unlock = [](void*) { g_remap_busy.store(false); };
    std::unique_ptr<void, decltype(unlock)> guard(reinterpret_cast<void*>(1), unlock);

    int remapped = 0;
    try {
        RemapInventoryLike(L"UWEItemActor", remapped);
        RemapInventoryLike(L"SN2ItemActor", remapped);
        RemapInventoryLike(L"UWEWorldItem", remapped);
        RemapInventoryLike(L"UWEInventoryComponent", remapped);
        RemapInventoryLike(L"UWEInventory", remapped);
        RemapInventoryLike(L"InventoryComponent", remapped);
        RemapInventoryLike(L"UWEInventoryItem", remapped);
        RemapInventoryLike(L"UWEItemInstance", remapped);
    } catch (const std::exception& e) {
        Log::Warning("SoftPathRemapper failed: {}", e.what());
        return;
    } catch (...) {
        Log::Warning("SoftPathRemapper failed with unknown exception");
        return;
    }

    if (remapped > 0)
        Log::Normal("SoftPathRemapper rewrote {} ItemType soft ref(s) for MP parity", remapped);
    else
        Log::Verbose("SoftPathRemapper: ItemType soft refs already matched local SDF assets");
}

void SoftPathRemapper::ScheduleFollowUpRemaps(int passes) {
    if (IsFrontend()) {
        CancelFollowUps();
        return;
    }
    // Keep follow-ups modest — each pass does FindAllOf work.
    if (passes < 1)
        passes = 1;
    if (passes > 4)
        passes = 4;
    g_follow_up_remaining.store(passes);
    g_next_follow_up = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    Log::Verbose("SoftPathRemapper scheduled {} follow-up pass(es)", passes);
}

void SoftPathRemapper::TickFollowUpRemaps() {
    if (g_remap_busy.load())
        return;

    int remaining = g_follow_up_remaining.load();
    if (remaining <= 0)
        return;

    const auto now = std::chrono::steady_clock::now();
    if (now < g_next_follow_up)
        return;

    if (!g_follow_up_remaining.compare_exchange_strong(remaining, remaining - 1))
        return;

    g_next_follow_up = now + std::chrono::seconds(8);
    RemapInventoryItemTypes();
}


#include "parsing/FileTraversal.hpp"
#include "parsing/BuilderActionParser.hpp"
#include "parsing/CategoryParser.hpp"
#include "parsing/ItemTypeParser.hpp"
#include "parsing/RecipeParser.hpp"
#include "parsing/StoryGoalParser.hpp"
#include "parsing/DatabankEntryParser.hpp"
#include "parsing/ScanDataParser.hpp"

#include "util/Hooks.hpp"
#include "util/SoftPathRemapper.hpp"
#include "util/RegistryHelper.hpp"
#include "registering/BioModFactory.hpp"

#include "api/cpp/SDF.hpp"
#include "api/lua/SDF.hpp"
#include "Mod/CppUserModBase.hpp"
#include "FWorldContext.hpp"

#include "SDF/Version.hpp"
#include "util/Log.hpp"

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <string_view>

using namespace RC;
using namespace Unreal;

namespace {
std::mutex g_apply_mu;
std::atomic<bool> g_apply_in_progress{false};
std::atomic<bool> g_pending_apply{false};
std::atomic<long long> g_apply_after_ms{0};
std::atomic<int> g_apply_retries{0};
std::chrono::steady_clock::time_point g_last_full_apply{};
constexpr auto kSkipPostIfPreWithin = std::chrono::seconds(45);
constexpr auto kDeferAfterLoadMap = std::chrono::seconds(8);

long long SteadyNowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

void scheduleApply(const char* reason, std::chrono::seconds delay)
{
    g_pending_apply = true;
    const auto target = SteadyNowMs() +
        std::chrono::duration_cast<std::chrono::milliseconds>(delay).count();
    long long cur = g_apply_after_ms.load();
    while (target > cur) {
        if (g_apply_after_ms.compare_exchange_weak(cur, target))
            break;
    }
    Log::Normal(
        "SDF content apply scheduled ({}, wait {}s)",
        reason,
        delay.count());
}
}  // namespace

class SDF_Mod final : public CppUserModBase {
    static inline bool hooks_registered_ = false;

    static void applyContent(const char* reason);
    static void applyLightRemap(const char* reason);

public:
    SDF_Mod();
    ~SDF_Mod() override;

    auto on_unreal_init() -> void override;
    auto on_update() -> void override;
    auto on_lua_start(StringViewType mod_name, LuaMadeSimple::Lua &lua, LuaMadeSimple::Lua &main_lua, LuaMadeSimple::Lua &async_lua, LuaMadeSimple::Lua *hook_lua) -> void override;
};

#define MOD_EXPORT __declspec(dllexport)
extern "C" {
MOD_EXPORT inline CppUserModBase* start_mod(){ return new SDF_Mod(); }
MOD_EXPORT inline void uninstall_mod(const CppUserModBase* mod) { delete mod; }
}

void SDF_Mod::applyLightRemap(const char* reason) {
    try {
        SoftPathRemapper::RemapInventoryItemTypes();
        SoftPathRemapper::ScheduleFollowUpRemaps(6);
        Log::Verbose("SDF light MP remap finished ({})", reason);
    } catch (const std::exception& e) {
        Log::Warning("SDF light remap failed ({}): {}", reason, e.what());
    } catch (...) {
        Log::Warning("SDF light remap failed ({})", reason);
    }
}

void SDF_Mod::applyContent(const char* reason) {
    // Proton/Wine: a full Pre+Post pass doubles ~45s of StaticConstructObject work and
    // overlaps UE4SS GC ("Freed invalid callbacks"), which correlates with ACCESS_VIOLATION
    // dumps mid-apply. Skip Post when Pre just finished; never nest applies.
    // Still run a light SoftPathRemapper pass so late-joining clients heal host soft refs.
    if (g_apply_in_progress.exchange(true)) {
        Log::Warning("SDF content apply skipped ({}): already in progress", reason);
        return;
    }

    const auto unlock = [](void*) { g_apply_in_progress = false; };
    std::unique_ptr<void, decltype(unlock)> guard(reinterpret_cast<void*>(1), unlock);
    g_pending_apply = false;
    g_apply_after_ms = 0;

    {
        std::lock_guard lock(g_apply_mu);
        const auto now = std::chrono::steady_clock::now();
        if (g_last_full_apply.time_since_epoch().count() != 0 &&
            now - g_last_full_apply < kSkipPostIfPreWithin) {
            Log::Verbose(
                "SDF full apply skipped ({}) — last apply within {}s, MP remap only",
                reason,
                std::chrono::duration_cast<std::chrono::seconds>(kSkipPostIfPreWithin).count());
            applyLightRemap("duplicate-apply-light");
            return;
        }
    }

    try {
        Log::Verbose("SDF Version {} applying content ({})", SDFModVersion, reason);

        RegistryHelper::ResetStableOuterCache();

        if (!hooks_registered_) {
            Hooks::RegisterHooks();
            hooks_registered_ = true;
        }

        // Rescan every apply so late-loaded mod folders still work; FindOrConstruct is idempotent.
        FileTraversal::DeleteCache();
        FileTraversal::ScanFiles();

        SDF_Impl::TriggerEvent(SDF::Event::PreTraverse);
        SDF_Impl::TriggerEvent(SDF::Event::PostTraverse);

        // ItemTypes first: inventories/recipes soft-reference them.
        // Scans before recipes that unlock from scan_data.
        StoryGoalParser::ParseStoryGoals();
        ItemTypeParser::ParseItemTypes();
        ScanDataParser::ParseScanData();

        SDF_Impl::TriggerEvent(SDF::Event::PreCategory);
        CategoryParser::ParseCategories();
        SDF_Impl::TriggerEvent(SDF::Event::PostCategory);

        SDF_Impl::TriggerEvent(SDF::Event::PreRecipe);
        RecipeParser::ParseRecipes();
        SDF_Impl::TriggerEvent(SDF::Event::PostRecipe);

        BuilderActionParser::ParseBuilderActions();

        SDF_Impl::TriggerEvent(SDF::Event::PreDatabankEntry);
        DatabankEntryParser::ParseDatabankEntries();
        SDF_Impl::TriggerEvent(SDF::Event::PostDatabankEntry);

        // Heal host/client ItemType soft refs onto this peer's Transient SDF assets.
        SoftPathRemapper::ResetSessionState();
        SoftPathRemapper::RemapInventoryItemTypes();
        SoftPathRemapper::ScheduleFollowUpRemaps(6);

        // Hook Blueprint UI events for custom icon rendering
        Hooks::RegisterBlueprintUIHooks();

#ifdef DEVELOPMENT
        BioModFactory bmf("CustomBioMod", false);
        bmf.setName("Test Bio Mod");
        bmf.setDescription("This bio mod is for testing the ability of SDF to create custom bio mods");
        bmf.setType(EUWEBioAbilityType::Passive);
        if (!bmf.registerBioMod())
            Log::Warning("Failed to register test biomod");
#endif
        {
            std::lock_guard lock(g_apply_mu);
            g_last_full_apply = std::chrono::steady_clock::now();
        }
        Log::Verbose("SDF content apply finished ({})", reason);
        g_apply_retries = 0;
    } catch (const std::exception& e) {
        // Never throw out of LoadMap hooks — UE4SS removes the callback permanently.
        Log::Error("SDF content apply failed ({}): {}", reason, e.what());
        if (g_apply_retries.fetch_add(1) < 2)
            scheduleApply("Retry", kDeferAfterLoadMap);
    } catch (...) {
        Log::Error("SDF content apply failed ({}) with unknown exception", reason);
        if (g_apply_retries.fetch_add(1) < 2)
            scheduleApply("Retry", kDeferAfterLoadMap);
    }
}

void SDF_Mod::on_unreal_init() {
    const Hook::FCallbackOptions common_opts {true, false, STR("SDF"), STR("SDF_Startup")};

    Hook::RegisterLoadMapPreCallback([](Hook::TCallbackIterationData<bool>&, UEngine*, FWorldContext&, FURL, UPendingNetGame*, FString&) {
        // Recipe parsing & asset construction are handled synchronously in
        // LoadMapPost (see below) so "Load save" can't observe pre-mod recipes.
        // Do not run the full apply here: Proton Shipping AVs in UStruct::Link.
    }, common_opts);

    Hook::RegisterLoadMapPostCallback([](Hook::TCallbackIterationData<bool>&, UEngine*, FWorldContext&, FURL, UPendingNetGame*, FString&) {
        // Apply immediately during LoadMapPost so recipe/blueprint-dependent
        // initialization during save load can't race ahead of SDF.
        SDF_Mod::applyContent("LoadMapPostBlocking");
    }, common_opts);
}

void SDF_Mod::on_update() {
    if (g_pending_apply.load() && !g_apply_in_progress.load() &&
        SteadyNowMs() >= g_apply_after_ms.load()) {
        applyContent("DeferredTick");
    }
    // Don't remap while a full content apply is mutating registries / constructing assets.
    if (g_apply_in_progress.load())
        return;
    SoftPathRemapper::TickFollowUpRemaps();
}

SDF_Mod::SDF_Mod() {
    ModVersion = W(SDFModVersion);
    ModName = L"Subnautica Data Framework";
    ModAuthors = L"Limo";
    ModDescription = L"A Subnautica 2 framework that allows for data driven content mods";
}

SDF_Mod::~SDF_Mod() {
    if (hooks_registered_)
        Hooks::UnregisterHooks();
}

void SDF_Mod::on_lua_start(StringViewType /*mod_name*/, LuaMadeSimple::Lua &lua, LuaMadeSimple::Lua & /*main_lua*/, LuaMadeSimple::Lua & /*async_lua*/, LuaMadeSimple::Lua * /*hook_lua*/) {
#ifdef DEVELOPMENT
    SDF_Lua::RegisterLuaTypes(lua);
#else
    (void)lua;
#endif
}

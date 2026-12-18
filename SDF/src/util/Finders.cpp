//
// Created by Limo on 28/05/2026.
//

#include "Finders.hpp"

#include "UObjectGlobals.hpp"
#include "UObject.hpp"
#include "UtfN.hpp"
#include "util/RegistryHelper.hpp"
#include "sdk/SoftObjectHelpers.hpp"

#include <format>
#include <map>
#include <vector>

namespace {
std::map<std::string, UUWEItemType*> g_itemAliases;
std::map<std::string, UUWECraftingRecipe*> g_recipeAliases;
} // namespace

template <UObjectDerived T>
T *Finders::findObject(const std::wstring &typeName, const std::string &fullName) {
    const auto result = UObjectGlobals::FindObject(typeName.c_str(), UtfN::StringToWString(fullName).c_str());
    return reinterpret_cast<T*>(result);
}

template<UObjectDerived T>
bool Finders::tryFindObject(const std::wstring &typeName, const std::string &fullName, T **outObject) {
    *outObject = findObject<T>(typeName, fullName);
    return *outObject != nullptr;
}

UObject* Finders::searchFirstOfInternal(const std::string &typeId) {
    return UObjectGlobals::FindFirstOf(UtfN::StringToWString(typeId).c_str());
}

namespace {

bool IsCraftingRecipeCategory(UObject* obj)
{
    if (!obj)
        return false;
    try {
        auto* cls = obj->GetClassPrivate();
        if (!cls)
            return false;
        const auto name = cls->GetName();
        return name == STR("UWECraftingRecipeCategory") ||
               name.find(STR("CraftingRecipeCategory")) != StringType::npos;
    } catch (...) {
        return false;
    }
}

UUWECraftingRecipeCategory* FindLoadedCategoryByName(const std::string& objectName)
{
    std::vector<UObject*> all;
    UObjectGlobals::FindAllOf(L"UWECraftingRecipeCategory", all);
    const auto want = UtfN::StringToWString(objectName);
    for (auto* obj : all) {
        if (!IsCraftingRecipeCategory(obj))
            continue;
        try {
            if (obj->GetName() == want)
                return reinterpret_cast<UUWECraftingRecipeCategory*>(obj);
        } catch (...) {
        }
    }
    return nullptr;
}

} // namespace

namespace {

template <UObjectDerived T>
T* FindLoadedByObjectName(const wchar_t* typeName, const std::wstring& objectName)
{
    std::vector<UObject*> all;
    UObjectGlobals::FindAllOf(typeName, all);
    for (auto* obj : all) {
        if (obj && obj->GetName() == objectName)
            return reinterpret_cast<T*>(obj);
    }
    return nullptr;
}

UUWEItemType* TryLoadItemSoftPath(const std::string& objectName)
{
    static constexpr const char* kFolders[] = {
        "ItemType",
        "ItemType/Deprecated",
        "ItemType/Modifications",
        "ItemType/Resource",
        "ItemType/WrecksAndScraps",
        "ItemType/BaseBuilding/BaseObjects",
        // Added in the UE 5.7 build (CL 141370).
        "ItemType/Tools",
        "ItemType/Deployables",
        "ItemType/Resource/Mega",
        "ItemType/BaseBuilding",
        "ItemType/BaseBuilding/BaseObjects/Axum",
        "ItemType/BaseBuilding/BaseObjects/Decorative",
    };
    // Some 5.7 resources (GrapheneIngot, CausticLye, MethaneClathrate) are cooked outside /Game/Data.
    static constexpr const char* kExtraRoots[] = {
        "/Game/Blueprints/Items/Resources",
    };
    const auto want = UtfN::StringToWString(objectName);
    for (const char* root : kExtraRoots) {
        const auto path = UtfN::StringToWString(std::format("{}/{}.{}", root, objectName, objectName));
        auto* obj = SoftObjectHelpers::LoadBySoftPath(path);
        if (obj && obj->GetName() == want)
            return reinterpret_cast<UUWEItemType*>(obj);
    }
    for (const char* folder : kFolders) {
        const auto path = UtfN::StringToWString(
            std::format("/Game/Data/{}/{}.{}", folder, objectName, objectName));
        auto* obj = SoftObjectHelpers::LoadBySoftPath(path);
        if (!obj)
            continue;
        // Wrong-folder stubs can LoadBySoftPath successfully; only keep an exact name match
        // (Celestine lives under ItemType/Resource/, not ItemType/).
        if (obj->GetName() != want)
            continue;
        return reinterpret_cast<UUWEItemType*>(obj);
    }
    return nullptr;
}

UUWECraftingRecipe* TryLoadRecipeSoftPath(const std::string& recipeId)
{
    // Shipping packages often nest under subfolders (Processor/Ingots, Fabricator/Materials)
    // even when older dumps listed the flat Processor/ path. Try both.
    static constexpr const char* kFolders[] = {
        "CraftingRecipes/Processor/Ingots",
        "CraftingRecipes/Processor/AlternateRecipes",
        "CraftingRecipes/Processor/BiofuelBlocks",
        "CraftingRecipes/Processor",
        "CraftingRecipes/Fabricator/Materials",
        "CraftingRecipes/Fabricator",
        "CraftingRecipes/ModificationStation",
        "CraftingRecipes/Builder",
        "CraftingRecipes/Builder/Axum",
        "CraftingRecipes/Builder/Tailing",
        "CraftingRecipes/Builder/Gameplay/Carryables",
        "CraftingRecipes/Builder/BigSubPowerCore",
        "CraftingRecipes/VehicleCrafter",
        "CraftingRecipes",
    };
    const std::string names[] = {
        "DA_" + recipeId + "Recipe",
        "DA_" + recipeId + "_Recipe",
        "DA_" + recipeId,
    };
    for (const auto& objectName : names) {
        const auto want = UtfN::StringToWString(objectName);
        for (const char* folder : kFolders) {
            const auto path = UtfN::StringToWString(
                std::format("/Game/Data/{}/{}.{}", folder, objectName, objectName));
            auto* obj = SoftObjectHelpers::LoadBySoftPath(path);
            if (!obj)
                continue;
            if (obj->GetName() != want)
                continue;
            return reinterpret_cast<UUWECraftingRecipe*>(obj);
        }
    }
    return nullptr;
}

} // namespace

UUWEItemType *Finders::searchItem(const std::string &itemId) {
    if (const auto it = g_itemAliases.find(itemId); it != g_itemAliases.end() && it->second)
        return it->second;
    auto tryName = [&](const std::string& objectName) -> UUWEItemType* {
        if (auto* stable = RegistryHelper::FindExisting<UUWEItemType>("ItemTypes", objectName))
            return stable;
        if (auto* resident = findObject<UUWEItemType>(L"UWEItemType", objectName))
            return resident;
        // Unpublished / late-streamed ItemTypes miss FindObject (same as recipes).
        if (auto* loaded = FindLoadedByObjectName<UUWEItemType>(L"UWEItemType", UtfN::StringToWString(objectName)))
            return loaded;
        return TryLoadItemSoftPath(objectName);
    };

    // Keys that already contain ItemType (e.g. Tadpole_CrushDepthUpgrade01_ItemType_01)
    // must try DA_{id} first. Appending another _ItemType LoadBySoftPath's a bogus
    // path and can return junk before the DA_{id} fallback.
    if (itemId.find("ItemType") != std::string::npos) {
        if (UUWEItemType* item = tryName("DA_" + itemId))
            return item;
        if (UUWEItemType* item = tryName("DA_" + itemId + "_01"))
            return item;
        return nullptr;
    }

    // Standard cooked form: DA_{id}_ItemType (e.g. Titanium → DA_Titanium_ItemType).
    if (UUWEItemType* item = tryName("DA_" + itemId + "_ItemType"))
        return item;

    // Numbered cooked names: DA_Tadpole_CrushDepthUpgrade01_ItemType_01
    if (UUWEItemType* item = tryName("DA_" + itemId + "_ItemType_01"))
        return item;

    std::vector<UObject*> all;
    UObjectGlobals::FindAllOf(L"UWEItemType", all);
    const auto prefix = UtfN::StringToWString("DA_" + itemId);
    for (auto* obj : all) {
        if (!obj)
            continue;
        const auto name = obj->GetName();
        if (name == prefix || name.starts_with(prefix + L"_"))
            return reinterpret_cast<UUWEItemType*>(obj);
    }
    return nullptr;
}

UUWECraftingRecipe *Finders::searchRecipe(const std::string &recipeId) {
    if (const auto it = g_recipeAliases.find(recipeId); it != g_recipeAliases.end() && it->second)
        return it->second;

    auto tryName = [&](const std::string& objectName) -> UUWECraftingRecipe* {
        if (auto* stable = RegistryHelper::FindExisting<UUWECraftingRecipe>("Recipes", objectName))
            return stable;
        if (auto* resident = findObject<UUWECraftingRecipe>(L"UWECraftingRecipe", objectName))
            return resident;
        if (auto* loaded = FindLoadedByObjectName<UUWECraftingRecipe>(
                L"UWECraftingRecipe", UtfN::StringToWString(objectName)))
            return loaded;
        return nullptr;
    };

    UUWECraftingRecipe *recipe = tryName("DA_" + recipeId + "Recipe");
    if (!recipe && !recipeId.ends_with("_"))
        recipe = searchRecipe(recipeId + "_");
    if (recipe == nullptr)
        recipe = tryName("DA_" + recipeId);
    if (recipe != nullptr)
        return recipe;

    // Unpublished cooked recipes can miss FindObject's name lookup. Walk residents
    // so recipe_modify still finds DA_TrackingTagRecipe on every peer.
    std::vector<UObject*> all;
    UObjectGlobals::FindAllOf(L"UWECraftingRecipe", all);
    const auto wantRecipe = UtfN::StringToWString("DA_" + recipeId + "Recipe");
    const auto wantBare = UtfN::StringToWString("DA_" + recipeId);
    for (auto* obj : all) {
        if (!obj)
            continue;
        const auto name = obj->GetName();
        if (name == wantRecipe || name == wantBare)
            return reinterpret_cast<UUWECraftingRecipe*>(obj);
    }

    if (!recipeId.ends_with("_")) {
        if (auto* loaded = TryLoadRecipeSoftPath(recipeId))
            return loaded;
    }

    // Seafrog was constructed as a subobject of the GenericLocker recipe package.
    const auto lockerChild = UtfN::StringToWString(
        "/Game/Data/CraftingRecipes/Builder/DA_GenericLockerRecipe.DA_" + recipeId + "Recipe");
    if (auto* nested = findObject<UUWECraftingRecipe>(L"UWECraftingRecipe",
            UtfN::WStringToString(lockerChild)))
        return nested;
    if (auto* nested = reinterpret_cast<UUWECraftingRecipe*>(
            UObjectGlobals::StaticFindObject(nullptr, nullptr, lockerChild.c_str())))
        return nested;
    return nullptr;
}

UUWECraftingRecipeCategory *Finders::searchRecipeCategory(const std::string &categoryId) {
    const auto objectName = "DA_" + categoryId;
    if (auto* stable = RegistryHelper::FindExisting<UUWECraftingRecipeCategory>("Categories", objectName)) {
        if (IsCraftingRecipeCategory(stable))
            return stable;
    }
    // Already-loaded cooked cats only. Name-only FindObject / soft-load of
    // DA_ResourcesAdvancedMaterials during LoadMapPre AVd in shipping (RVA 0x15897df).
    if (auto* loaded = FindLoadedCategoryByName(objectName))
        return loaded;

    std::vector<UObject*> all;
    UObjectGlobals::FindAllOf(L"UWECraftingRecipeCategory", all);
    const auto needle = UtfN::StringToWString(categoryId);
    UUWECraftingRecipeCategory* fallback = nullptr;
    int matches = 0;
    for (auto* obj : all) {
        if (!IsCraftingRecipeCategory(obj))
            continue;
        try {
            const auto name = obj->GetName();
            if (name == needle || name.ends_with(needle)) {
                ++matches;
                fallback = reinterpret_cast<UUWECraftingRecipeCategory*>(obj);
            }
        } catch (...) {
        }
    }
    if (matches == 1)
        return fallback;

    // Cooked categories are soft-referenced and often not resident yet when the apply runs,
    // which made category_modify / parent_category / recipe category lookups fail silently.
    // The apply runs in LoadMapPost (not LoadMapPre, where soft-loads AVd), the same point
    // TryLoadRecipeSoftPath already loads recipes from.
    if (categoryId.ends_with("_"))
        return nullptr;
    static constexpr const char* kCategoryFolders[] = {
        "Fabricator",
        "Processor",
        "ModificationStation",
        "VehicleBay",
        "Builder",
        "Builder/Deprecated",
        "",
    };
    const auto want = UtfN::StringToWString(objectName);
    for (const char* folder : kCategoryFolders) {
        const auto path = UtfN::StringToWString(std::format(
            "/Game/Data/CraftingRecipes/Categories/{}{}{}.{}",
            folder, *folder ? "/" : "", objectName, objectName));
        auto* obj = SoftObjectHelpers::LoadBySoftPath(path);
        if (obj && obj->GetName() == want && IsCraftingRecipeCategory(obj))
            return reinterpret_cast<UUWECraftingRecipeCategory*>(obj);
    }
    return nullptr;
}

UUWEScanData *Finders::searchScanData(const std::string &scanId) {
    const auto objectName = "DA_" + scanId + "_ScanData";
    if (auto* stable = RegistryHelper::FindExisting<UUWEScanData>("ScanData", objectName))
        return stable;
    return findObject<UUWEScanData>(L"UWEScanData", objectName);
}

UUWEDatabankEntry *Finders::searchDatabankEntry(const std::string &scanId) {
    const auto objectName = "DA_" + scanId + "_DatabankEntry";
    if (auto* stable = RegistryHelper::FindExisting<UUWEDatabankEntry>("Databank", objectName))
        return stable;
    return findObject<UUWEDatabankEntry>(L"UWEDatabankEntry", objectName);
}

UUWEStoryGoal *Finders::searchStoryGoal(const std::string &goalId) {
    UUWEStoryGoal *goal = nullptr;
    if (auto* stable = RegistryHelper::FindExisting<UUWEStoryGoal>("StoryGoals", "DA_StoryGoal_" + goalId))
        return stable;
    if (!tryFindObject(L"UWEStoryGoal", "DA_StoryGoal_" + goalId,  &goal))
        if (!tryFindObject(L"UWEStoryGoal", "DA_" + goalId + "_StoryGoal",  &goal))
            goal = findObject<UUWEStoryGoal>(L"UWEStoryGoal", "DA_" + goalId + "_SG");
    return goal;
}

UUWEStoryGoalRule *Finders::searchStoryGoalRule(const std::string &ruleId) {
    return findObject<UUWEStoryGoalRule>(L"UWEStoryGoalRule", "DA_" + ruleId);
}

USN2BuilderConstructActionData *Finders::searchBuilderAction(const std::string &dataId) {
    const auto objectName = "DA_" + dataId;
    if (auto* stable = RegistryHelper::FindExisting<USN2BuilderConstructActionData>("BuilderActions", objectName + "_ConstructData"))
        return stable;
    if (auto* stable = RegistryHelper::FindExisting<USN2BuilderConstructActionData>("BuilderActions", objectName))
        return stable;
    return findObject<USN2BuilderConstructActionData>(L"SN2BuilderConstructActionData", objectName);
}

UUWEBioAbilityData *Finders::searchBioAbilityData(const std::string &abilityName) {
    const auto objectName = "DA_" + abilityName + "_BioAbilityData";
    if (auto* stable = RegistryHelper::FindExisting<UUWEBioAbilityData>("BioMods", objectName))
        return stable;
    return findObject<UUWEBioAbilityData>(L"UWEBioAbilityData", objectName);
}

void Finders::rememberItem(const std::string &itemId, UUWEItemType *item) {
    if (itemId.empty() || !item)
        return;
    g_itemAliases[itemId] = item;
}

void Finders::rememberRecipe(const std::string &recipeId, UUWECraftingRecipe *recipe) {
    if (recipeId.empty() || !recipe)
        return;
    g_recipeAliases[recipeId] = recipe;
}

UTexture2D *Finders::searchTexture(const std::string &textureName) {
    return findObject<UTexture2D>(L"UTexture2D", textureName);
}

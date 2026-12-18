//
// Created by Limo on 21/05/2026.
//

#include "registering/RecipeFactory.hpp"

#include <algorithm>
#include <ranges>

#include "api/cpp/SDF.hpp"
#include "sdk/RecipeStructHelpers.hpp"
#include "sdk/SoftObjectHelpers.hpp"
#include "sdk/ScriptArrayHelpers.hpp"
#include "util/Finders.hpp"
#include "util/Log.hpp"
#include "util/RegistryHelper.hpp"
#include "UObjectGlobals.hpp"
#include "UtfN.hpp"

using namespace RC;
using namespace Unreal;

std::vector<UUWECraftingRecipe*> RecipeFactory::registeredRecipes;
std::vector<UUWECraftingRecipe*> RecipeFactory::registeredRecipesLifePod;

RecipeFactory::RecipeFactory(std::string recipeId, const bool isModify)
    : recipeId(std::move(recipeId)), recipeName("Empty"), recipeDescription("Empty") {
    modifyMode = isModify;
    if (isModify) {
        craftingTime = -1;
    }
    // Do not stamp T_DefaultImage on create — it shows as a white/grey placeholder in UI.
    // Icons come from TOML ITEM/FILE paths or are inherited from the first output item.
}

void RecipeFactory::setName(const std::string &recipeName) {
    this->recipeName = recipeName;
}

void RecipeFactory::setDescription(const std::string &recipeDescription) {
    this->recipeDescription = recipeDescription;
}

bool RecipeFactory::setCategory(const std::string &categoryId) {
    return setCategory(Finders::searchRecipeCategory(categoryId));
}

bool RecipeFactory::setCategory(UUWECraftingRecipeCategory *category) {
    if (category == nullptr)
        return false;
    recipeCategory = category;
    return true;
}

bool RecipeFactory::setIconFromItem(const std::string &itemId) {
    if (setIconFromItem(Finders::searchItem(itemId)))
        return true;
    // Item not in GUObjectArray yet — do not force-load ItemType packages (Proton crash).
    // Point at the cooked IconBaker soft path; UI streams it when the package is ready.
    if (itemId.empty())
        return false;
    iconSourceItem = nullptr;
    recipeTexture = nullptr;
    iconSourceSoftPath = std::format(
        "/Game/Utility/Editor/IconBaker/IconTextures/IconBaker_Misc/T_{}_Icon.T_{}_Icon",
        itemId,
        itemId);
    recipeTextureModified = true;
    return true;
}

bool RecipeFactory::setIconFromItem(UUWEItemType *item) {
    if (item == nullptr)
        return false;
    iconSourceItem = item;
    iconSourceSoftPath.clear();
    // Soft-copy only — never LoadAsset_Blocking ItemType/Thumbnail packages here.
    recipeTexture = item->GetThumbnailLoaded();
    recipeTextureModified = true;
    return true;
}

bool RecipeFactory::setIcon(UTexture2D *icon) {
    if (icon == nullptr)
        return false;
    recipeTextureModified = true;
    recipeTexture = icon;
    iconSourceItem = nullptr;
    iconSourceSoftPath.clear();
    return true;
}

void RecipeFactory::setIcon(const TSoftObjectPtr<UTexture2D> &icon) {
    // Never call TSoftObjectPtr::Get()/LoadSynchronous — UE4 path layout ≠ UE5.
    recipeTextureModified = true;
    recipeTexture = SoftObjectHelpers::GetLoadedOnly(icon);
    iconSourceItem = nullptr;
    iconSourceSoftPath.clear();
}

bool RecipeFactory::addIngredient(const std::string &itemId, const int32_t amount) {
    return addIngredient(Finders::searchItem(itemId), amount);
}

bool RecipeFactory::addIngredient(UUWEItemType *item, const int32_t amount) {
    if (item == nullptr || amount < 1)
        return false;
    ingredients.push_back({item, amount});
    return true;
}

bool RecipeFactory::addOutput(const std::string &itemId, const int32_t amount) {
    return addOutput(Finders::searchItem(itemId), amount);
}

bool RecipeFactory::addOutput(UUWEItemType *item, const int32_t amount) {
    if (item == nullptr || amount < 1)
        return false;
    outputs.push_back({item, amount});
    return true;
}

bool RecipeFactory::addUnlockingRequirementPickup(const std::string &ruleSet, const std::string &itemId) {
    auto* item = Finders::searchItem(itemId);
    if (!item) {
        if (auto* recipe = Finders::searchRecipe(itemId))
            item = reinterpret_cast<UUWEItemType*>(RecipeStructHelpers::GetFirstOutputItem(recipe));
    }
    if (!item) {
        Log::Warning("Pickup unlock '{}' did not resolve to an ItemType", itemId);
        return false;
    }
    Log::Normal(
        "Pickup unlock '{}' EventAsset={}",
        itemId,
        UtfN::WStringToString(item->GetName()));
    return addUnlockingRequirementPickup(ruleSet, item);
}

bool RecipeFactory::addUnlockingRequirementPickup(const std::string &ruleSet, UUWEItemType *item) {
    if (item == nullptr)
        return false;
    return addUnlockingRequirement(ruleSet, RecipeStructHelpers::UnlockRuleEntryDesc{
        .EventType = static_cast<uint8>(ERecipeEventTypes::OnPickup),
        .RequirementScope = static_cast<uint8>(ERequirementScope::PlayerSpecific),
        .RequiredCount = 1,
        .EventAsset = item,
    });
}

bool RecipeFactory::addUnlockingRequirementScanData(const std::string &ruleSet, const std::string &dataId) {
    return addUnlockingRequirementScanData(ruleSet, Finders::searchScanData(dataId));
}

bool RecipeFactory::addUnlockingRequirementScanData(const std::string &ruleSet, UUWEScanData *data) {
    if (data == nullptr)
        return false;
    return addUnlockingRequirement(ruleSet, RecipeStructHelpers::UnlockRuleEntryDesc{
        .EventType = static_cast<uint8>(ERecipeEventTypes::OnFullScan),
        .RequirementScope = static_cast<uint8>(ERequirementScope::PlayerSpecific),
        .RequiredCount = 1,
        .EventAsset = data,
    });
}

bool RecipeFactory::addUnlockingRequirement(const std::string &ruleSet, RecipeStructHelpers::UnlockRuleEntryDesc entry) {
    if (ruleSet.empty())
        return false;
    unlockingRules[ruleSet].emplace_back(entry);
    return true;
}

void RecipeFactory::modifyRemoveRequirements() {
    removeRequirementsModify = true;
}

void RecipeFactory::setCraftingTime(const float time) {
    craftingTime = time;
}

void RecipeFactory::setAvailableInLifepod(const bool available) {
    availableInLifePod = available;
    availableInLifePodModify = true;
}

void RecipeFactory::setOrderingIndex(const int orderingIndex) {
    this->orderingIndex = orderingIndex;
    orderingIndexModify = true;
}

void RecipeFactory::setPublished(const bool published) {
    this->published = published;
    publishedModify = true;
}

void RecipeFactory::setDefaultRecipeState(const ERecipeState state) {
    defaultRecipeState = state;
    defaultRecipeStateModify = true;
}

UUWECraftingRecipe* RecipeFactory::registerRecipe() const {
    // Clone a fabricator recipe so Category/CraftedBy/unlock layout match the
    // in-world fabricator. Tadpole chassis copies DuplicatesBuilderActionData
    // and vehicle unlock rules, which hide the result from the fabricator UI.
    auto* base = Finders::searchRecipe("IsotonicDrink");
    if (!base)
        base = Finders::searchRecipe("FirstAidKit");
    if (!base)
        base = Finders::searchRecipe("Tadpole_HAUL_Chassis");
    if (!base)
        base = Finders::searchRecipe("Tadpole");
    if (!base)
        base = Finders::searchFirstOf<UUWECraftingRecipe>("UWECraftingRecipe");
    if (base == nullptr)
        return nullptr;

    auto createText = std::format("DA_{}", recipeId);
    if (!createText.contains("Recipe"))
        createText.append("Recipe");

    auto constructSeafrogStyle = [&]() -> UUWECraftingRecipe* {
        if (auto* existing = RegistryHelper::FindExisting<UUWECraftingRecipe>("Recipes", createText))
            return existing;
        if (auto* transient = RegistryHelper::FindOrConstructPersistent(base, createText, "Recipes"))
            return transient;
        Log::Warning("Transient construct failed for {} — not cloning beside cooked {}", createText, UtfN::WStringToString(base->GetPathName()));
        return nullptr;
    };

    const auto recipe = [&]() -> UUWECraftingRecipe* {
        if (!modifyMode)
            return constructSeafrogStyle();
        if (auto* existing = Finders::searchRecipe(recipeId))
            return existing;
        Log::Warning("recipe_modify {} not found — skipping (will not clone into a cooked package)", recipeId);
        return nullptr;
    }();
    if (recipe == nullptr) {
        Log::Warning(
            "Recipe {} construct returned null (template={})",
            recipeId,
            UtfN::WStringToString(base->GetPathName()));
        return nullptr;
    }
    Log::Normal(
        "Recipe {} object={}",
        recipeId,
        UtfN::WStringToString(recipe->GetPathName()));
    if (!modifyMode || publishedModify) {
        recipe->SetPublishedStatus(
            published ? EUWEPublishedStatus::Published : EUWEPublishedStatus::Unpublished);
        Log::Normal(
            "Recipe {} PublishedStatus={}",
            recipeId,
            published ? "Published" : "Unpublished");
    }

    if (orderingIndexModify)
        recipe->SetOrderingIndex(orderingIndex);

    if (iconSourceItem != nullptr) {
        // Copy cooked SoftObject Thumbnail path from the item — UI streams this reliably.
        SoftObjectHelpers::CopyObjectProperty(recipe, L"Thumbnail", iconSourceItem);
        const FString SoftPath = SoftObjectHelpers::ToPathString(
            recipe->GetThumbnailProperty(), recipe->GetThumbnailRaw());
        const auto* Chars = SoftPath.GetCharArray().GetData();
        Log::Normal(
            "Recipe {} Thumbnail copied from item soft={} loaded={}",
            recipeId,
            Chars ? UtfN::WStringToString(StringType(Chars)) : "<null>",
            SoftObjectHelpers::LoadSynchronous(recipe->GetThumbnailRaw()) ? "yes" : "no");
    } else if (!iconSourceSoftPath.empty()) {
        SoftObjectHelpers::AssignSoftPath(
            recipe, L"Thumbnail", UtfN::StringToWString(iconSourceSoftPath));
        Log::Normal(
            "Recipe {} Thumbnail soft-path (item not resident) soft={} loaded={}",
            recipeId,
            iconSourceSoftPath,
            SoftObjectHelpers::LoadSynchronous(recipe->GetThumbnailRaw()) ? "yes" : "no");
    } else if (recipeTextureModified && recipeTexture != nullptr) {
        recipe->SetThumbnail(recipeTexture);
        const FString SoftPath = SoftObjectHelpers::ToPathString(
            recipe->GetThumbnailProperty(), recipe->GetThumbnailRaw());
        const auto* Chars = SoftPath.GetCharArray().GetData();
        Log::Normal(
            "Recipe {} Thumbnail soft={} loaded={}",
            recipeId,
            Chars ? UtfN::WStringToString(StringType(Chars)) : "<null>",
            SoftObjectHelpers::LoadSynchronous(recipe->GetThumbnailRaw()) ? "yes" : "no");
    } else if (!modifyMode && !outputs.empty() && outputs.front().item != nullptr) {
        // New recipes without an explicit icon: inherit first output's cooked Thumbnail.
        SoftObjectHelpers::CopyObjectProperty(recipe, L"Thumbnail", outputs.front().item);
        Log::Normal("Recipe {} Thumbnail inherited from output item", recipeId);
    }
    if (!modifyMode || recipeName != "Empty")
        recipe->SetName_0(FText(UtfN::StringToWString(recipeName).c_str()));
    if (!modifyMode || recipeDescription != "Empty")
        recipe->SetDescription(FText(UtfN::StringToWString(recipeDescription).c_str()));

    if (!modifyMode || recipeCategory != nullptr)
        recipe->SetCategory(recipeCategory);
    if (!modifyMode || craftingTime != -1)
        recipe->SetCraftingTime(craftingTime);
    if (!modifyMode)
        recipe->SetDuplicatesBuilderActionData(false);

    // Always clear before re-add: LoadMap Pre+Post both FindOrConstruct the same
    // recipe, and create-mode used to append on the second pass (duplicate ingredients).
    if (!ingredients.empty() || (modifyMode && removeRequirementsModify))
        RecipeStructHelpers::ClearArray(recipe, L"Requirements");
    for (const auto& ingredient : ingredients)
        RecipeStructHelpers::AddRequirement(recipe, ingredient.item, ingredient.amount);

    if (!outputs.empty())
        RecipeStructHelpers::ClearArray(recipe, L"Output");
    for (const auto& out : outputs)
        RecipeStructHelpers::AddOutput(recipe, out.item, out.amount);

    // New recipes clone a cooked template; leftover unlock rules keep them Locked
    // in the fabricator even after DefaultRecipeState=Unlocked.
    if (!modifyMode || !unlockingRules.empty() || removeRequirementsModify)
        RecipeStructHelpers::ClearUnlockingRequirements(recipe);

    for (const auto& [ruleSet, entries] : unlockingRules) {
        RecipeStructHelpers::AddUnlockingRuleSet(recipe, UtfN::StringToWString(ruleSet), entries);
        recipe->SetDefaultRecipeState(ERecipeState::Locked);
    }
    if (unlockingRules.empty() && (!modifyMode || publishedModify || defaultRecipeStateModify) && published)
        recipe->SetDefaultRecipeState(ERecipeState::Unlocked);
    if (defaultRecipeStateModify)
        recipe->SetDefaultRecipeState(defaultRecipeState);

    if ((!modifyMode || publishedModify) && published) {
        for (const auto& out : outputs) {
            if (out.item)
                out.item->SetPublishedStatus(EUWEPublishedStatus::Published);
        }
    }

    RegistryHelper::AddToRegistry(recipe, "UWECraftingRecipe");
    // New recipes (and unpublished→published experimental ones) need the GetAll
    // hook. Ordinary recipe_modify of already-published vanilla recipes must not
    // append or the fabricator lists them twice.
    if (!modifyMode || publishedModify) {
        if (std::ranges::find(registeredRecipes, recipe) == registeredRecipes.end())
            registeredRecipes.push_back(recipe);
    }
    if (availableInLifePodModify) {
        const auto staticBrokenFabricator = UObjectGlobals::StaticFindObject(nullptr, nullptr, L"/Game/Blueprints/Crafting/BP_Fabricator_Lifepod.Default__BP_Fabricator_Lifepod_C:Crafter");
        if (staticBrokenFabricator == nullptr) {
            Log::Warning("Failed to find lifepod fabricator component");
            return recipe;
        }

        auto* listProp = staticBrokenFabricator->GetPropertyByName(L"AllowedRecipesOverride");
        if (availableInLifePod) {
            SoftObjectHelpers::ArrayAddSoftObject(staticBrokenFabricator, L"AllowedRecipesOverride", recipe);
            registeredRecipesLifePod.push_back(recipe);
        } else if (modifyMode && listProp) {
            auto* arrProp = static_cast<FArrayProperty*>(listProp);
            void* ArrayPtr = arrProp->ContainerPtrToValuePtr<void>(staticBrokenFabricator);
            const auto RecipeName = to_string(recipe->GetName());
            const int32 Count = ScriptArrayHelpers::Num(ArrayPtr);
            for (int32 i = 0; i < Count; ++i) {
                const FString Path = SoftObjectHelpers::ToPathString(
                    arrProp->GetInner(), ScriptArrayHelpers::GetRawPtr(ArrayPtr, arrProp->GetInner(), i));
                const auto* Chars = Path.GetCharArray().GetData();
                if (!Chars)
                    continue;
                const std::wstring PathStr(Chars);
                if (PathStr.find(UtfN::StringToWString(RecipeName)) == std::wstring::npos)
                    continue;
                ScriptArrayHelpers::RemoveAt(ArrayPtr, arrProp->GetInner(), i);
                break;
            }
        }
    }

    Log::Verbose("Recipe {}: {}", modifyMode ? "modified" : "registered", recipeId);
    SDF_Impl::TriggerCreateAsset(SDF::Recipe, recipeId, recipe);
    return recipe;
}

UUWECraftingRecipe* RecipeFactory::registerRecipe(const std::string& recipeId, const std::string& path) {
    if (recipeId.empty() || path.empty())
        return nullptr;
    auto* found = UObjectGlobals::StaticFindObject(nullptr, nullptr, UtfN::StringToWString(path).c_str());
    if (found == nullptr)
        found = SoftObjectHelpers::LoadBySoftPath(UtfN::StringToWString(path));
    auto* recipe = reinterpret_cast<UUWECraftingRecipe*>(found);
    if (recipe == nullptr)
        return nullptr;
    RegistryHelper::AddToRegistry(recipe, "UWECraftingRecipe");
    Finders::rememberRecipe(recipeId, recipe);
    Log::Verbose("Recipe registered from path: {} ({})", recipeId, path);
    return recipe;
}

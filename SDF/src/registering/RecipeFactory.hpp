//
// Created by Limo on 21/05/2026.
//

#pragma once

#include <map>
#include <vector>

#include "sdk/RecipeStructHelpers.hpp"
#include "sdk/Types.hpp"

class RecipeFactory {
    static std::vector<UUWECraftingRecipe*> registeredRecipes;
    static std::vector<UUWECraftingRecipe*> registeredRecipesLifePod;

    bool modifyMode = false;
    bool availableInLifePodModify = false;
    bool removeRequirementsModify = false;
    bool publishedModify = false;
    bool published = true;
    bool defaultRecipeStateModify = false;
    ERecipeState defaultRecipeState = ERecipeState::Unlocked;

    std::string recipeId, recipeName, recipeDescription;
    int orderingIndex = 0;
    bool orderingIndexModify = false;

    bool availableInLifePod = false;
    UUWECraftingRecipeCategory* recipeCategory = nullptr;
    bool recipeTextureModified = false;
    UTexture2D* recipeTexture = nullptr;
    /** When set, Thumbnail soft-ref is copied from this item (preferred over transient textures). */
    UUWEItemType* iconSourceItem = nullptr;
    /** Cooked Thumbnail soft path when the source item is not resident yet. */
    std::string iconSourceSoftPath;

    struct ItemAmount {
        UUWEItemType* item = nullptr;
        int32 amount = 0;
    };
    std::vector<ItemAmount> ingredients{};
    std::vector<ItemAmount> outputs{};
    // Host-side only — never write stub unlock structs into game memory.
    std::map<std::string, std::vector<RecipeStructHelpers::UnlockRuleEntryDesc>> unlockingRules{};
    float craftingTime = 2.0f;

    friend class Hooks;

public:
    explicit RecipeFactory(std::string recipeId, bool isModify);

    void setName(const std::string& recipeName);
    void setDescription(const std::string& recipeDescription);

    bool setCategory(const std::string &categoryId);
    bool setCategory(UUWECraftingRecipeCategory *category);

    bool setIconFromItem(const std::string &itemId);
    bool setIconFromItem(UUWEItemType *item);
    bool setIcon(UTexture2D *icon);
    void setIcon(const TSoftObjectPtr<UTexture2D> &icon);

    bool addIngredient(const std::string &itemId, int32_t amount);
    bool addIngredient(UUWEItemType *item, int32_t amount);

    bool addOutput(const std::string &itemId, int32_t amount);
    bool addOutput(UUWEItemType *item, int32_t amount);

    bool addUnlockingRequirementPickup(const std::string &ruleSet, const std::string &itemId);
    bool addUnlockingRequirementPickup(const std::string &ruleSet, UUWEItemType *item);

    bool addUnlockingRequirementScanData(const std::string &ruleSet, const std::string &dataId);
    bool addUnlockingRequirementScanData(const std::string &ruleSet, UUWEScanData* data);

    bool addUnlockingRequirement(const std::string &ruleSet, RecipeStructHelpers::UnlockRuleEntryDesc entry);
    void modifyRemoveRequirements();

    void setCraftingTime(float time);
    void setAvailableInLifepod(bool available);
    void setOrderingIndex(int orderingIndex);
    void setPublished(bool published);
    void setDefaultRecipeState(ERecipeState state);

    [[nodiscard]] UUWECraftingRecipe* registerRecipe() const;
    /** Soft-load a cooked recipe and bind it to a TOML id (recipe_register). */
    static UUWECraftingRecipe* registerRecipe(const std::string& recipeId, const std::string& path);
};

//
// Created by Limo on 23/05/2026.
//

#include "registering/CategoryFactory.hpp"

#include <format>

#include "registering/RecipeFactory.hpp"
#include "UObjectGlobals.hpp"
#include "util/Log.hpp"
#include "UObject.hpp"
#include "UtfN.hpp"
#include "api/cpp/SDF.hpp"
#include "util/Finders.hpp"
#include "util/RegistryHelper.hpp"

using namespace RC;
using namespace Unreal;

CategoryFactory::CategoryFactory(std::string categoryId, const bool modifyMode)
    : categoryId(std::move(categoryId)), categoryName(std::move("Empty")), categoryDescription(std::move("Empty")), crafterType(ECrafterType::Undefined), modifyMode(modifyMode) {
    if (!modifyMode)
        setIcon(Finders::searchTexture("T_DefaultImage"));
}

void CategoryFactory::setName(const std::string &categoryName) {
    this->categoryName = categoryName;
}

void CategoryFactory::setDescription(const std::string &categoryDescription) {
    this->categoryDescription = categoryDescription;
}

void CategoryFactory::setCrafterType(const ECrafterType crafterType) {
    this->crafterType = crafterType;
    modifyCrafterType = true;

    if (modifyMode)
        return;

    switch (crafterType) {
        case ECrafterType::Fabricator:
            setParent("Fabricator");
            rootCategory = true;
            break;
        case ECrafterType::Refinery:
            setParent("Processor");
            break;
        case ECrafterType::ModificationStation:
            setParent("ModificationStation");
            rootCategory = true;
            break;
        case ECrafterType::VehicleFabricator:
            setParent("VehicleBay_Category");
            rootCategory = true;
            break;
        case ECrafterType::BuilderTool:
            setParent("BuilderToolCategory");
            break;
        default:
            Log::Warning("Crafter type used by {} is currently unsupported!", categoryId);
    }
}

void CategoryFactory::setOrderingIndex(const int orderingIndex) {
    this->orderingIndex = orderingIndex;
    orderingIndexModify = true;
}

void CategoryFactory::setShowWhenEmpty(const bool showWhenEmpty) {
    this->showWhenEmpty = showWhenEmpty;
    showWhenEmptyModify = true;
}

bool CategoryFactory::setParent(const std::string &categoryId) {
    return setParent(Finders::searchRecipeCategory(categoryId));
}

bool CategoryFactory::setParent(UUWECraftingRecipeCategory *category) {
    if (category == nullptr)
        return false;
    categoryParent = category;
    rootCategory = false;
    return true;
}

bool CategoryFactory::setIconFromItem(const std::string &itemId) {
    return setIconFromItem(Finders::searchItem(itemId));
}

bool CategoryFactory::setIconFromItem(UUWEItemType *item) {
    if (item == nullptr)
        return false;
    categoryTexture = item->GetThumbnailLoaded();
    return categoryTexture != nullptr;
}

bool CategoryFactory::setIcon(UTexture2D *icon) {
    if (icon == nullptr)
        return false;
    categoryTextureModified = true;
    categoryTexture = icon;
    return true;
}

UUWECraftingRecipeCategory *CategoryFactory::registerCategory() const {
    // The base only supplies the class for StaticConstructObject; load the fabricator root
    // if no category happens to be resident yet.
    auto* base = Finders::searchFirstOf<UUWECraftingRecipeCategory>("UWECraftingRecipeCategory");
    if (base == nullptr)
        base = Finders::searchRecipeCategory("Fabricator");
    if (base == nullptr) {
        Log::Warning("Category {}: no UWECraftingRecipeCategory available to construct from", categoryId);
        return nullptr;
    }

    const auto objectName = std::format("DA_{}", categoryId);
    // LimoDerEchte/SDF: StaticConstructTemplate(base, DA_{id}) as a sibling of the
    // first loaded category — not Transient FindOrConstructPersistent.
    UUWECraftingRecipeCategory* category = nullptr;
    try {
        category = modifyMode
            ? Finders::searchRecipeCategory(categoryId)
            : RegistryHelper::StaticConstructOnTemplateOuter(base, objectName);
    } catch (...) {
        Log::Warning("Category {} lookup/construct threw", categoryId);
        return nullptr;
    }
    if (category == nullptr)
        return nullptr;

    // Keep edited cooked categories (and new ones) alive: otherwise GC between the menu
    // apply and the save load drops them and the fabricator reloads the unedited asset
    // from disk. RF_MarkAsRootSet only takes effect at construction, so set it directly.
    try {
        if (!category->IsRootSet())
            category->SetRootSet();
    } catch (...) {
        Log::Warning("Category {}: could not root the object", categoryId);
    }

    try {
        Log::Normal(
            "Category {} object={}",
            categoryId,
            UtfN::WStringToString(category->GetPathName()));
        if (!modifyMode)
            category->SetPublishedStatus(EUWEPublishedStatus::Published);

        if (orderingIndexModify)
            category->SetOrderingIndex(orderingIndex);
        if (showWhenEmptyModify)
            category->SetbShowWhenEmpty(showWhenEmpty);

        if (!modifyMode || categoryName != "Empty")
            category->SetName_0(FText(UtfN::StringToWString(categoryName).c_str()));
        if (!modifyMode || categoryDescription != "Empty")
            category->SetDescription(FText(UtfN::StringToWString(categoryDescription).c_str()));
        if (categoryTextureModified && categoryTexture != nullptr)
            category->SetThumbnail(categoryTexture);
        if (modifyCrafterType)
            category->SetCraftedBy(crafterType);

        // Cooked DA_* already have a valid ParentCategory. Rewriting that TSoftObjectPtr
        // during LoadMapPre AVd after ResourcesBasicMaterials (next: AdvancedMaterials).
        if (categoryParent != nullptr && !RegistryHelper::IsCookedPrimaryAsset(category))
            category->SetParentCategory(categoryParent);

        RegistryHelper::AddToRegistry(category, "UWECraftingRecipeCategory");
    } catch (...) {
        Log::Warning("Category {} mutate threw (object may be a cooked stub)", categoryId);
        return nullptr;
    }

    Log::Verbose("Category {}: {}", modifyMode ? "modified" : "registered", categoryId);
    SDF_Impl::TriggerCreateAsset(SDF::Category, categoryId, category);
    return category;
}

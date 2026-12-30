//
// Created by Limo on 25/05/2026.
//

#include "registering/BuilderActionFactory.hpp"

#include <algorithm>
#include <ranges>

#include "FText.hpp"
#include "registering/RecipeFactory.hpp"
#include "sdk/SoftObjectHelpers.hpp"
#include "UObjectGlobals.hpp"
#include "util/Finders.hpp"
#include "util/Log.hpp"
#include "util/RegistryHelper.hpp"
#include "UtfN.hpp"

using namespace RC;
using namespace Unreal;

std::vector<USN2BuilderActionData*> BuilderActionFactory::registeredActions;

BuilderActionFactory::BuilderActionFactory(std::string id, const bool modifyMode)
    : id(std::move(id)), modifyMode(modifyMode) {
}

void BuilderActionFactory::setLookupPath(const std::string& path) {
    lookupPath = path;
}

void BuilderActionFactory::setRemovePowerText(const bool removePowerText) {
    this->removePowerText = removePowerText;
}

void BuilderActionFactory::setSecondaryDescription(const std::string &secondaryDescription) {
    this->secondaryDescription = secondaryDescription;
}

void BuilderActionFactory::addPowerDrainText(const std::string& text) {
    powerDrainText = text;
}

void BuilderActionFactory::addPowerGenerationText(const std::string& text) {
    powerGenerationText = text;
}

bool BuilderActionFactory::setRecipe(const std::string &recipe) {
    return setRecipe(Finders::searchRecipe(recipe));
}

bool BuilderActionFactory::setRecipe(UUWECraftingRecipe *recipe) {
    if (recipe == nullptr)
        return false;
    this->recipe = recipe;
    recipeModified = true;
    return true;
}

bool BuilderActionFactory::setGhostMesh(UStaticMesh* mesh) {
    if (mesh == nullptr)
        return false;
    ghostMesh = mesh;
    ghostMeshModified = true;
    return true;
}

bool BuilderActionFactory::setGhostMeshSoftPath(const std::string& softPath) {
    if (softPath.empty())
        return false;
    ghostMeshSoftPath = UtfN::StringToWString(softPath);
    ghostMeshModified = true;
    if (auto* loaded = SoftObjectHelpers::LoadBySoftPath(*ghostMeshSoftPath))
        ghostMesh = reinterpret_cast<UStaticMesh*>(loaded);
    return true;
}

void BuilderActionFactory::setMenuCategory(EBuilderMenuCategory category) {
    menuCategory = category;
}

void BuilderActionFactory::setSpawnAsDynamic(bool value) {
    spawnAsDynamic = value;
}

void BuilderActionFactory::setDeconstructOnly(bool value) {
    deconstructOnly = value;
}

void BuilderActionFactory::setRenderGhostOverlaySeparately(bool value) {
    renderGhostOverlaySeparately = value;
}

void BuilderActionFactory::setUseGhostCameraOffsetOverride(bool value) {
    useGhostCameraOffsetOverride = value;
}

void BuilderActionFactory::setGhostCameraOffsetOverride(float value) {
    ghostCameraOffsetOverride = value;
}

void BuilderActionFactory::setLocationSnapSize(float value) {
    locationSnapSize = value;
}

void BuilderActionFactory::setInteractDistance(float value) {
    interactDistance = value;
}

void BuilderActionFactory::setSnappingOverride(EBuilderSnapping snapping) {
    snappingOverride = snapping;
}

USN2BuilderConstructActionData* BuilderActionFactory::registerBuilderAction() const {
    const auto base = Finders::searchFirstOf<USN2BuilderConstructActionData>("SN2BuilderConstructActionData");
    if (base == nullptr)
        return nullptr;

    // Actions of cooked plugins are often not resident yet, so a path loads them.
    USN2BuilderConstructActionData* existing = nullptr;
    if (modifyMode && !lookupPath.empty()) {
        const auto path = UtfN::StringToWString(lookupPath);
        auto* found = UObjectGlobals::StaticFindObject(nullptr, nullptr, path.c_str());
        if (found == nullptr)
            found = SoftObjectHelpers::LoadBySoftPath(path);
        // The setters below assume this class; anything else has no such properties.
        auto* actionClass = UObjectGlobals::StaticFindObject<UClass*>(
            nullptr, nullptr, STR("/Script/Subnautica2.SN2BuilderConstructActionData"));
        if (found != nullptr && (actionClass == nullptr || !found->IsA(actionClass))) {
            Log::Warning("Builder action {}: {} is not a construct action", id, UtfN::WStringToString(found->GetFullName()));
            return nullptr;
        }
        existing = reinterpret_cast<USN2BuilderConstructActionData*>(found);
    } else if (modifyMode) {
        existing = Finders::searchBuilderAction(id);
    }

    const auto action = modifyMode
        ? existing
        : RegistryHelper::FindOrConstructPersistent(base, std::format("DA_{}_ConstructData", id), "BuilderActions");
    if (action == nullptr)
        return nullptr;
    if (!modifyMode)
        action->SetPublishedStatus(EUWEPublishedStatus::Published);

    if (recipe != nullptr) {
        action->SetName_0(*recipe->GetName_0());
        action->SetDescription(*recipe->GetDescription());
        SoftObjectHelpers::CopyObjectProperty(action, L"Thumbnail", recipe);
        if (action->GetRecipeCategoryProperty() != nullptr)
            SoftObjectHelpers::CopyValue(action->GetRecipeCategoryProperty(), action->GetRecipeCategoryRaw(), recipe->GetCategoryRaw());
        else
            Log::Warning("Builder action {}: {} has no RecipeCategory", id, UtfN::WStringToString(action->GetFullName()));
        action->SetRecipe(recipe);

        // An existing action keeps its own unlock rules.
        if (!modifyMode) {
            action->SetDefaultUnlockState(*recipe->GetDefaultRecipeState() == ERecipeState::Unlocked ? EUnlockState::Unlocked : EUnlockState::Locked);
            action->SetUpdatedUnlockingRequirements(*recipe->GetUpdatedUnlockingRequirements());
        }
    }

    if (secondaryDescription.has_value())
        action->SetSecondaryDescription(FText(UtfN::StringToWString(*secondaryDescription).c_str()));

    if (removePowerText) {
        action->SetPowerDrainText(FText(L""));
        action->SetPowerGenerationText(FText(L""));
    }
    else if (powerDrainText.has_value())
        action->SetPowerDrainText(FText(UtfN::StringToWString(powerDrainText.value()).c_str()));
    else if (powerGenerationText.has_value())
        action->SetPowerGenerationText(FText(UtfN::StringToWString(powerGenerationText.value()).c_str()));

    if (menuCategory.has_value())
        action->SetCategory(*menuCategory);
    else if (!modifyMode)
        action->SetCategory(*base->GetCategory());
    if (!modifyMode)
        action->SetEventTag(*base->GetEventTag());

    if (ghostMeshModified) {
        if (ghostMesh != nullptr)
            action->SetGhostMeshOverride(ghostMesh);
        else if (ghostMeshSoftPath.has_value())
            SoftObjectHelpers::AssignSoftPath(action, L"GhostMeshOverride", *ghostMeshSoftPath);
    } else if (!modifyMode) {
        SoftObjectHelpers::CopyObjectProperty(action, L"GhostMeshOverride", base);
    }

    auto params = modifyMode ? *action->GetPlacementParams() : *base->GetPlacementParams();
    if (locationSnapSize.has_value()) {
        params.OverrideLocationSnapSize = true;
        params.LocationSnapSize = *locationSnapSize;
    }
    if (interactDistance.has_value()) {
        params.bOverrideInteractDistance = true;
        params.InteractDistance = *interactDistance;
    }
    if (snappingOverride.has_value()) {
        params.OverrideCurrentSnapping = true;
        params.SnappingOverride = *snappingOverride;
    }
    action->SetPlacementParams(params);

    if (renderGhostOverlaySeparately.has_value())
        action->SetRenderGhostOverlaySeparately(*renderGhostOverlaySeparately);
    if (useGhostCameraOffsetOverride.has_value())
        action->SetUseGhostCameraOffsetOverride(*useGhostCameraOffsetOverride);
    if (ghostCameraOffsetOverride.has_value())
        action->SetGhostCameraOffsetOverride(*ghostCameraOffsetOverride);

    if (!modifyMode || spawnAsDynamic.has_value())
        action->SetbSpawnAsDynamicItem(spawnAsDynamic.value_or(true));
    if (deconstructOnly.has_value())
        action->SetbDeconstructOnly(*deconstructOnly);

    // Existing actions already reach the menu; appending them would list them twice.
    if (!modifyMode && std::ranges::find(registeredActions, action) == registeredActions.end())
        registeredActions.push_back(action);
    RegistryHelper::AddToRegistry(action, "SN2BuilderConstructActionData");

    Log::Verbose("Builder action registered: {}", id);
    return action;
}

//
// Created by Limo on 25/05/2026.
//

#pragma once

#include "sdk/Types.hpp"

#include <optional>
#include <string>
#include <vector>

class BuilderActionFactory {
    static std::vector<USN2BuilderActionData*> registeredActions;

    std::string id;
    std::string lookupPath;
    std::optional<std::string> secondaryDescription;

    std::optional<std::string> powerDrainText, powerGenerationText;
    UUWECraftingRecipe* recipe = nullptr;
    UStaticMesh* ghostMesh = nullptr;
    std::optional<std::wstring> ghostMeshSoftPath;

    std::optional<EBuilderMenuCategory> menuCategory;
    std::optional<bool> spawnAsDynamic;
    std::optional<bool> deconstructOnly;
    std::optional<bool> renderGhostOverlaySeparately;
    std::optional<bool> useGhostCameraOffsetOverride;
    std::optional<float> ghostCameraOffsetOverride;
    std::optional<float> locationSnapSize;
    std::optional<float> interactDistance;
    std::optional<EBuilderSnapping> snappingOverride;

    bool modifyMode = false;
    bool removePowerText = false;
    bool recipeModified = false;
    bool ghostMeshModified = false;

    friend class Hooks;

public:
    explicit BuilderActionFactory(std::string id, bool modifyMode);

    void setLookupPath(const std::string& path);
    void setRemovePowerText(bool removePowerText);
    void setSecondaryDescription(const std::string& secondaryDescription);

    void addPowerDrainText(const std::string& text);
    void addPowerGenerationText(const std::string& text);

    bool setRecipe(const std::string& recipe);
    bool setRecipe(UUWECraftingRecipe* recipe);

    bool setGhostMesh(UStaticMesh* mesh);
    bool setGhostMeshSoftPath(const std::string& softPath);

    void setMenuCategory(EBuilderMenuCategory category);
    void setSpawnAsDynamic(bool value);
    void setDeconstructOnly(bool value);
    void setRenderGhostOverlaySeparately(bool value);
    void setUseGhostCameraOffsetOverride(bool value);
    void setGhostCameraOffsetOverride(float value);
    void setLocationSnapSize(float value);
    void setInteractDistance(float value);
    void setSnappingOverride(EBuilderSnapping snapping);

    [[nodiscard]] USN2BuilderConstructActionData* registerBuilderAction() const;
};

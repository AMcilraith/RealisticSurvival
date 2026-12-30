//
// Created by Limo on 25/05/2026.
//

#pragma once

#include "sdk/Types.hpp"

#include <map>
#include <optional>
#include <string>
#include <vector>

class ItemTypeFactory {
    /** Item types SDF constructed at runtime; the asset registry does not know about them. */
    static std::vector<UUWEItemType*> registeredItemTypes;

    std::string itemId, itemName, itemDescription;
    UTexture2D* itemTexture = nullptr;
    bool itemTextureModified = false;

    UClass* actorClass = nullptr;
    bool actorClassModified = false;
    std::string actorSoftPath;
    std::string lookupPath;

    std::string templateId;
    std::string typeTag;
    std::string equipmentSlot;
    std::string pickupCueTag;
    std::string dropCueTag;
    std::optional<bool> useFromInventory;
    std::optional<bool> tool;

    std::map<std::string, float> tunableData;
    bool replaceTunableData = false;
    std::vector<std::string> gameplayTags;
    bool replaceGameplayTags = false;
    std::optional<std::vector<std::string>> consumeEffects;

    bool modifyMode = false;
    bool publishedModify = false;
    bool published = true;

    friend class Hooks;

public:
    explicit ItemTypeFactory(std::string itemId, bool modifyMode);

    void setName(const std::string &itemName);
    void setDescription(const std::string &itemDescription);
    void setTemplate(const std::string &templateItemId);
    void setTypeTag(const std::string &tag);
    void setEquipmentSlot(const std::string &slot);
    void setPickupCueTag(const std::string &tag);
    void setDropCueTag(const std::string &tag);
    void setUseFromInventory(bool value);
    void setTool(bool value);

    void setTunableData(std::map<std::string, float> data, bool replaceAll);
    void addGameplayTag(const std::string &tag);
    void setReplaceGameplayTags(bool replace);
    void setConsumeEffects(std::vector<std::string> classPaths);

    void setLookupPath(const std::string &path);
    bool setActor(const std::string& actorPath);
    bool setActor(UClass* actorClass);

    bool setIconFromItem(const std::string &itemId);
    bool setIconFromItem(UUWEItemType *item);
    bool setIcon(UTexture2D *icon);
    void setPublished(bool published);

    [[nodiscard]] UUWEItemType* registerItemType() const;
    [[nodiscard]] static UUWEItemType* registerItemType(const std::string &itemId, const std::string &path);
};

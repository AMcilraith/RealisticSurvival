//
// Created by Limo on 25/05/2026.
//

#include "registering/ItemTypeFactory.hpp"

#include <algorithm>

#include "FText.hpp"
#include "sdk/MapHelpers.hpp"
#include "sdk/RecipeStructHelpers.hpp"
#include "sdk/SoftObjectHelpers.hpp"
#include "util/Finders.hpp"
#include "util/Log.hpp"
#include "util/RegistryHelper.hpp"
#include "UtfN.hpp"
#include "UObjectGlobals.hpp"

using namespace RC;
using namespace Unreal;

std::vector<UUWEItemType*> ItemTypeFactory::registeredItemTypes;

ItemTypeFactory::ItemTypeFactory(std::string itemId, const bool modifyMode)
    : itemId(std::move(itemId)), modifyMode(modifyMode) {
    // New items inherit the template thumbnail in registerItemType. Stamping
    // T_DefaultImage here marked the icon as modified and skipped that copy.
}

void ItemTypeFactory::setName(const std::string &itemName) {
    this->itemName = itemName;
}

void ItemTypeFactory::setDescription(const std::string &itemDescription) {
    this->itemDescription = itemDescription;
}

void ItemTypeFactory::setTemplate(const std::string &templateItemId) {
    templateId = templateItemId;
}

void ItemTypeFactory::setTypeTag(const std::string &tag) {
    typeTag = tag;
}

void ItemTypeFactory::setEquipmentSlot(const std::string &slot) {
    equipmentSlot = slot;
}

void ItemTypeFactory::setPickupCueTag(const std::string &tag) {
    pickupCueTag = tag;
}

void ItemTypeFactory::setDropCueTag(const std::string &tag) {
    dropCueTag = tag;
}

void ItemTypeFactory::setUseFromInventory(const bool value) {
    useFromInventory = value;
}

void ItemTypeFactory::setTool(const bool value) {
    tool = value;
}

void ItemTypeFactory::setTunableData(std::map<std::string, float> data, const bool replaceAll) {
    tunableData = std::move(data);
    replaceTunableData = replaceAll;
}

void ItemTypeFactory::addGameplayTag(const std::string &tag) {
    gameplayTags.push_back(tag);
}

void ItemTypeFactory::setReplaceGameplayTags(const bool replace) {
    replaceGameplayTags = replace;
}

void ItemTypeFactory::setConsumeEffects(std::vector<std::string> classPaths) {
    consumeEffects = std::move(classPaths);
}

void ItemTypeFactory::setLookupPath(const std::string &path) {
    lookupPath = path;
}

namespace {
void CopyConsumeGameData(UUWEItemType* dest, UUWEItemType* src)
{
    if (!dest || !src || dest == src)
        return;
    SoftObjectHelpers::CopyObjectProperty(dest, L"Abilities", src);
    SoftObjectHelpers::CopyObjectProperty(dest, L"ConsumeEffects", src);
    SoftObjectHelpers::CopyObjectProperty(dest, L"RequiredTagsToUse", src);
    SoftObjectHelpers::CopyObjectProperty(dest, L"RequiredTagsToDrop", src);
    SoftObjectHelpers::CopyObjectProperty(dest, L"BlockingTagsToDrop", src);
    SoftObjectHelpers::CopyObjectProperty(dest, L"CapturedAttributes", src);
    SoftObjectHelpers::CopyObjectProperty(dest, L"PlayerMissingTagWarnings", src);
    SoftObjectHelpers::CopyObjectProperty(dest, L"RequiredUseTagsNotMetErrorText", src);
    SoftObjectHelpers::CopyObjectProperty(dest, L"PickupDestination", src);
    SoftObjectHelpers::CopyObjectProperty(dest, L"GameplayTags", src);
    Log::Normal(
        "ItemType copied consume/gamedata from {}",
        UtfN::WStringToString(src->GetName()));
}
} // namespace

bool ItemTypeFactory::setActor(const std::string &actorPath) {
    actorSoftPath = actorPath;
    const auto found = UObjectGlobals::StaticFindObject(nullptr, nullptr, UtfN::StringToWString(actorPath).c_str());
    if (setActor(reinterpret_cast<UClass*>(found)))
        return true;
    actorClassModified = true;
    actorClass = nullptr;
    return true;
}

bool ItemTypeFactory::setActor(UClass *actorClass) {
    if (actorClass == nullptr)
        return false;
    actorClassModified = true;
    this->actorClass = actorClass;
    return true;
}

bool ItemTypeFactory::setIconFromItem(const std::string &itemId) {
    return setIconFromItem(Finders::searchItem(itemId));
}

bool ItemTypeFactory::setIconFromItem(UUWEItemType *item) {
    if (item == nullptr)
        return false;
    itemTexture = item->GetThumbnailLoaded();
    itemTextureModified = true;
    return itemTexture != nullptr;
}

bool ItemTypeFactory::setIcon(UTexture2D *icon) {
    if (icon == nullptr)
        return false;
    itemTextureModified = true;
    itemTexture = icon;
    return true;
}

void ItemTypeFactory::setPublished(const bool published) {
    this->published = published;
    publishedModify = true;
}

UUWEItemType* ItemTypeFactory::registerItemType() const {
    UUWEItemType* base = nullptr;
    if (!templateId.empty())
        base = Finders::searchItem(templateId);
    if (base == nullptr)
        base = Finders::searchFirstOf<UUWEItemType>("UWEItemType");
    if (base == nullptr)
        return nullptr;

    const auto objectName = std::format("DA_{}_ItemType", itemId);

    UUWEItemType* itemType = nullptr;
    if (modifyMode) {
        if (!lookupPath.empty()) {
            try {
                auto* found = UObjectGlobals::StaticFindObject(
                    nullptr, nullptr, UtfN::StringToWString(lookupPath).c_str());
                itemType = reinterpret_cast<UUWEItemType*>(found);
            } catch (...) {
                itemType = nullptr;
            }
            if (itemType == nullptr) {
                auto* found = SoftObjectHelpers::LoadBySoftPath(UtfN::StringToWString(lookupPath));
                itemType = reinterpret_cast<UUWEItemType*>(found);
            }
        }
        if (itemType == nullptr)
            itemType = Finders::searchItem(itemId);
        if (itemType == nullptr)
            return nullptr;
    } else {
        // Stable soft path via Transient construct + /Game rename (see RegistryHelper).
        itemType = RegistryHelper::FindOrConstructPersistent(base, objectName, "ItemTypes");
        if (itemType == nullptr)
            return nullptr;
        itemType->SetPublishedStatus(EUWEPublishedStatus::Published);
    }
    if (!modifyMode || publishedModify) {
        itemType->SetPublishedStatus(
            published ? EUWEPublishedStatus::Published : EUWEPublishedStatus::Unpublished);
        Log::Normal(
            "ItemType {} PublishedStatus={}",
            itemId,
            published ? "Published" : "Unpublished");
    }

    if (!modifyMode || !itemName.empty())
        itemType->SetName_0(FText(UtfN::StringToWString(itemName.empty() ? "Empty" : itemName).c_str()));
    if (!modifyMode || !itemDescription.empty())
        itemType->SetItemDescription(FText(UtfN::StringToWString(itemDescription.empty() ? "Empty" : itemDescription).c_str()));

    if (itemTextureModified && itemTexture != nullptr) {
        // Dumper-7-style ClassSoftProperty setter (Conv_ObjectToSoftObjectReference, UE5-safe).
        itemType->SetThumbnail(itemTexture);
        const FString SoftPath = SoftObjectHelpers::ToPathString(
            itemType->GetThumbnailProperty(), itemType->GetThumbnailRaw());
        const auto* Chars = SoftPath.GetCharArray().GetData();
        Log::Normal(
            "ItemType {} Thumbnail soft={} loaded={}",
            itemId,
            Chars ? UtfN::WStringToString(StringType(Chars)) : "<null>",
            SoftObjectHelpers::LoadSynchronous(itemType->GetThumbnailRaw()) ? "yes" : "no");
    } else if (!modifyMode) {
        itemType->CopyThumbnailFrom(base);
    }

    if (!modifyMode) {
        itemType->CopyFabricationPreviewMaterialInstanceFrom(base);
        SoftObjectHelpers::CopyObjectProperty(itemType, L"FabricationPreviewMeshData", base);
        SoftObjectHelpers::CopyObjectProperty(itemType, L"GameplayTags", base);
        MapHelpers::CopyMapProperty(itemType, base, L"TunableData");
        itemType->CopyActorClassFrom(base);
        itemType->CopyHeldActorClassFrom(base);
        // Consumables apply TunableData via GA_Consume on Abilities — without this copy,
        // Food/Water/Health/Oxygen never reach the player character on use.
        SoftObjectHelpers::CopyObjectProperty(itemType, L"Abilities", base);
        SoftObjectHelpers::CopyObjectProperty(itemType, L"ConsumeEffects", base);
        SoftObjectHelpers::CopyObjectProperty(itemType, L"RequiredTagsToUse", base);
        SoftObjectHelpers::CopyObjectProperty(itemType, L"RequiredTagsToDrop", base);
        SoftObjectHelpers::CopyObjectProperty(itemType, L"BlockingTagsToDrop", base);
        SoftObjectHelpers::CopyObjectProperty(itemType, L"CapturedAttributes", base);
        SoftObjectHelpers::CopyObjectProperty(itemType, L"DefaultAttachment", base);
        SoftObjectHelpers::CopyObjectProperty(itemType, L"PickupDestination", base);
        SoftObjectHelpers::CopyObjectProperty(itemType, L"RequiredUseTagsNotMetErrorText", base);
        // Carry over inventory-use defaults from the template unless TOML overrides them.
        if (!useFromInventory.has_value())
            SoftObjectHelpers::CopyObjectProperty(itemType, L"bUseFromInventory", base);
        if (!tool.has_value())
            SoftObjectHelpers::CopyObjectProperty(itemType, L"bTool", base);
    } else if (!templateId.empty()) {
        if (auto* consumeSrc = Finders::searchItem(templateId))
            CopyConsumeGameData(itemType, consumeSrc);
    }

    if (actorClassModified && actorClass)
        itemType->SetActorClass(actorClass);
    else if (actorClassModified && !actorSoftPath.empty()) {
        SoftObjectHelpers::AssignSoftPath(
            itemType, L"ActorClass", UtfN::StringToWString(actorSoftPath));
        Log::Normal("ItemType {} ActorClass soft={}", itemId, actorSoftPath);
    }

    if (!typeTag.empty())
        itemType->SetTypeTag(FGameplayTag(UtfN::StringToWString(typeTag)));
    else if (!modifyMode)
        itemType->SetTypeTag(FGameplayTag(UtfN::StringToWString(std::format("ItemType.Custom.{}", itemId))));

    if (!equipmentSlot.empty())
        itemType->SetEquipmentSlot(FGameplayTag(UtfN::StringToWString(equipmentSlot)));
    if (!pickupCueTag.empty())
        itemType->SetPickupCueTag(FGameplayTag(UtfN::StringToWString(pickupCueTag)));
    if (!dropCueTag.empty())
        itemType->SetDropCueTag(FGameplayTag(UtfN::StringToWString(dropCueTag)));
    if (useFromInventory.has_value())
        itemType->SetbUseFromInventory(*useFromInventory);
    if (tool.has_value())
        itemType->SetbTool(*tool);

    if (replaceGameplayTags)
        MapHelpers::EmptyGameplayTagContainer(itemType, L"GameplayTags");
    for (const auto& tag : gameplayTags)
        MapHelpers::AddGameplayTagToContainer(itemType, L"GameplayTags", FGameplayTag(UtfN::StringToWString(tag)));

    if (!tunableData.empty()) {
        const int applied = MapHelpers::ApplyTunableData(
            itemType, tunableData, replaceTunableData || !modifyMode);
        Log::Normal(
            "ItemType {} TunableData applied={}/{}",
            itemId,
            applied,
            tunableData.size());
    }

    if (consumeEffects.has_value()) {
        RecipeStructHelpers::ClearArray(itemType, L"ConsumeEffects");
        for (const auto& path : *consumeEffects) {
            if (SoftObjectHelpers::ArrayAddSoftClassPath(
                    itemType, L"ConsumeEffects", UtfN::StringToWString(path)))
                Log::Normal("ItemType {} ConsumeEffect {}", itemId, path);
            else
                Log::Warning("Item type {} failed to add consume effect {}", itemId, path);
        }
    }

    if (!modifyMode && std::ranges::find(registeredItemTypes, itemType) == registeredItemTypes.end())
        registeredItemTypes.push_back(itemType);
    RegistryHelper::AddToRegistry(itemType, "UWEItemType");
    Finders::rememberItem(itemId, itemType);

    Log::Verbose("Item type {}: {}", modifyMode ? "modified" : "registered", itemId);
    return itemType;
}

UUWEItemType *ItemTypeFactory::registerItemType(const std::string &itemId, const std::string &path) {
    auto* found = UObjectGlobals::StaticFindObject(nullptr, nullptr, UtfN::StringToWString(path).c_str());
    if (found == nullptr)
        found = SoftObjectHelpers::LoadBySoftPath(UtfN::StringToWString(path));
    auto* item = reinterpret_cast<UUWEItemType*>(found);
    if (item == nullptr)
        return nullptr;
    item->SetPublishedStatus(EUWEPublishedStatus::Published);
    RegistryHelper::AddToRegistry(item, "UWEItemType");
    Finders::rememberItem(itemId, item);
    Log::Verbose("Item type registered from path: {} ({})", itemId, path);
    return item;
}
